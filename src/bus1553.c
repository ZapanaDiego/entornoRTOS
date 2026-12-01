/*
 * bus1553.c — Bus 1553 abstraído como semáforo binario (común S0–S3).
 *
 * S0: 15 ciclos, bc_dist siempre alcanza → 0 MISS.
 * S1: mismos 15 ciclos pero 3 jobs no terminan → MISS+RESET en 625/1125/1625 ms.
 * S2/S3: 15 ciclos, todos terminan → 0 MISS.
 * El nº de job = bus1553_cycle_count() y es la unidad medida en el artículo.
 */
#include "bus1553.h" // Prototipos init/cycle/wait/count
#include "sem.h" // sem_bcreate/sem_give/sem_take para bus_sem
#include "rtos.h" // rtos_current para la traza BUS
#include "trace.h" // trace_event BUS

static sem_t *bus_sem; // Binario que une bc_sched (da) con bc_dist (toma)
static int cycle_count; // Cuántos ciclos 125 ms van (1..15 en 2 s)

void bus1553_init(void) { // Inicializa el bus al empezar cada scenario_run
    bus_sem = sem_bcreate("bus_sem"); // Crea binario en 0 (bc_dist espera)
    cycle_count = 0; // Reinicia contador de jobs
} // Fin bus1553_init

void bus1553_cycle(void) { // La llama bc_sched cada 125 ms
    cycle_count++; // Cuenta el nuevo ciclo/job
    if (bus_sem) { // Si el semáforo existe (siempre tras init)
        sem_give(bus_sem); // Libera → despierta a bc_dist (evento WAKE interno)
    } // Fin si hay bus_sem
    trace_event("BUS", rtos_current(), "cycle=%d", cycle_count); // Traza para visor (no sale en .txt)
} // Fin bus1553_cycle

int bus1553_wait(void) { // La llama bc_dist en bucle
    if (!bus_sem) { // Defensa si se llamó sin init
        return -1; // Error: sin bus no hay ciclos
    } // Fin guarda nulo
    return sem_take(bus_sem, WAIT_FOREVER); // Bloquea hasta el próximo ciclo
} // Fin bus1553_wait

int bus1553_cycle_count(void) { // Lectura del contador
    return cycle_count; // Devuelve jobs liberados hasta ahora
} // Fin bus1553_cycle_count
