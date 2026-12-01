/*
 * pipe.c — Tubo circular + select() bajo mutex (recurso S0–S2, libre en S3).
 *
 * S0/S1/S2: rtos_select (ASI/MET) y pipe_write_selected (bc_dist) usan el
 * MISMO mutex → en S1 bc_dist hace WAIT 124,9 ms censurada; en S2 la
 * herencia la reduce a 2 ms; en S0 a 14 ms. S3 usa mutex distintos → 0 ms.
 * pipe_write_selected respeta generación reset para no contar trabajo
 * cancelado como válido (DIST_ABORT).
 */
#include "pipe.h" // pipe_t, rtos_select, PIPE_SIZE
#include "rtos.h" // rtos_current, rtos_reset_count, cpu_work, WAIT_FOREVER
#include "trace.h" // DIST_REQ/GOT/CS, LOCK vía sem_take
#include "trace.h" // Repetido original: garantiza macro trace_event visible

#include <string.h> // memset para pipe_global_reset

static pipe_t pipe_pool[MAX_PIPES]; // Almacén estático de pipes (solo se usa 1)
static int pipe_count; // Cuántos pipes se han creado en este scenario_run

pipe_t *pipe_create(void) { // Reserva un pipe
    if (pipe_count >= MAX_PIPES) { // Si se acabó el pool
        return NULL; // Falla (nunca ocurre: solo hay 1 pipe)
    } // Fin guarda pool
    pipe_t *p = &pipe_pool[pipe_count]; // Toma el siguiente libre
    memset(p, 0, sizeof(*p)); // Limpia bytes, head, tail, count
    p->id = pipe_count++; // Asigna id y avanza contador
    p->head = 0; // Lector al inicio
    p->tail = 0; // Escritor al inicio
    p->count = 0; // Vacío
    return p; // Devuelve el pipe listo
} // Fin pipe_create

int pipe_has_data(const pipe_t *p) { // ¿Hay algo para leer?
    return p && p->count > 0; // 1 si existe y no está vacío
} // Fin pipe_has_data

int pipe_has_space(const pipe_t *p) { // ¿Cabe algo para escribir?
    return p && p->count < PIPE_SIZE; // 1 si existe y no está lleno
} // Fin pipe_has_space

int pipe_write(pipe_t *p, const void *data, int len) { // Copia cruda SIN mutex
    if (!p || !data || len <= 0) { // Valida punteros y longitud
        return 0; // Nada que escribir
    } // Fin validación
    const uint8_t *src = (const uint8_t *)data; // Vista byte a byte de la fuente
    int n = len; // Cuánto se intentará escribir
    if (n > PIPE_SIZE - p->count) { // Si no cabe todo
        n = PIPE_SIZE - p->count; // Recorta a lo que cabe
    } // Fin recorte
    for (int i = 0; i < n; i++) { // Copia byte a byte
        p->buf[p->tail] = src[i]; // Escribe en cola
        p->tail = (p->tail + 1) % PIPE_SIZE; // Avanza circular
        p->count++; // Un byte más ocupado
    } // Fin for copia
    return n; // Devuelve bytes escritos
} // Fin pipe_write

