/*
 * sem.c — Mutex con PIP + binarios + watchdog (decide S1 vs S2).
 *
 * S1 (pip=0): sem_take bloquea sin INHERIT → asi_met sigue prio 7,
 * med_* la tapan, bc_dist espera 124,9 ms hasta RESET.
 * S2 (pip=1): al bloquearse bc_dist, sem_update_priority sube asi_met a 3
 * e INHERIT la deja correr antes que med_* → espera 2 ms.
 * S0 igual que S1 pero con poca carga (14 ms). S3 no contiende.
 */
#include "sem.h" // sem_t, tipos, prototipos
#include "rtos.h" // rtos_current/schedule/now, TASK_*, WAIT_FOREVER
#include "trace.h" // WAIT, LOCK, INHERIT, WAKE, UNLOCK, UNWIND, GIVE_ERR

#include <string.h> // memset para pools

static sem_t sem_pool[MAX_SEMS]; // Almacén estático de semáforos
static int sem_count; // Cuántos se han creado en este scenario_run

static sem_t *sem_create(const char *name, sem_type_t type, int pip) { // Factoría interna
    if (sem_count >= MAX_SEMS) { // Si pool lleno
        return NULL; // Falla (no ocurre: máx 3 semáforos)
    } // Fin guarda pool
    sem_t *s = &sem_pool[sem_count]; // Toma siguiente libre
    memset(s, 0, sizeof(*s)); // Limpia dueño, cola, contadores
    s->id = sem_count++; // Asigna id y avanza
    s->name = name; // Guarda nombre para traza ("select_mutex"...)
    s->type = type; // MUTEX o BINARY
    s->pip = pip; // 1=S2 herencia, 0=resto
    s->owner = NULL; // Libre al nacer
    s->count = 0; // Contador a 0
    s->nwaiters = 0; // Sin espera
    return s; // Devuelve el nuevo
} // Fin sem_create

sem_t *sem_mcreate(const char *name, int pip) { // Crea MUTEX (select)
    return sem_create(name, SEM_TYPE_MUTEX, pip); // Delega con tipo MUTEX
} // Fin sem_mcreate (S2 pasa pip=1, resto 0)

sem_t *sem_bcreate(const char *name) { // Crea BINARY (bus_sem)
    return sem_create(name, SEM_TYPE_BINARY, 0); // Binarios nunca heredan
} // Fin sem_bcreate

static void remove_waiter(sem_t *sem, task_t *t) { // Saca a t de la cola
    for (int i = 0; i < sem->nwaiters; i++) { // Busca lineal
        if (sem->waiters[i] == t) { // Si es el buscado
            for (int j = i; j < sem->nwaiters - 1; j++) { // Compacta a la izquierda
                sem->waiters[j] = sem->waiters[j + 1]; // Mueve siguiente
            } // Fin for compactar
            sem->nwaiters--; // Uno menos
            return; // Termina (solo estaba una vez)
        } // Fin si encontrado
    } // Fin for búsqueda (si no está, no hace nada)
} // Fin remove_waiter

static task_t *highest_waiter(sem_t *sem) { // Quién merece el mutex al liberar
    task_t *best = NULL; // Mejor candidato hasta ahora
    for (int i = 0; i < sem->nwaiters; i++) { // Recorre cola
        task_t *t = sem->waiters[i]; // Candidata
        if (best == NULL || // Si es la primera
            t->effective_priority < best->effective_priority || // O tiene menor nº (=mayor prio)
            (t->effective_priority == best->effective_priority && t->id < best->id)) { // O empate → menor id
            best = t; // Nuevo mejor
        } // Fin si mejor
    } // Fin for
    return best; // Devuelve al más prioritario (bc_dist prio 3 gana)
} // Fin highest_waiter

void sem_update_priority(task_t *t) { // Recalcula prioridad efectiva (NÚCLEO PIP)
    if (!t) { // Si tarea nula
        return; // Nada que hacer
    } // Fin guarda nula
    int p = t->base_priority; // Parte de su base (p.ej. asi_met=7)
    for (int i = 0; i < sem_count; i++) { // Mira todos los mutex
        sem_t *s = &sem_pool[i]; // Mutex i
        if (s->type != SEM_TYPE_MUTEX || s->owner != t) { // Solo mutex que POSEE t
            continue; // Si no lo posee, ignora
        } // Fin filtro
        for (int j = 0; j < s->nwaiters; j++) { // Para cada bloqueado en ese mutex
            if (s->waiters[j]->effective_priority < p) { // Si algún waiter es más prio que p
                p = s->waiters[j]->effective_priority; // Hereda la mejor (mínimo nº)
            } // Fin si hereda
        } // Fin for waiters
    } // Fin for semáforos
    t->effective_priority = p; // Aplica: 7→3 en S2 cuando bc_dist espera; 3→7 al soltar
} // Fin sem_update_priority

