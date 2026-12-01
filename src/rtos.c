/*
 * rtos.c — Planificador expulsivo + tiempo virtual (común S0–S3).
 *
 * pick_next elige READY con menor effective_priority (S2 cambia ese nº
 * vía herencia). cpu_work avanza sim_time_us en pasos experiment_step_us
 * y expropia si llega alguien más prio. rtos_reset es el watchdog que
 * en S1 convierte 3 MISS en 3 RESET (625/1125/1625 ms).
 */
#include "rtos.h" // TCB, estados, API
#include "sem.h" // sem_global_reset/reset_all para init/reset
#include "pipe.h" // pipe_global_reset para init
#include "trace.h" // SWITCH, SPAWN, PREEMPT, RESET

#include <stdint.h> // uintptr_t, uint64_t
#include <stdio.h> // (trazas usan FILE en trace.c)
#include <string.h> // memset

/* Cambio de contexto definido en src/switch.S. */ // Implementado en ASM
extern void rtos_switch(void **old_sp, void *new_sp); // Guarda/restaura pilas

#define STACK_CANARY 0x5A5A5A5A5A5A5A5AULL // Patrón al fondo de pila para detectar corrupción

static task_t task_pool[MAX_TASKS]; // TCBs fijos (8 tareas por escenario)
static _Alignas(16) char task_stacks[MAX_TASKS][STACK_SIZE]; // Pilas 64 KiB alineadas a 16 B
static int task_count; // Cuántas tareas hay (8)
static task_t *current; // La que está en RUNNING
static uint64_t sim_time_us; // Reloj virtual en µs (0..2000000 en base)
static int stop_flag; // 1 cuando sim_stop pide terminar
static int reset_count; // Nº de RESET watchdog (firma: 3 en S1)
static void *sched_sp; // Pila del scheduler para volver con switch

static void task_trampoline(void); // Primer salto de toda tarea (declaración)

static task_t *pick_next(void) { // Elige próxima READY (corazón del planificador)
    task_t *best = NULL; // Mejor hasta ahora
    for (int i = 0; i < task_count; i++) { // Recorre todas
        task_t *t = &task_pool[i]; // Tarea i
        if (t->state != TASK_READY) { // Solo listas (no RUN/BLOCK/SLEEP/DEAD)
            continue; // Salta si no está READY
        } // Fin filtro READY
        if (best == NULL || // Si es la primera READY
            t->effective_priority < best->effective_priority || // O más prioritaria (nº menor)
            (t->effective_priority == best->effective_priority && t->id < best->id)) { // O empate → menor id
            best = t; // Nuevo mejor
        } // Fin si mejor
    } // Fin for (en S1 elige med_* sobre asi_met; en S2 elige asi_met heredada)
    return best; // Puede ser NULL si nadie READY (entonces avanza tiempo)
} // Fin pick_next

static void wake_sleepers(void) { // Despierta SLEEPING/BLOCKED cuyo plazo venció
    for (int i = 0; i < task_count; i++) { // Recorre
        task_t *t = &task_pool[i]; // Tarea i
        if ((t->state == TASK_SLEEPING || t->state == TASK_BLOCKED) && // Solo dormidas/bloqueadas con timeout
            t->wake_time_us != 0 && t->wake_time_us <= sim_time_us) { // Con timeout vencido (0=infinito)
            int was_blocked = (t->state == TASK_BLOCKED); // Recuerda si era BLOCKED
            t->wake_time_us = 0; // Limpia plazo
            t->state = TASK_READY; // Pasa a lista
            t->wake_reason = was_blocked ? 1 : 0; // 1=timeout (BLOCKED), 0=normal (SLEEPING)
        } // Fin si venció
    } // Fin for
} // Fin wake_sleepers

