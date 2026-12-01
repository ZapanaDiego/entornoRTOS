/*
 * config.h — Parámetros globales y definición de escenarios S0–S3.
 *
 * Qué hace: centraliza límites (tareas, semáforos, pipes, pilas),
 * tiempos sintéticos en microsegundos y la estructura scenario_config_t.
 * No tiene lógica: solo constantes que calibran el fallo.
 *
 * Cobertura S0–S3:
 * - S0 usa MED3_WCET_LOW_US (5 ms) + mutex compartido + pip=0 → 0 fallos.
 * - S1 usa MED3_WCET_HIGH_US (150 ms) + compartido + pip=0 → 3 fallos.
 * - S2 igual que S1 pero pip=1 (herencia) → 0 fallos.
 * - S3 igual carga que S1 pero shared_mutex=0 (dos mutex) → 0 fallos.
 * - ASI_PHASE_US=499000 hace que ASI/MET tome el mutex 1 ms antes del
 *   trabajo 4 de bc_dist (500 ms): el choque que se estudia en S1/S2.
 */
#ifndef CONFIG_H // Guarda de inclusión: evita incluir dos veces este .h
#define CONFIG_H // Marca que CONFIG_H ya fue incluido

#include <stdint.h> // Tipos enteros fijos (uint64_t) para tiempo virtual

#define MAX_TASKS 10 // Máximo de tareas simultáneas en task_pool
#define MAX_SEMS 8 // Máximo de semáforos/mutex en sem_pool
#define MAX_PIPES 4 // Máximo de pipes en pipe_pool
#define STACK_SIZE (64 * 1024) // Pila privada por tarea: 64 KiB

#define WAIT_FOREVER UINT64_MAX // Espera infinita: nunca despierta por timeout

/* Tiempo simulado en microsegundos. */ // Aclara unidad de todo el modelo
#define SIM_DURATION_US 2000000ULL // Duración base: 2 s = 15 trabajos de 125 ms
extern uint64_t experiment_duration_us; // Variable: horizonte real (CLI --duration-us)
extern uint64_t experiment_step_us; // Variable: paso máx. de cpu_work (CLI --step-us)
#define CYCLE_US 125000ULL // Período bus 1553: 125 ms = 8 Hz

/* ASI/MET: despierta justo antes del ciclo de 500 ms para tomar el mutex. */ // Intención de la fase
#define ASI_PHASE_US 499000ULL // Primer despertar ASI/MET: 499 ms (1 ms antes del job 4)
#define ASI_PERIOD_US 500000ULL // Período ASI/MET: cada 500 ms

/* Sección crítica de select(): ventana donde ASI/MET puede ser expropiada. */ // Ventana vulnerable
#define SELECT_WCET_US 3000ULL // Costo crítico ASI/MET dentro del mutex: 3 ms
#define PIPE_NOTIFY_US 3000ULL // Costo bc_dist notificando bajo mutex: 3 ms

#define BC_DIST_WCET_US 2000ULL // Trabajo posterior de bc_dist fuera del mutex: 2 ms
#define BC_SCHED_WCET_US 100ULL // Costo bc_sched tras liberar bus_sem: 0,1 ms

#define MED1_PERIOD_US 20000ULL // Período tarea media 1: 20 ms
#define MED1_WCET_US 3000ULL // Costo med_1 por activación: 3 ms
#define MED2_PERIOD_US 25000ULL // Período tarea media 2: 25 ms
#define MED2_WCET_US 4000ULL // Costo med_2 por activación: 4 ms
#define MED3_PERIOD_US 500000ULL // Período med_3: 500 ms (ráfaga de compresión)
#define MED3_WCET_HIGH_US 150000ULL // med_3 alta (S1/S2/S3): 150 ms, provoca inversión
#define MED3_WCET_LOW_US 5000ULL // med_3 baja (S0): 5 ms, línea base sin fallo

typedef enum { // Enumera los 4 escenarios del estudio
    SCENARIO_S0 = 0, // S0: base carga baja
    SCENARIO_S1, // S1: fallo sin herencia
    SCENARIO_S2, // S2: parche con herencia
    SCENARIO_S3 // S3: control sin recurso compartido
} scenario_id_t; // Tipo para elegir escenario

typedef struct { // Configuración concreta de una corrida
    scenario_id_t id; // Cuál escenario (S0..S3)
    const char *name; // Nombre corto "S0".."S3" para traza
    int pip; // 1=herencia activa (solo S2), 0=apagada
    int shared_mutex; // 1=un mutex común, 0=dos mutex (solo S3 separa)
    uint64_t med3_wcet_us; // Carga med_3 de esta corrida (5 ms o 150 ms)
    uint64_t asi_phase_us; // Fase inicial ASI/MET (defecto 499000)
    uint64_t select_us; // Crítica ASI/MET (defecto SELECT_WCET_US)
    uint64_t med1_period_us; // Período med_1 (sensibilidad puede variarlo)
    uint64_t med2_period_us; // Período med_2 (sensibilidad puede variarlo)
} scenario_config_t; // Tipo que viaja de main→scenario→flight_sw

#endif // Fin de la guarda CONFIG_H