static int block_current(sem_t *sem, uint64_t timeout_us) { // Bloquea a la tarea actual
    task_t *cur = rtos_current(); // Quién pide (bc_dist o bus espera)
    if (!cur || sem->nwaiters >= MAX_TASKS) { // Si no hay tarea o cola llena
        return -1; // Error
    } // Fin validación
    cur->state = TASK_BLOCKED; // Pasa a bloqueada (ya no compite CPU)
    cur->waiting_on = sem; // Anota en qué espera (visor lo muestra)
    cur->wake_reason = 0; // Limpia motivo de despertar
    cur->wake_time_us = (timeout_us == WAIT_FOREVER) ? 0 : rtos_now_us() + timeout_us; // 0=infinito o now+timeout
    sem->waiters[sem->nwaiters++] = cur; // Encola al final
    trace_event("WAIT", cur, "%s", sem->name); // Traza WAIT (clave en S1: bc_dist espera select_mutex)
    return 0; // Bloqueo registrado
} // Fin block_current

int sem_take(sem_t *sem, uint64_t timeout_us) { // Pide recurso (VÍA RÁPIDA o BLOQUEO)
    task_t *cur = rtos_current(); // Quién pide
    if (!sem || !cur) { // Valida
        return -1; // Error
    } // Fin validación

    if (sem->type == SEM_TYPE_BINARY) { // Caso bus_sem (binario sin dueño)
        if (sem->count > 0) { // Si hay ticket (bc_sched ya liberó)
            sem->count = 0; // Consume el ticket
            return 0; // Éxito inmediato sin bloquear
        } // Fin si había ticket
        if (block_current(sem, timeout_us) != 0) { // Si no, bloquea (bc_dist espera ciclo)
            return -1; // Error al encolar
        } // Fin bloqueo binario
        rtos_schedule(); // Cede al scheduler hasta que bus1553_cycle dé WAKE
        if (cur->wake_reason == 1) { // Si despertó por timeout
            remove_waiter(sem, cur); // Saca de cola
            cur->waiting_on = NULL; // Limpia
            return -1; // Falla take
        } // Fin timeout
        if (cur->wake_reason == 2) { // Si despertó por RESET watchdog
            cur->waiting_on = NULL; // Limpia (sem_reset_all ya vació cola)
            return -1; // Falla take (el job se abortará)
        } // Fin reset
        cur->waiting_on = NULL; // Limpia marca de espera
        return 0; // Éxito: el give le dio el turno
    } // Fin rama BINARY

    if (sem->owner == NULL) { // MUTEX libre: vía rápida
        sem->owner = cur; // Toma posesión (asi_met a los 499 ms)
        sem->count = 1; // Marca tomado
        trace_event("LOCK", cur, "%s", sem->name); // Traza LOCK
        return 0; // Éxito sin bloquear
    } // Fin mutex libre
    if (sem->owner == cur) { // Si YA lo posee (anidado, no ocurre aquí)
        sem->count++; // Cuenta recursión
        return 0; // Éxito
    } // Fin dueño reentrante

    if (block_current(sem, timeout_us) != 0) { // MUTEX ocupado por otra: bloquea (bc_dist en S1/S2)
        return -1; // Error al encolar
    } // Fin bloqueo mutex
    /* SOLO S2: si pip==1 activa herencia de prioridad y sube al dueño (asi_met 7->3) */
    if (sem->pip) {
        sem_update_priority(sem->owner);
        trace_event("INHERIT", sem->owner, "%s", sem->name); // Traza INHERIT (firma de S2)
    } // Fin si pip (en S1 no hace nada → inversión no acotada)
    rtos_schedule(); // Cede; volverá cuando le den el mutex o haya RESET
    if (cur->wake_reason == 1) { // Timeout (no usado con WAIT_FOREVER)
        remove_waiter(sem, cur); // Saca
        cur->waiting_on = NULL; // Limpia
        if (sem->pip) { // Si había herencia
            sem_update_priority(sem->owner); // Recalcula dueño (puede bajar)
        } // Fin recálculo
        return -1; // Falla
    } // Fin timeout
    if (cur->wake_reason == 2) { // RESET watchdog durante la espera (típico S1)
        cur->waiting_on = NULL; // Limpia (cola ya vaciada por reset)
        return -1; // Falla → DIST_ABORT en bc_dist
    } // Fin reset
    cur->waiting_on = NULL; // Limpia
    return 0; // Éxito: sem_give le transfirió ownership
} // Fin sem_take

