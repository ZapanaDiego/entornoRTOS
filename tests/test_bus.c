/*
 * test_bus.c — Verifica 15 ciclos 1553 en 2 s (reloj de S0–S3).
 *
 * Corre S1 (cualquiera valdría: el bus es idéntico) y exige
 * bus1553_cycle_count()==15. Si el ciclo 125 ms o sim_stop fallan,
 * este test cae (mutación M8 lo demuestra).
 */
#include "bus1553.h" // bus1553_cycle_count
#include "scenario.h" // scenario_get/run (para correr S1)

#include <stdio.h> // printf

int main(void) { // Test del bus
    scenario_run(scenario_get(SCENARIO_S1), NULL); // Corre S1 sin guardar traza
    int cycles = bus1553_cycle_count(); // Lee ciclos: 2000 ms / 125 ms = 15
    int ok = (cycles == 15); // Exige exacto (2 s base)
    printf("bus: cycles=%d (esperado 15)\n", cycles); // Informa
    printf("%s\n", ok ? "PASS" : "FAIL"); // PASS/FAIL
    return ok ? 0 : 1; // Código para make test
} // Fin main
