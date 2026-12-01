/*
 * scenario.h — Definición y ejecución de S0/S1/S2/S3.
 *
 * Qué hace: declara scenario_result_t (resets, max_block, misses) y
 * scenario_run(cfg,out) que levanta RTOS+traza+pipe+mutex+bus+vuelo,
 * crea las 8 tareas y corre hasta sim_stop.
 *
 * Cobertura S0–S3: ESTE es el archivo que distingue escenarios.
 * S0={pip0,shared1,med3 5ms}, S1={0,1,150ms}, S2={1,1,150ms},
 * S3={0,0,150ms}. Cambiar shared_mutex decide si hay contención.
 */
#ifndef SCENARIO_H // Guarda de inclusión
#define SCENARIO_H // Marca SCENARIO_H incluido

#include <stdio.h> // FILE* destino de la traza
#include "config.h" // scenario_config_t, scenario_id_t

typedef struct { // Resultado numérico de una corrida (firma del escenario)
    int resets; // Cuántos RESET watchdog hubo (0 o 3/7/15 según horizonte)
    uint64_t max_block_us; // Peor W medida (censurada a 125000 en S1)
    int deadline_misses; // Cuántos MISS (igual a resets en este modelo)
} scenario_result_t; // Tipo que verifican test_signatures y experimentos.py

const scenario_config_t *scenario_get(scenario_id_t id); // Devuelve fila S0..S3 de configs[]
scenario_result_t scenario_run(const scenario_config_t *cfg, FILE *out); // Ejecuta el escenario y devuelve su firma

#endif // Fin guarda SCENARIO_H