int sem_give(sem_t *sem) { // Libera recurso y despierta a alguien
    task_t *cur = rtos_current(); // Quién libera
    if (!sem || !cur) { // Valida
        return -1; // Error
    } // Fin validación

    if (sem->type == SEM_TYPE_BINARY) { // Caso bus_sem
        if (sem->nwaiters > 0) { // Si hay esperando (bc_dist)
            task_t *next = highest_waiter(sem); // Elige al mejor (único)
            remove_waiter(sem, next); // Saca de cola
            next->state = TASK_READY; // Lista para correr
            next->waiting_on = NULL; // Limpia
            next->wake_reason = 0; // Despertar normal
            trace_event("WAKE", next, "%s", sem->name); // Traza WAKE bus
            if (next->effective_priority < cur->effective_priority) { // Si el despierto es más prio que yo
                cur->state = TASK_READY; // Cedo (bc_sched vuelve a READY tras cycle)
                rtos_schedule(); // Cambio inmediato
            } // Fin si preempts
        } else { // Si nadie espera
            sem->count = 1; // Deja ticket para el próximo take
        } // Fin si/sin waiters
        return 0; // Éxito
    } // Fin rama BINARY

    if (sem->owner != cur) { // MUTEX que NO poseo: ¿error o UNWIND post-reset?
        if (cur->lost_mutex) { // Si el watchdog me marcó (yo lo tenía al resetear)
            cur->lost_mutex = 0; // Limpia marca
            trace_event("UNWIND", cur, "%s", sem->name); // Traza UNWIND (firma S1 tras RESET)
            return 0; // No es error: el recurso ya se invalidó
        } // Fin caso UNWIND
        trace_event("GIVE_ERR", cur, "%s", sem->name); // Suelta indebida real
        return -1; // Error
    } // Fin si no soy dueño
    if (sem->count > 1) { // Si anidado (no ocurre en este modelo)
        sem->count--; // Descuenta
        return 0; // Sigue poseído
    } // Fin anidado

    trace_event("UNLOCK", cur, "%s", sem->name); // Traza fin de sección crítica
    if (sem->nwaiters > 0) { // Si hay bloqueados (bc_dist esperando)
        task_t *next = highest_waiter(sem); // Elige (bc_dist prio 3)
        remove_waiter(sem, next); // Saca
        sem->owner = next; // Transfiere propiedad directamente (sin hueco libre)
        sem->count = 1; // Marca tomado por next
        next->state = TASK_READY; // Lista
        next->waiting_on = NULL; // Limpia
        next->wake_reason = 0; // Normal
        trace_event("WAKE", next, "%s", sem->name); // Despierta con mutex en mano
        if (sem->pip) { // Si herencia (S2)
            sem_update_priority(next); // next ya no hereda de nadie (sigue 3 por base)
        } // Fin pip next
        sem_update_priority(cur); // Yo bajo: 3→7 en S2 (asi_met recupera base)
        if (next->effective_priority < cur->effective_priority) { // Si next más prio que yo
            cur->state = TASK_READY; // Cedo
            rtos_schedule(); // Cambio inmediato a bc_dist
        } // Fin preempt
    } else { // Si nadie espera
        sem->owner = NULL; // Libera del todo
        sem->count = 0; // A 0
        sem_update_priority(cur); // Recalcula (por si poseía otro mutex)
    } // Fin con/sin waiters
    return 0; // Éxito
} // Fin sem_give

void sem_reset_all(void) { // Watchdog: invalida todos los mutex
    for (int i = 0; i < sem_count; i++) { // Recorre semáforos
        if (sem_pool[i].owner) { // Si tenía dueño (asi_met en S1)
            sem_pool[i].owner->lost_mutex = 1; // Márcalo para UNWIND posterior
        } // Fin si tenía dueño
        sem_pool[i].owner = NULL; // Suelta dueño
        sem_pool[i].count = 0; // A 0
        sem_pool[i].nwaiters = 0; // Vacía cola (bloqueados pasan a READY en rtos_reset)
    } // Fin for
} // Fin sem_reset_all

void sem_global_reset(void) { // Limpieza total entre escenarios
    memset(sem_pool, 0, sizeof(sem_pool)); // Borra pool
    sem_count = 0; // Cero semáforos
} // Fin sem_global_reset

int sem_total(void) { // Cuántos hay (para snapshot)
    return sem_count; // Devuelve contador
} // Fin sem_total

sem_t *sem_at(int index) { // Acceso indexado (visor)
    if (index < 0 || index >= sem_count) { // Si fuera de rango
        return NULL; // Nulo
    } // Fin validación
    return &sem_pool[index]; // Puntero al semáforo
} // Fin sem_at
