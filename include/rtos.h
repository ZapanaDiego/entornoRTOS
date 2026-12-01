/*
 * rtos.h — Núcleo del planificador y tareas (común a S0–S3).
 *
 * Qué hace: declara estados, TCB task_t y API (init/spawn/delay/yield/
 * cpu_work/run/stop/reset/schedule). El orden por effective_priority
 * decide quién corre; la diferencia S1 vs S2 es que PIP cambia
 * effective_priority del poseedor en sem.c, no aquí.
 *
 * Cobertura S0–S3: idéntico código para los 4; S0/S1/S3 ven bloqueo largo
 * porque el poseedor sigue en READY, S2 lo acorta vía herencia.
 */
#ifndef RTOS_H // Guarda contra doble inclusión
#define RTOS_H // Marca RTOS_H como ya incluido

#include <stdint.h> // uint64_t para tiempos virtuales
#include "config.h" // MAX_TASKS, STACK_SIZE, scenario_config_t

typedef enum { // Estados posibles de una tarea simulada
    TASK_READY = 0, // Lista, puede ser elegida por pick_next
    TASK_RUNNING, // En CPU virtual en este instante
    TASK_BLOCKED, // Espera mutex/binario (p.ej. bc_dist en S1)
    TASK_SLEEPING, // Espera plazo via task_delay (periódicas)
    TASK_DEAD // Terminó entry y no vuelve a correr
} task_state_t; // Tipo de estado

typedef struct sem sem_t; // Declaración anticipada: semáforo definido en sem.h

typedef struct task { // Bloque de control de tarea (TCB)
    int id; // Índice 0..N en task_pool (desempate en pick_next)
    const char *name; // Nombre ("bc_dist", "asi_met"...) para traza
    int base_priority; // Prioridad fija: 0 sim_stop,1 sched,3 dist,4-6 med,7 asi
    int effective_priority; // Prioridad real: base o heredada (S2 sube 7→3)
    task_state_t state; // Estado actual del enum anterior
    void *sp; // Stack pointer guardado por switch.S al suspender
    void (*entry)(void); // Función que ejecuta la tarea (bucle infinito)
    uint64_t wake_time_us; // Cuándo despertar si SLEEPING/BLOCKED con timeout
    int wake_reason; // 0 normal, 1 timeout, 2 reset (despertó por watchdog)
    sem_t *waiting_on; // En qué semáforo bloquea (NULL si no bloquea)
    int started; // Reservado: si ya entró a entry (no usado crítico)
    int lost_mutex; // 1 si el reset invalidó un mutex que poseía (UNWIND)
} task_t; // Tipo TCB

void rtos_init(void); // Resetea pools, tiempo, contadores y sem/pipe globales
task_t *task_spawn(const char *name, int priority, void (*entry)(void)); // Crea tarea READY con pila propia
void task_delay(uint64_t us); // Duerme SLEEPING hasta now+us y cede CPU
void task_yield(void); // Cede CPU voluntariamente sin dormir
void cpu_work(uint64_t us); // Consume CPU virtual en pasos experiment_step_us
void rtos_run(void); // Bucle scheduler hasta stop o sin eventos
void rtos_stop(void); // Pide fin (lo usa sim_stop a los 2/4/8 s)
void rtos_reset(void); // Watchdog: invalida mutex, libera bloqueados, cuenta reset
void rtos_schedule(void); // Vuelve al scheduler (yield cooperativo vía switch.S)

uint64_t rtos_now_us(void); // Lee reloj virtual sim_time_us
int rtos_reset_count(void); // Cuántos RESET watchdog van (0 en S0/S2/S3, 3 en S1)
task_t *rtos_current(void); // Tarea en RUNNING (para trace y sem)
int rtos_task_count(void); // Cuántas tareas hay (8 fijas + sim_stop)
task_t *rtos_task_at(int index); // Acceso por índice para snapshot/visor
int rtos_check_stacks(void); // Verifica canarios: 0 = pilas sanas

#endif // Fin guarda RTOS_H
