/*
 * main.c — CLI que ejecuta y muestra resultados ordenados por S0, S1, S2 y S3.
 *
 * Modos de ejecución:
 * - Individual: ./entornoRTOS --scenario s0|s1|s2|s3 (corre uno y muestra su bloque).
 * - Completo ordenado: ./entornoRTOS --scenario all (corre y muestra en orden
 *   estricto S0 -> S1 -> S2 -> S3, indicando qué representa cada escenario).
 * - Overrides (--med3-us, --phase-us, --select-us, --duration-us, --step-us...)
 *   permiten barridos de sensibilidad y robustez sin recompilar.
 */
#include "scenario.h" // scenario_get/run, scenario_config_t/result
#include "trace.h" // trace_disable_viewer para --no-viewer

#include <errno.h> // errno para strtoull
#include <stdio.h> // printf/fopen/perror
#include <stdlib.h> // strtoull
#include <string.h> // strcmp

static const char *scenario_label(scenario_id_t id) { // Devuelve descripción de cada escenario S0..S3
    switch (id) { // Según el identificador del escenario
        case SCENARIO_S0: return "S0 (Linea base: carga baja 5 ms, PIP off, mutex compartido)"; // Descripción S0
        case SCENARIO_S1: return "S1 (Fallo: carga alta 150 ms, PIP off, mutex compartido)"; // Descripción S1
        case SCENARIO_S2: return "S2 (Correccion: carga alta 150 ms, PIP on, mutex compartido)"; // Descripción S2
        case SCENARIO_S3: return "S3 (Control: carga alta 150 ms, PIP off, mutex separados)"; // Descripción S3
        default:          return "Escenario desconocido"; // Caso por defecto
    } // Fin switch
} // Fin scenario_label

static void print_scenario_result(const scenario_config_t *cfg, scenario_result_t r) { // Imprime el resultado etiquetado de un escenario
    printf("=== [%s] %s ===\n", cfg->name, scenario_label(cfg->id)); // Encabezado claro indicando si es S0, S1, S2 o S3
    printf("scenario=%s pip=%d shared=%d\n", // Línea de configuración efectiva
           cfg->name, cfg->pip, cfg->shared_mutex); // Nombre, herencia y mutex compartido
    printf("resets=%d deadline_misses=%d max_block_ms=%.3f\n", // Firma numérica (compatible con experimentos.py)
           r.resets, r.deadline_misses, (double)r.max_block_us / 1000.0); // Reinicios, misses y bloqueo máximo en ms
    if (r.resets > 0) { // Si el watchdog disparó reinicios
        printf("WATCHDOG: RESET\n"); // Indica que hubo reinicio por watchdog (S1)
    } else { // Si no hubo reinicios
        printf("OK\n"); // Indica que todos los trabajos cumplieron (S0, S2, S3)
    } // Fin estado watchdog
} // Fin print_scenario_result

static void usage(const char *prog) { // Imprime ayuda de línea de comandos en stderr
    fprintf(stderr, "usage: %s --scenario s0|s1|s2|s3|all [--out file] [--no-viewer] [--duration-us n] [--step-us n] [--med3-us n] [--phase-us n] [--select-us n] [--med1-period-us n] [--med2-period-us n]\n", prog); // Sintaxis CLI
} // Fin usage

static int read_us(const char *arg, uint64_t *value) { // Lee y valida un entero positivo en microsegundos
    char *end; // Puntero al primer carácter no numérico
    if (*arg < '0' || *arg > '9') return -1; // Rechaza si no empieza por dígito
    errno = 0; // Limpia errno antes de strtoull
    unsigned long long n = strtoull(arg, &end, 10); // Convierte cadena en base 10
    if (errno || *end || n == 0 || n > 60000000ULL) return -1; // Valida rango (1 us a 60 s)
    *value = (uint64_t)n; // Guarda el valor convertido
    return 0; // Éxito
} // Fin read_us

static void apply_overrides(scenario_config_t *cfg, const scenario_config_t *overrides) { // Aplica parámetros CLI sobre la config base
    if (overrides->med3_wcet_us) cfg->med3_wcet_us = overrides->med3_wcet_us; // Override de carga de med_3
    if (overrides->asi_phase_us) cfg->asi_phase_us = overrides->asi_phase_us; // Override de fase inicial de ASI/MET
    if (overrides->select_us) cfg->select_us = overrides->select_us; // Override de sección crítica de select()
    if (overrides->med1_period_us) cfg->med1_period_us = overrides->med1_period_us; // Override de período de med_1
    if (overrides->med2_period_us) cfg->med2_period_us = overrides->med2_period_us; // Override de período de med_2
} // Fin apply_overrides