static int advance_to_next_event(void) { // Salta el reloj al próximo despertar
    uint64_t next = UINT64_MAX; // Mínimo plazo futuro
    for (int i = 0; i < task_count; i++) { // Busca
        task_t *t = &task_pool[i]; // Tarea i
        if ((t->state == TASK_SLEEPING || t->state == TASK_BLOCKED) && // Solo con timeout
            t->wake_time_us != 0 && t->wake_time_us < next) { // Con plazo y menor que next
            next = t->wake_time_us; // Nuevo mínimo
        } // Fin si candidato
    } // Fin for
    if (next == UINT64_MAX) { // Si nadie tiene plazo (todo BLOCKED infinito)
        return 0; // No hay a dónde saltar → fin
    } // Fin sin eventos
    if (next > sim_time_us) { // Si el próximo está en futuro
        sim_time_us = next; // Avanza reloj de golpe (tiempo sin CPU es gratis)
    } // Fin avance
    wake_sleepers(); // Despierta a los que vencen en next
    return 1; // Avanzó
} // Fin advance_to_next_event

/*
 * Prepara la pila inicial de una tarea. // Cabecera original: layout
 * // Línea vacía del comentario
 * El layout, desde sp hacia arriba, es: // Describe orden en memoria
 *   [r15][r14][r13][r12][rbx][rbp][return address][padding] // 6 regs + ret + relleno
 * // Línea vacía
 * rtos_switch hace pop de los seis registros y luego `ret`, que salta a // Cómo funciona el primer switch
 * task_trampoline. sp queda alineado a 16 bytes y la entrada a la función // Alineación ABI
 * cumple la alineación de System V (rsp % 16 == 8). // Detalle ABI x86-64
 */
static void task_stack_init(task_t *t) { // Fabrica pila inicial para primer switch
    uintptr_t top = (uintptr_t)(task_stacks[t->id] + STACK_SIZE); // Tope (fin) de su pila
    top &= ~(uintptr_t)0xF; // Alinea a 16 B hacia abajo
    uint64_t *frame = (uint64_t *)(top - 64); // Reserva 64 B: 6 regs + ret + pad
    for (int i = 0; i < 6; i++) { // Pone 6 registros falsos
        frame[i] = 0; // A 0 (se harán pop al entrar)
    } // Fin for regs
    frame[6] = (uint64_t)(uintptr_t)task_trampoline; // Dirección de retorno = trampolín
    frame[7] = 0; // Relleno para alinear
    t->sp = (void *)frame; // Guarda sp inicial en el TCB
} // Fin task_stack_init

static void task_trampoline(void) { // Primera ejecución de cualquier tarea
    task_t *t = current; // La que el scheduler puso en RUNNING
    if (t) { // Si hay actual (siempre)
        t->entry(); // Llama a bc_sched/bc_dist/asi_met... (bucle infinito, no retorna)
        t->state = TASK_DEAD; // Si retornara (t_exec nunca, tests sí), márcala muerta
    } // Fin si hay tarea
    rtos_schedule(); // Vuelve al scheduler
} // Fin task_trampoline

static void scheduler(void) { // Bucle principal del kernel simulado
    for (;;) { // Infinito hasta stop o sin eventos
        if (stop_flag) { // Si sim_stop pidió fin
            return; // Sale (termina rtos_run)
        } // Fin stop
        task_t *next = pick_next(); // Elige READY más prioritaria
        if (next == NULL) { // Si nadie listo
            if (!advance_to_next_event()) { // Intenta saltar al próximo despertar
                return; // Sin eventos → fin
            } // Fin sin avance
            continue; // Reintenta elegir con tiempo avanzado
        } // Fin nadie listo
        task_t *prev = current; // La que corría antes (puede ser NULL al inicio)
        if (prev && prev->state == TASK_RUNNING) { // Si la previa seguía corriendo
            prev->state = TASK_READY; // Devuélvela a lista (cedió)
        } // Fin degradar previa
        current = next; // La elegida pasa a actual
        next->state = TASK_RUNNING; // Marca corriendo
        trace_event("SWITCH", next, "from=%s", prev ? prev->name : "-"); // Traza cambio (solo visor)
        rtos_switch(&sched_sp, next->sp); // Salta a la tarea (guarda pila scheduler)
    } // Fin for infinito (cada tarea vuelve aquí vía rtos_schedule)
} // Fin scheduler

