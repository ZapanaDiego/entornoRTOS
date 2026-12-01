/*
 * test_signatures.c — Firma conductual S0/S1/S2/S3 (test principal).
 *
 * S0 debe dar resets=0 misses=0 block=17000 µs; S1 resets=3 misses=3
 * block=125000 (censurado); S2 0/0/5000; S3 0/0/3000. Exige valores
 * EXACTOS, no solo "S1>=1": si PIP se rompe o cambia la carga, falla.
 */
#include "scenario.h" // scenario_get/run y scenario_result_t

#include <stdio.h> // printf PASS/FAIL

int main(void) { // Ejecuta los 4 escenarios sin archivo (out NULL → /dev/null)
    scenario_result_t r0 = scenario_run(scenario_get(SCENARIO_S0), NULL); // Corre S0 base 5 ms
    scenario_result_t r1 = scenario_run(scenario_get(SCENARIO_S1), NULL); // Corre S1 fallo 150 ms
    scenario_result_t r2 = scenario_run(scenario_get(SCENARIO_S2), NULL); // Corre S2 parche PIP
    scenario_result_t r3 = scenario_run(scenario_get(SCENARIO_S3), NULL); // Corre S3 control separados

    printf("S0: resets=%d max_block_ms=%.3f misses=%d\n", // Imprime firma S0
           r0.resets, (double)r0.max_block_us / 1000.0, r0.deadline_misses); // Convierte µs→ms
    printf("S1: resets=%d max_block_ms=%.3f misses=%d\n", // Imprime S1 (espera 3/125.000/3)
           r1.resets, (double)r1.max_block_us / 1000.0, r1.deadline_misses); // Firma del fallo
    printf("S2: resets=%d max_block_ms=%.3f misses=%d\n", // Imprime S2 (espera 0/5.000/0)
           r2.resets, (double)r2.max_block_us / 1000.0, r2.deadline_misses); // Firma del parche
    printf("S3: resets=%d max_block_ms=%.3f misses=%d\n", // Imprime S3 (espera 0/3.000/0)
           r3.resets, (double)r3.max_block_us / 1000.0, r3.deadline_misses); // Firma del control

    /*
     * Valores de calibración congelados. No se usa "S1 >= 1": la firma // Nota original: por qué exactos
     * conductual exige exactamente 3 reinicios y los bloqueos esperados. // Qué protege (mutaciones M1-M7)
     */
    int ok = (r0.resets == 0) && (r0.deadline_misses == 0) && // S0: 0 fallos
             (r0.max_block_us == 17000) && // S0: 14 ms espera + 3 ms crítica = 17 ms
             (r1.resets == 3) && (r1.deadline_misses == 3) && // S1: 3 RESET y 3 MISS
             (r1.max_block_us == 125000) && // S1: 125 ms censurado (compatibilidad)
             (r2.resets == 0) && (r2.deadline_misses == 0) && // S2: sin fallos
             (r2.max_block_us == 5000) && // S2: 2 ms espera + 3 ms crítica = 5 ms
             (r3.resets == 0) && (r3.deadline_misses == 0) && // S3: sin fallos
             (r3.max_block_us == 3000); // S3: 0 espera + 3 ms crítica = 3 ms

    printf("%s\n", ok ? "PASS" : "FAIL"); // Resultado legible por make test
    return ok ? 0 : 1; // 0 éxito, 1 fallo (mutaciones deben dar 1)
} // Fin main
