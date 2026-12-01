/*
 * flight_sw.c — Las 7 tareas de vuelo + watchdog (comportamiento S0–S3).
 *
 * bc_sched (prio 1): cada 125 ms; si bc_dist_done==0 → MISS+RESET.
 * bc_dist (prio 3): espera bus, pipe_write_selected bajo mutex, mide W;
 *   S1 se queda WAIT, S2 hereda y pasa, S3 nunca espera, S0 espera 14 ms.
 * asi_met (prio 7): retiene mutex 3 ms; expropiada en S1.
 * med_1/2/3 (prios 4-6): interferencia; med_3 5 ms S0 vs 150 ms S1/S2/S3.
 */
#include "flight_sw.h" // Prototipos + bc_dist_done + misses
#include "bus1553.h" // bus1553_cycle/wait/count
#include "vxworks_like.h" // (API análoga VxWorks, aquí solo referencia)
#include "trace.h" // MISS, DIST_REL, DIST_ABORT/DONE, BURST

volatile int bc_dist_done = 1; // 1=al día, 0=job pendiente (lo fija bc_dist, lo lee sched)
int flight_deadline_misses = 0; // MISS acumulados (3 en S1-2s, 0 en resto)

static sem_t *g_asi_mutex; // Mutex que toma asi_met (compartido o privado)
static sem_t *g_dist_mutex; // Mutex que toma bc_dist (igual o distinto según S3)
static pipe_t *g_pipe; // Tubo de datos común
static scenario_config_t g_config; // Copia de cfg S0..S3 (fase, med3, períodos)
static uint64_t g_max_block_us; // Peor W observada (max_block_ms de la firma)

static rtos_fd_set g_rfds; // Conjunto de lectura reutilizado por asi_met
static uint8_t g_packet[64]; // Paquete que bc_dist escribe (contenido irrelevante)
static uint8_t g_data[64]; // Buffer donde asi_met lee

static void wait_until(uint64_t t) { // Duerme hasta tiempo absoluto t
    uint64_t now = rtos_now_us(); // Lee reloj virtual
    if (t > now) { // Si t está en el futuro
        task_delay(t - now); // Duerme la diferencia
    } // Fin si futuro (si t<=now no espera: ya toca correr)
} // Fin wait_until

void flight_sw_init(sem_t *asi_mutex, sem_t *dist_mutex, pipe_t *pipe, // Guarda contexto de vuelo
                    const scenario_config_t *cfg) { // Config S0..S3 elegida
    g_asi_mutex = asi_mutex; // Guarda mutex ASI
    g_dist_mutex = dist_mutex; // Guarda mutex DIST (igual en S0/S1/S2, distinto en S3)
    g_pipe = pipe; // Guarda pipe
    g_config = *cfg; // Copia fase, med3, períodos, pip, shared
    g_max_block_us = 0; // Reinicia peor espera
    bc_dist_done = 1; // Empieza al día (ningún job pendiente)
    flight_deadline_misses = 0; // Cero MISS
} // Fin flight_sw_init

uint64_t flight_max_block_us(void) { // Getter de la métrica
    return g_max_block_us; // Devuelve peor W en µs
} // Fin flight_max_block_us

void bc_sched(void) { // Watchdog + reloj 1553, prio 1 (máxima real)
    uint64_t next = CYCLE_US; // Primer chequeo a los 125 ms
    for (;;) { // Bucle infinito de ciclos
        wait_until(next); // Duerme hasta el próximo ciclo
        next += CYCLE_US; // Programa el siguiente (+125 ms)

        if (!bc_dist_done) { // Si el job anterior SIGUE pendiente → plazo perdido
            flight_deadline_misses++; // Cuenta un MISS
            trace_event("MISS", rtos_current(), "bc_dist"); // Traza el incumplimiento
            /* WATCHDOG: invalida mutex, libera bloqueados, cuenta reset (S1) */
            rtos_reset();
            bc_dist_done = 1; // Marca recuperado para no contar doble
        } // Fin si hubo incumplimiento (típico 3 veces en S1)

        bc_dist_done = 0; // Nuevo ciclo empieza pendiente (debe completarlo bc_dist)
        trace_event("DIST_REL", rtos_current(), "%d", bus1553_cycle_count() + 1); // Anuncia job N+1
        bus1553_cycle(); // Libera bus_sem → despierta a bc_dist
        cpu_work(BC_SCHED_WCET_US); // Consume 0,1 ms tras liberar (por eso q_i=+.1 ms)
    } // Fin for infinito
} // Fin bc_sched

