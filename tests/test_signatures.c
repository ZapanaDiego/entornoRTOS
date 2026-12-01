/*
 * test_signatures.c — Ejecuta y muestra los resultados ordenados por S0, S1, S2 y S3.
 *
 * Orden de presentación y verificación:
 * 1. S0 (Línea base: carga baja 5 ms, PIP off, mutex compartido) -> resets=0, misses=0, block=17.000 ms
 * 2. S1 (Fallo: carga alta 150 ms, PIP off, mutex compartido)    -> resets=3, misses=3, block=125.000 ms
 * 3. S2 (Corrección: carga alta 150 ms, PIP on, mutex compartido)-> resets=0, misses=0, block=5.000 ms
 * 4. S3 (Control: carga alta 150 ms, PIP off, mutex separados)   -> resets=0, misses=0, block=3.000 ms
 */
#include "scenario.h" // scenario_get/run y scenario_result_t

#include <stdio.h> // printf para mostrar tabla ordenada S0..S3

int main(void) { // Ejecuta los 4 escenarios en orden S0 -> S1 -> S2 -> S3
    scenario_result_t r0 = scenario_run(scenario_get(SCENARIO_S0), NULL); // 1ro: corre S0 (línea base)
    scenario_result_t r1 = scenario_run(scenario_get(SCENARIO_S1), NULL); // 2do: corre S1 (fallo sin PIP)
    scenario_result_t r2 = scenario_run(scenario_get(SCENARIO_S2), NULL); // 3ro: corre S2 (parche con PIP)
    scenario_result_t r3 = scenario_run(scenario_get(SCENARIO_S3), NULL); // 4to: corre S3 (control separado)

    printf("=== Resultados ordenados por escenario (S0 -> S1 -> S2 -> S3) ===\n"); // Encabezado general del reporte
    printf("[S0 - Base carga baja, PIP off, mutex compartido]   S0: resets=%d max_block_ms=%.3f misses=%d\n", // Fila 1: S0
           r0.resets, (double)r0.max_block_us / 1000.0, r0.deadline_misses); // Valores medidos de S0
    printf("[S1 - Fallo carga alta, PIP off, mutex compartido]  S1: resets=%d max_block_ms=%.3f misses=%d\n", // Fila 2: S1
           r1.resets, (double)r1.max_block_us / 1000.0, r1.deadline_misses); // Valores medidos de S1
    printf("[S2 - Parche carga alta, PIP on, mutex compartido]  S2: resets=%d max_block_ms=%.3f misses=%d\n", // Fila 3: S2
           r2.resets, (double)r2.max_block_us / 1000.0, r2.deadline_misses); // Valores medidos de S2
    printf("[S3 - Control carga alta, PIP off, mutex separados] S3: resets=%d max_block_ms=%.3f misses=%d\n", // Fila 4: S3
           r3.resets, (double)r3.max_block_us / 1000.0, r3.deadline_misses); // Valores medidos de S3

    /*
     * Valores de calibración congelados. No se usa "S1 >= 1": la firma // Nota original sobre exactitud
     * conductual exige exactamente 3 reinicios y los bloqueos esperados. // Protege contra mutaciones M1-M7
     */
    int ok = (r0.resets == 0) && (r0.deadline_misses == 0) && // Verifica firma exacta de S0
             (r0.max_block_us == 17000) && // S0: 14 ms espera + 3 ms crítica = 17 ms
             (r1.resets == 3) && (r1.deadline_misses == 3) && // Verifica firma exacta de S1
             (r1.max_block_us == 125000) && // S1: 125 ms censurado por watchdog
             (r2.resets == 0) && (r2.deadline_misses == 0) && // Verifica firma exacta de S2
             (r2.max_block_us == 5000) && // S2: 2 ms espera + 3 ms crítica = 5 ms
             (r3.resets == 0) && (r3.deadline_misses == 0) && // Verifica firma exacta de S3
             (r3.max_block_us == 3000); // S3: 0 ms espera + 3 ms crítica = 3 ms

    printf("%s\n", ok ? "PASS" : "FAIL"); // Imprime veredicto global
    return ok ? 0 : 1; // Retorna 0 si los 4 escenarios cumplen su firma
} // Fin main