/* Notify select waiters under the same mutex used to register interest. */ // Nota original: misma idea que Reeves
int pipe_write_selected(pipe_t *p, sem_t *mutex, const void *data, int len, int job) { // Escritura de bc_dist BAJO mutex
    int generation = rtos_reset_count(); // Generación pre-take: detecta RESET durante la espera
    trace_event("DIST_REQ", rtos_current(), "%d", job); // Marca q_i: bc_dist pide el mutex (job N)
    if (sem_take(mutex, WAIT_FOREVER) != 0) { // PIDE mutex; en S1 bloquea aquí (WAIT)
        return -1; // Si reset/timeout interrumpió → trabajo abortado
    } // Fin take
    trace_event("DIST_GOT", rtos_current(), "%d", job); // Marca a_i: ya tiene el mutex
    cpu_work(PIPE_NOTIFY_US); // Sección crítica 3 ms (L inicial) con preemptions
    int written = -1; // Por defecto: no válido si hubo reset en medio
    if (generation == rtos_reset_count()) { // Si NO hubo watchdog durante take+crítica
        trace_event("DIST_CS", rtos_current(), "%d", job); // Marca que entra a copiar
        written = pipe_write(p, data, len); // Copia 64 B al tubo
    } // Fin si misma generación (si hubo reset, se salta y written queda -1)
    sem_give(mutex); // Suelta mutex (UNLOCK + despierta waiter, o UNWIND si hubo reset)
    return written; // >=0 válido, -1 abortado (flight_sw contará DIST_ABORT)
} // Fin pipe_write_selected

int pipe_read(pipe_t *p, void *data, int len) { // Lee lo que dejó bc_dist
    if (!p || !data || len <= 0) { // Valida
        return 0; // Nada
    } // Fin validación
    uint8_t *dst = (uint8_t *)data; // Destino byte a byte
    int n = len; // Cuánto quiere leer
    if (n > p->count) { // Si pide más de lo que hay
        n = p->count; // Recorta a lo disponible
    } // Fin recorte
    for (int i = 0; i < n; i++) { // Copia
        dst[i] = p->buf[p->head]; // Lee cabeza
        p->head = (p->head + 1) % PIPE_SIZE; // Avanza circular
        p->count--; // Un byte menos
    } // Fin for
    return n; // Bytes leídos
} // Fin pipe_read

int rtos_select(sem_t *mutex, pipe_t *p, int nfds, // select() de ASI/MET sobre el mutex interno
                rtos_fd_set *readfds, rtos_fd_set *writefds, // Conjuntos a rellenar
                uint64_t timeout_us, uint64_t critical_us) { // Timeout y duración crítica
    (void)nfds; // Ignora nfds (compatibilidad con API select clásica)
    if (!mutex || !p) { // Valida mutex y pipe
        return -1; // Error de parámetros
    } // Fin validación
    if (sem_take(mutex, WAIT_FOREVER) != 0) { // TOMA mutex (LOCK si libre; en S1/S2 ya lo tiene ASI)
        return -1; // Abortado por reset
    } // Fin take

    /* Sección crítica que modela el mutex interno de select(). */ // Ventana vulnerable 3 ms
    cpu_work(critical_us); // Consume crítica con preemptions (aquí la expropian med_*)

    int ready = 0; // Supone nada listo
    if (readfds) { // Si interesa lectura
        RTOS_FD_ZERO(readfds); // Limpia conjunto
        if (pipe_has_data(p)) { // Si hay datos
            RTOS_FD_SET(p->id, readfds); // Marca listo
            ready = 1; // Hay algo
        } // Fin si hay datos
    } // Fin readfds
    if (writefds) { // Si interesa escritura
        RTOS_FD_ZERO(writefds); // Limpia
        if (pipe_has_space(p)) { // Si cabe
            RTOS_FD_SET(p->id, writefds); // Marca listo
            ready = 1; // Hay espacio
        } // Fin si hay espacio
    } // Fin writefds

    sem_give(mutex); // SUELTA mutex (UNLOCK normal)

    if (!ready && timeout_us != 0 && timeout_us != WAIT_FOREVER) { // Si nada listo y hay timeout finito
        task_delay(timeout_us); // Duerme ese plazo (aquí siempre WAIT_FOREVER → no duerme)
    } // Fin timeout
    return ready; // 0/1: si había datos/espacio
} // Fin rtos_select

void pipe_global_reset(void) { // Limpieza entre scenario_run
    memset(pipe_pool, 0, sizeof(pipe_pool)); // Borra todos los pipes
    pipe_count = 0; // Reinicia contador
} // Fin pipe_global_reset