int main(int argc, char **argv) { // Punto de entrada principal del simulador
    const char *scenario = NULL; // Argumento de --scenario
    const char *out_path = NULL; // Argumento de --out

    scenario_config_t overrides = {0}; // Estructura de overrides inicializada en cero

    for (int i = 1; i < argc; i++) { // Recorre argumentos de línea de comandos
        if (strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) { // Opción --scenario
            scenario = argv[++i]; // Guarda "s0", "s1", "s2", "s3" o "all"
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) { // Opción --out
            out_path = argv[++i]; // Guarda ruta del archivo de traza
        } else if (strcmp(argv[i], "--no-viewer") == 0) { // Opción --no-viewer
            trace_disable_viewer(); // Desactiva generación de out/sX_data.js
        } else { // Opciones numéricas en microsegundos
            uint64_t *value = NULL; // Puntero al parámetro que se modificará
            if (strcmp(argv[i], "--duration-us") == 0) value = &experiment_duration_us; // Horizonte de simulación
            else if (strcmp(argv[i], "--step-us") == 0) value = &experiment_step_us; // Paso de CPU
            else if (strcmp(argv[i], "--med3-us") == 0) value = &overrides.med3_wcet_us; // WCET de med_3
            else if (strcmp(argv[i], "--phase-us") == 0) value = &overrides.asi_phase_us; // Fase de ASI/MET
            else if (strcmp(argv[i], "--select-us") == 0) value = &overrides.select_us; // Crítica de select()
            else if (strcmp(argv[i], "--med1-period-us") == 0) value = &overrides.med1_period_us; // Período de med_1
            else if (strcmp(argv[i], "--med2-period-us") == 0) value = &overrides.med2_period_us; // Período de med_2
            if (!value || i + 1 >= argc || read_us(argv[++i], value)) { // Si la opción es inválida
                usage(argv[0]); // Muestra ayuda
                return 2; // Retorna código 2 por error de argumentos
            } // Fin validación de opción numérica
        } // Fin cadena if/else de argumentos
    } // Fin bucle de argumentos

    if (!scenario) { // Si no se especificó --scenario
        usage(argv[0]); // Muestra ayuda
        return 2; // Retorna código 2
    } // Fin guarda --scenario

    if (strcmp(scenario, "all") == 0) { // Modo ordenado completo: ejecuta S0, S1, S2 y S3 en orden
        static const scenario_id_t order[] = { // Orden canónico de presentación S0 -> S1 -> S2 -> S3
            SCENARIO_S0, SCENARIO_S1, SCENARIO_S2, SCENARIO_S3 // Los 4 escenarios en orden
        }; // Fin arreglo de orden
        for (size_t i = 0; i < 4; i++) { // Recorre S0, S1, S2 y S3 en secuencia
            scenario_config_t cfg = *scenario_get(order[i]); // Obtiene configuración base del escenario i
            apply_overrides(&cfg, &overrides); // Aplica overrides si se pasaron por CLI
            scenario_result_t r = scenario_run(&cfg, NULL); // Ejecuta el escenario i
            print_scenario_result(&cfg, r); // Imprime su bloque identificado por S0, S1, S2 o S3
        } // Fin bucle S0..S3
        return 0; // Termina con éxito tras mostrar S0, S1, S2 y S3 en orden
    } // Fin modo --scenario all

    scenario_id_t id; // Identificador del escenario individual elegido
    if (strcmp(scenario, "s0") == 0) { // Si pidió s0
        id = SCENARIO_S0; // Escenario S0 (línea base)
    } else if (strcmp(scenario, "s1") == 0) { // Si pidió s1
        id = SCENARIO_S1; // Escenario S1 (fallo sin PIP)
    } else if (strcmp(scenario, "s2") == 0) { // Si pidió s2
        id = SCENARIO_S2; // Escenario S2 (corrección con PIP)
    } else if (strcmp(scenario, "s3") == 0) { // Si pidió s3
        id = SCENARIO_S3; // Escenario S3 (control mutex separados)
    } else { // Si el nombre no coincide
        usage(argv[0]); // Muestra ayuda
        return 2; // Error de argumentos
    } // Fin selección de escenario

    scenario_config_t cfg = *scenario_get(id); // Copia configuración base del escenario elegido
    apply_overrides(&cfg, &overrides); // Aplica overrides de línea de comandos

    FILE *out = NULL; // Puntero al archivo de traza de salida
    if (out_path) { // Si se indicó --out
        out = fopen(out_path, "w"); // Abre archivo de traza para escritura
        if (!out) { // Si falló la apertura
            perror(out_path); // Informa error del sistema
            return 1; // Retorna código 1
        } // Fin error fopen
    } // Fin apertura --out

    scenario_result_t r = scenario_run(&cfg, out); // Ejecuta la simulación del escenario
    if (out) { // Si había archivo abierto
        fclose(out); // Cierra el archivo de traza
    } // Fin fclose

    print_scenario_result(&cfg, r); // Muestra el resultado indicando claramente si es S0, S1, S2 o S3
    return 0; // Fin exitoso de main
} // Fin main