void bc_dist(void) { // Distribuidor medido, prio 3 (la víctima en S1)
    for (;;) { // Bucle de jobs
        if (bus1553_wait() != 0) { // Espera inicio de ciclo; si reset interrumpió
            continue; // Reintenta esperar (no mide este intento fallido)
        } // Fin si wait falló

        int job = bus1553_cycle_count(); // Nº de job actual (1..15)
        int generation = rtos_reset_count(); // Generación pre-mutex (detecta reset)
        uint64_t t0 = rtos_now_us(); // Marca q_i: instante de la solicitud
        int rc = pipe_write_selected(g_pipe, g_dist_mutex, g_packet, // Pide mutex y notifica 3 ms
                                     (int)sizeof(g_packet), job); // Pasa job para traza DIST_*
        uint64_t dt = rtos_now_us() - t0; // W+L local: desde pedir hasta retornar
        if (dt > g_max_block_us) { // Si es el peor hasta ahora
            g_max_block_us = dt; // Actualiza máximo (censurado en S1 a ~125 ms)
        } // Fin actualización máximo

        if (rc >= 0) { // Si logró escribir (no hubo reset en medio)
            cpu_work(BC_DIST_WCET_US); // Trabajo posterior 2 ms fuera del mutex
        } // Fin si escribió (en S1 abortado se salta estos 2 ms)
        if (rc < 0 || generation != rtos_reset_count()) { // Si falló o hubo RESET durante el job
            trace_event("DIST_ABORT", rtos_current(), "%d", job); // Marca cancelado (no cuenta R)
            continue; // Pasa al siguiente ciclo (el job se pierde)
        } // Fin si abortado
        trace_event("DIST_DONE", rtos_current(), "%d", job); // Marca éxito f_i
        bc_dist_done = 1; // Avisa a bc_sched que cumplió (evita MISS)
    } // Fin for infinito
} // Fin bc_dist

void asi_met(void) { // Científica baja prioridad que RETIENE el mutex
    uint64_t next = g_config.asi_phase_us; // Primer despertar: 499 ms (1 ms antes job 4)
    for (;;) { // Bucle periódico 500 ms
        wait_until(next); // Espera su fase
        next += ASI_PERIOD_US; // Programa siguiente (+500 ms)

        RTOS_FD_ZERO(&g_rfds); // Limpia conjunto de lectura
        (void)rtos_select(g_asi_mutex, g_pipe, g_pipe->id + 1, // Llama select bajo mutex 3 ms
                          &g_rfds, NULL, WAIT_FOREVER, g_config.select_us); // Crítica = SELECT_WCET_US
        (void)pipe_read(g_pipe, g_data, (int)sizeof(g_data)); // Lee lo que haya (vacía tubo)
    } // Fin for
} // Fin asi_met (en S1 es expropiada dentro de select y no suelta a tiempo)

static void med_task(uint64_t period_us, uint64_t wcet_us) { // Plantilla de interferencia
    uint64_t next = 0; // Primera activación inmediata en t=0
    for (;;) { // Bucle periódico
        wait_until(next); // Espera su período
        next += period_us; // Programa siguiente
        cpu_work(wcet_us); // Consume CPU (aquí retrasa a asi_met en S1)
    } // Fin for
} // Fin med_task

void med_1(void) { // Interferencia prio 4
    med_task(g_config.med1_period_us, MED1_WCET_US); // 3 ms cada 20 ms
} // Fin med_1

void med_2(void) { // Interferencia prio 5
    med_task(g_config.med2_period_us, MED2_WCET_US); // 4 ms cada 25 ms
} // Fin med_2

void med_3(void) { // Ráfaga prio 6 (la que decide S0 vs S1)
    uint64_t next = 0; // Primera ráfaga en t=0
    for (;;) { // Bucle cada 500 ms
        wait_until(next); // Espera período
        next += MED3_PERIOD_US; // +500 ms
        trace_event("BURST", rtos_current(), "compression"); // Marca ráfaga en traza
        cpu_work(g_config.med3_wcet_us); // 5 ms en S0 (pasa) o 150 ms en S1/S2/S3 (S1 falla)
    } // Fin for
} // Fin med_3

void t_exec(void) { // Ociosa prio 99 (nunca elegida si hay otra READY)
    for (;;) { // Bucle infinito
        task_delay(1000000ULL); // Duerme 1 s cada vez
    } // Fin for
} // Fin t_exec
