/*
 * vxworks_like.h — Alias estilo VxWorks sobre la API propia (S0–S3).
 *
 * Qué hace: ofrece semMCreate/semBCreate/semTake/semGive/taskDelay/
 * taskSpawn con nombres VxWorks. semMCreate traduce SEM_INVERSION_SAFE
 * al flag pip: así el código de vuelo parece VxWorks sin serlo.
 *
 * Cobertura S0–S3: histórico/documental. El simulador actual usa
 * sem_mcreate directamente; este .h conserva la analogía con Reeves
 * (semMCreate con opción de herencia) para el artículo.
 */
#ifndef VXWORKS_LIKE_H // Guarda de inclusión
#define VXWORKS_LIKE_H // Marca VXWORKS_LIKE_H incluido

#include "rtos.h" // task_spawn, task_delay
#include "sem.h" // sem_mcreate, sem_take...
#include "pipe.h" // (incluido por simetría de API vuelo)

#define SEM_Q_PRIORITY 0x1 // Opción VxWorks: cola por prioridad (aquí sin efecto)
#define SEM_INVERSION_SAFE 0x2 // Opción VxWorks: activa herencia (→ pip=1)

#ifndef WAIT_FOREVER // Por si config.h no definió espera infinita
#define WAIT_FOREVER UINT64_MAX // Define espera infinita localmente
#endif // Fin del ifndef WAIT_FOREVER

static inline sem_t *semMCreate(const char *name, int options) { // Crea mutex estilo VxWorks
    return sem_mcreate(name, (options & SEM_INVERSION_SAFE) != 0); // Bit 0x2 → pip=1 (S2), si no → 0 (S0/S1/S3)
} // Fin semMCreate

static inline sem_t *semBCreate(const char *name) { // Crea binario estilo VxWorks
    return sem_bcreate(name); // Delega sin opciones (bus_sem)
} // Fin semBCreate

static inline int semTake(sem_t *sem, uint64_t timeout_us) { // Toma estilo VxWorks
    return sem_take(sem, timeout_us); // Delega a la implementación con PIP
} // Fin semTake

static inline int semGive(sem_t *sem) { // Libera estilo VxWorks
    return sem_give(sem); // Delega (UNLOCK/WAKE o UNWIND tras reset)
} // Fin semGive

static inline void taskDelay(uint64_t us) { // Retardo estilo VxWorks
    task_delay(us); // Delega a dormir SLEEPING
} // Fin taskDelay

static inline void taskSpawn(const char *name, int prio, void (*entry)(void)) { // Crear tarea estilo VxWorks
    (void)task_spawn(name, prio, entry); // Ignora retorno, como en VxWorks
} // Fin taskSpawn

#endif // Fin guarda VXWORKS_LIKE_H
