/*
 * bus1553.h — Ciclo periódico 1553 a 8 Hz (reloj del plazo de 125 ms).
 *
 * Qué hace: abstrae el bus como semáforo binario bus_sem. bc_sched lo
 * libera cada 125 ms (bus1553_cycle) y bc_dist lo espera (bus1553_wait).
 * El contador cuenta jobs 1..15 en 2 s (31 en 4 s, 63 en 8 s).
 *
 * Cobertura S0–S3: idéntico en los 4. En S1 el chequeo de bc_sched ve
 * bc_dist_done==0 y dispara MISS+RESET; en S0/S2/S3 siempre lo ve ==1.
 */
#ifndef BUS1553_H // Guarda de inclusión

#define BUS1553_H // Marca BUS1553_H incluido

/*
 * Modelo del ciclo de bus 1553 a 8 Hz (125 ms). // Explica la abstracción
 * // Línea en blanco dentro del comentario
 * El bus se representa con un semáforo binario: bc_sched lo libera al // Cómo se modela
 * inicio de cada ciclo y bc_dist lo toma para distribuir los datos. // Quién produce/consume
 */

void bus1553_init(void); // Crea bus_sem=0 y pone ciclos a 0
void bus1553_cycle(void); // Cuenta ciclo y hace sem_give → despierta bc_dist
int bus1553_wait(void); // bc_dist espera el inicio del siguiente ciclo
int bus1553_cycle_count(void); // Lee cuántos ciclos van (== nº de job)

#endif // Fin guarda BUS1553_H
