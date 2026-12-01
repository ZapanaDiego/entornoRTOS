/*
 * flight_sw.h — Tareas de vuelo bc_sched/bc_dist/asi_met/med_1..3 (S0–S3).
 *
 * Qué hace: declara init, métricas y las 7 funciones-tarea. bc_sched es
 * el watchdog de 125 ms, bc_dist el trabajo medido por job, asi_met la
 * poseedora de baja prioridad, med_* la interferencia.
 *
 * Cobertura S0–S3:
 * - S0: med_3=5 ms → bc_dist siempre termina, 0 MISS.
 * - S1: med_3=150 ms sin PIP → 3 MISS/RESET en jobs 4,8,12 aprox.
 * - S2: igual carga con PIP → INHERIT salva los 3 choques.
 * - S3: mutex separados → bc_dist nunca WAIT, 0 MISS.
 */
#ifndef FLIGHT_SW_H // Guarda de inclusión
#define FLIGHT_SW_H // Marca FLIGHT_SW_H incluido

#include "rtos.h" // task_t, prioridades, tiempo
#include "sem.h" // sem_t para mutex
#include "pipe.h" // pipe_t y select

extern volatile int bc_dist_done; // 0=trabajo pendiente, 1=terminado (lo mira bc_sched)
extern int flight_deadline_misses; // Contador MISS acumulado del escenario

void flight_sw_init(sem_t *asi_mutex, sem_t *dist_mutex, pipe_t *pipe, // Guarda mutex/pipe/config globales
                    const scenario_config_t *cfg); // Copia cfg (fase, med3, períodos)
uint64_t flight_max_block_us(void); // Lee espera máxima W medida en bc_dist

void bc_sched(void); // Tarea prio 1: ciclo 125 ms + watchdog MISS/RESET
void bc_dist(void); // Tarea prio 3: espera bus, pide mutex, mide W, notifica
void asi_met(void); // Tarea prio 7: select() periódico que retiene el mutex
void med_1(void); // Tarea prio 4: interferencia 3 ms cada 20 ms
void med_2(void); // Tarea prio 5: interferencia 4 ms cada 25 ms
void med_3(void); // Tarea prio 6: ráfaga 5 o 150 ms cada 500 ms (+BURST)
void t_exec(void); // Tarea prio 99: ociosa, duerme 1 s (nunca interfiere)

#endif // Fin guarda FLIGHT_SW_H
