/*
 * test_context.c — Cambio de contexto switch.S + canarios (base S0–S3).
 *
 * Dos tareas a/b (prios 1/2) se intercalan 5 veces cada una vía
 * task_delay. Si switch.S corrompe rbp/rbx/r12-15 o la pila, runs_*
 * o los canarios fallan (mutación M9). No usa escenarios S0–S3, pero
 * valida el mecanismo que todos comparten.
 */
#include "rtos.h" // rtos_init/spawn/run/check_stacks, task_delay

#include <stdio.h> // printf

static volatile int runs_a; // Veces que corrió task_a (debe llegar a 5)
static volatile int runs_b; // Veces que corrió task_b (debe llegar a 5)

static void task_a(void) { // Tarea prio 1 (gana a b)
    for (int i = 0; i < 5; i++) { // 5 iteraciones
        runs_a++; // Cuenta una ejecución
        task_delay(1000); // Duerme 1 ms (cede a b y al scheduler)
    } // Fin for (al terminar retorna → TASK_DEAD)
} // Fin task_a

static void task_b(void) { // Tarea prio 2
    for (int i = 0; i < 5; i++) { // 5 iteraciones
        runs_b++; // Cuenta
        task_delay(1500); // Duerme 1,5 ms (patrón distinto para forzar intercalado)
    } // Fin for
} // Fin task_b

int main(void) { // Test de contexto
    rtos_init(); // Inicializa kernel (sin escenario de vuelo)
    task_spawn("a", 1, task_a); // Crea a prio 1
    task_spawn("b", 2, task_b); // Crea b prio 2
    rtos_run(); // Corre hasta que ambas mueran y no haya eventos

    int bad_stacks = rtos_check_stacks(); // Revisa canarios 0x5A... (0 = sanas)
    int ok = (runs_a == 5) && (runs_b == 5) && (bad_stacks == 0); // Exige 5+5 y pilas sanas

    printf("context: a=%d b=%d bad_stacks=%d\n", runs_a, runs_b, bad_stacks); // Informa
    printf("%s\n", ok ? "PASS" : "FAIL"); // Resultado
    return ok ? 0 : 1; // Código para make test
} // Fin main
