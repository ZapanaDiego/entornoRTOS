/*
 * sem.h — Mutex con herencia opcional + binarios (corazón S1 vs S2).
 *
 * Qué hace: declara sem_t (dueño, cola waiters, flag pip) y API
 * sem_mcreate/sem_bcreate/sem_take/sem_give. Aquí se decide si el
 * bloqueo se acota (S2) o no (S1).
 *
 * Cobertura S0–S3:
 * - S0/S1: mutex "select_mutex" con pip=0 → sin INHERIT, espera larga.
 * - S2: mismo mutex con pip=1 → INHERIT 7→3, espera 2 ms.
 * - S3: dos mutex distintos con pip=0 pero sin contención → espera 0.
 */
#ifndef SEM_H // Guarda de inclusión
#define SEM_H // Marca SEM_H incluido

#include "rtos.h" // task_t, MAX_TASKS, WAIT_FOREVER

typedef enum { // Clases de semáforo del modelo
    SEM_TYPE_MUTEX = 0, // Exclusión mutua con dueño (select_mutex)
    SEM_TYPE_BINARY // Contador 0/1 sin dueño (bus_sem del 1553)
} sem_type_t; // Tipo de semáforo

struct sem { // Estructura del semáforo/mutex
    int id; // Índice en sem_pool
    const char *name; // Nombre ("select_mutex", "bus_sem"...) para traza
    sem_type_t type; // MUTEX o BINARY (comportamiento distinto en take/give)
    int pip; // 1=herencia activa (S2), 0=apagada (S0/S1/S3)
    task_t *owner; // Dueño actual si MUTEX (NULL si libre)
    int count; // Recuento: 1 si tomado / anidado, 0 si libre; binario 0/1
    task_t *waiters[MAX_TASKS]; // Cola de bloqueados esperando este recurso
    int nwaiters; // Cuántos hay en waiters
}; // sem_t definido en rtos.h como typedef previo

sem_t *sem_mcreate(const char *name, int pip); // Crea MUTEX con/sin herencia
sem_t *sem_bcreate(const char *name); // Crea BINARY sin herencia (bus)
int sem_take(sem_t *sem, uint64_t timeout_us); // Pide recurso o bloquea (WAIT/INHERIT)
int sem_give(sem_t *sem); // Libera y despierta al mejor waiter (UNLOCK/WAKE)
void sem_update_priority(task_t *t); // Recalcula eff según waiters (núcleo PIP)
void sem_reset_all(void); // Watchdog: suelta dueños, marca lost_mutex, vacía colas
void sem_global_reset(void); // Limpieza total entre scenario_run
int sem_total(void); // Cuántos semáforos existen (snapshot del visor)
sem_t *sem_at(int index); // Acceso por índice para traza/visor

#endif // Fin guarda SEM_H