void rtos_init(void) { // Reinicia todo el kernel entre escenarios
    memset(task_pool, 0, sizeof(task_pool)); // Borra TCBs
    memset(task_stacks, 0, sizeof(task_stacks)); // Borra pilas (y canarios, se reponen en spawn)
    task_count = 0; // Cero tareas
    current = NULL; // Nadie corriendo
    sim_time_us = 0; // Reloj a 0
    stop_flag = 0; // Sin pedido de stop
    reset_count = 0; // Cero RESETs
    sched_sp = NULL; // Pila scheduler nula
    sem_global_reset(); // Limpia semáforos
    pipe_global_reset(); // Limpia pipes
} // Fin rtos_init

task_t *task_spawn(const char *name, int priority, void (*entry)(void)) { // Crea tarea
    if (task_count >= MAX_TASKS) { // Si pool lleno
        return NULL; // Falla
    } // Fin guarda pool
    int id = task_count; // Id = siguiente índice
    task_t *t = &task_pool[id]; // Puntero al TCB libre
    memset(t, 0, sizeof(*t)); // Limpia TCB
    t->id = id; // Guarda id
    t->name = name; // Guarda nombre ("bc_dist"...)
    t->base_priority = priority; // Fija base (1,3,4,5,6,7,99,0)
    t->effective_priority = priority; // Efectiva empieza igual (S2 la cambiará)
    t->state = TASK_READY; // Nace lista
    t->entry = entry; // Guarda función (bc_sched...)
    t->wake_reason = 0; // Sin motivo de despertar
    t->started = 0; // No iniciada aún
    *(uint64_t *)task_stacks[id] = STACK_CANARY; // Planta canario al fondo para test_context
    task_stack_init(t); // Fabrica pila con trampolín
    task_count++; // Una más
    trace_event("SPAWN", t, "%s", name); // Traza creación
    return t; // Devuelve TCB
} // Fin task_spawn

void task_delay(uint64_t us) { // Dormir SLEEPING (periódicas y sim_stop)
    if (!current) { // Si no hay tarea actual (fuera de scheduler)
        return; // No hace nada
    } // Fin guarda
    current->wake_time_us = sim_time_us + us; // Plazo = ahora + retardo
    current->wake_reason = 0; // Despertar normal
    current->state = TASK_SLEEPING; // A dormir
    rtos_schedule(); // Cede al scheduler
} // Fin task_delay (wait_until la usa para fases y períodos)

void task_yield(void) { // Ceder sin dormir (no usada en vuelo, sí en tests)
    if (!current) { // Sin actual
        return; // Nada
    } // Fin guarda
    current->state = TASK_READY; // A lista
    rtos_schedule(); // Cede
} // Fin task_yield

void cpu_work(uint64_t us) { // Consume CPU virtual con preemptions intermedias
    uint64_t remaining = us; // Cuánto falta (p.ej. 150000 de med_3)
    while (remaining > 0) { // Hasta agotar
        uint64_t step = remaining > experiment_step_us ? experiment_step_us : remaining; // Paso = min(restante, 50/10/1 µs)
        if (sim_time_us < experiment_duration_us && // Si aún dentro del horizonte
            step > experiment_duration_us - sim_time_us) // Y el paso lo rebasaría
            step = experiment_duration_us - sim_time_us; // Recorta al horizonte exacto (corte exacto)
        sim_time_us += step; // Avanza reloj virtual
        remaining -= step; // Descuenta
        wake_sleepers(); // Despierta a quien venza en este micro-paso
        trace_snapshot(); // Foto cada 10 ms para el visor
        task_t *next = pick_next(); // ¿Hay alguien más prioritario READY?
        if (next && current && next->effective_priority < current->effective_priority) { // Si me supera
            if (strcmp(current->name, "asi_met") == 0) { // Solo traza PREEMPT si expropian a asi_met
                trace_event("PREEMPT", current, "%s", next->name); // Marca quién la expropia (med_* en S1)
            } // Fin traza preempt (evita ruido de otras expropiaciones)
            current->state = TASK_READY; // Yo a lista
            rtos_schedule(); // Cambio inmediato (aquí ocurre la inversión: med corre, asi espera)
        } // Fin si hay preemptor
    } // Fin while (S1 consume 150 ms a trozos; S2 intercala herencia)
} // Fin cpu_work

void rtos_run(void) { // Arranca el kernel
    scheduler(); // Entra al bucle scheduler
} // Fin rtos_run

void rtos_stop(void) { // Pide terminar (la llama sim_stop)
    stop_flag = 1; // Marca fin
    if (current) { // Si hay actual
        current->state = TASK_READY; // Degrada a lista
        rtos_schedule(); // Vuelve al scheduler que verá stop_flag y retornará
    } // Fin si hay actual
} // Fin rtos_stop

void rtos_reset(void) { // WATCHDOG: recuperación tras MISS (3 veces en S1)
    reset_count++; // Cuenta RESET (firma del escenario)
    sem_reset_all(); // Invalida mutex (dueños → lost_mutex=1, colas a 0)
    for (int i = 0; i < task_count; i++) { // Restaura prioridades
        task_pool[i].effective_priority = task_pool[i].base_priority; // Quita herencias (7→ vuelve a 7)
    } // Fin restaurar prioridades
    for (int i = 0; i < task_count; i++) { // Libera bloqueados
        task_t *t = &task_pool[i]; // Tarea i
        if (t->state == TASK_BLOCKED) { // Si esperaba mutex (bc_dist en S1)
            t->state = TASK_READY; // A lista (reintentará y fallará take con wake_reason 2)
            t->waiting_on = NULL; // Limpia espera
            t->wake_time_us = 0; // Sin plazo
            t->wake_reason = 2; // Marca RESET (sem_take retornará -1 → DIST_ABORT)
        } // Fin si bloqueada
    } // Fin for
    trace_event("RESET", current, "watchdog"); // Traza RESET (firma S1 en 625/1125/1625)
} // Fin rtos_reset

void rtos_schedule(void) { // Cesión cooperativa al scheduler
    if (current && sched_sp) { // Si hay tarea y scheduler con pila válida
        rtos_switch(&current->sp, sched_sp); // Guarda mi pila y vuelve al scheduler
    } // Fin guarda (la primera vez sched_sp aún nulo → no conmuta)
} // Fin rtos_schedule

uint64_t rtos_now_us(void) { // Lee reloj
    return sim_time_us; // Devuelve µs virtuales
} // Fin rtos_now_us

int rtos_reset_count(void) { // Lee nº RESETs
    return reset_count; // 0 en S0/S2/S3, 3 en S1 (2 s)
} // Fin rtos_reset_count

task_t *rtos_current(void) { // Tarea actual
    return current; // Puntero o NULL fuera de run
} // Fin rtos_current

int rtos_task_count(void) { // Nº tareas
    return task_count; // 8 en vuelo, 2 en test_context
} // Fin rtos_task_count

task_t *rtos_task_at(int index) { // Tarea i para snapshot
    if (index < 0 || index >= task_count) { // Si fuera de rango
        return NULL; // Nulo
    } // Fin validación
    return &task_pool[index]; // Puntero al TCB
} // Fin rtos_task_at

int rtos_check_stacks(void) { // Verifica canarios (test_context)
    int bad = 0; // Contador de corruptas
    for (int i = 0; i < task_count; i++) { // Recorre
        if (*(uint64_t *)task_stacks[i] != STACK_CANARY) { // Si el fondo cambió
            bad++; // Una más corrupta
        } // Fin si corrupta
    } // Fin for
    return bad; // 0 = sano (switch.S preservó pilas)
} // Fin rtos_check_stacks
