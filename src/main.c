/*
 * main.c — CLI que elige S0/S1/S2/S3 y aplica overrides (barridos).
 *
 * S0: ./entornoRTOS --scenario s0 --out out/s0.txt
 * S1: --scenario s1 (falla 3) | S2: --scenario s2 (se salva) | S3: control.
 * Overrides (--med3-us, --phase-us, --select-us, --duration-us, --step-us...)
 * permiten barrido 79/80 ms, sensibilidad y robustez sin tocar código.
 */
#include "scenario.h" // scenario_get/run, scenario_config_t/result
#include "trace.h" // trace_disable_viewer para --no-viewer

#include <errno.h> // errno para strtoull
#include <stdio.h> // printf/fopen/perror
#include <stdlib.h> // strtoull
#include <string.h> // strcmp

static void usage(const char *prog) { // Imprime ayuda en stderr
    fprintf(stderr, "usage: %s --scenario s0|s1|s2|s3 [--out file] [--no-viewer] [--duration-us n] [--step-us n] [--med3-us n] [--phase-us n] [--select-us n] [--med1-period-us n] [--med2-period-us n]\n", prog); // Sintaxis completa CLI
} // Fin usage

static int read_us(const char *arg, uint64_t *value) { // Lee entero µs validado
    char *end; // Donde paró strtoull
    if (*arg < '0' || *arg > '9') return -1; // Debe empezar por dígito (sin negativos)
    errno = 0; // Limpia errno antes de convertir
    unsigned long long n = strtoull(arg, &end, 10); // Convierte decimal a entero
    if (errno || *end || n == 0 || n > 60000000ULL) return -1; // Falla si resto, 0 o >60 s
    *value = (uint64_t)n; // Guarda valor válido en la variable destino
    return 0; // Éxito
} // Fin read_us

int main(int argc, char **argv) { // Punto de entrada del simulador
    const char *scenario = NULL; // Qué escenario pidió el usuario (s0..s3)
    const char *out_path = NULL; // Dónde escribir traza (NULL = /dev/null interno)

    scenario_config_t overrides = {0}; // Overrides CLI: 0 = no tocar ese campo

    for (int i = 1; i < argc; i++) { // Recorre argumentos
        if (strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) { // Opción escenario
            scenario = argv[++i]; // Toma "s0"/"s1"/"s2"/"s3"
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) { // Opción salida
            out_path = argv[++i]; // Toma ruta del .txt
        } else if (strcmp(argv[i], "--no-viewer") == 0) { // Modo sin JS pesado
            trace_disable_viewer(); // Solo texto, útil en barridos rápidos
        } else { // Opciones numéricas --*-us
            uint64_t *value = NULL; // A qué campo de override apunta
            if (strcmp(argv[i], "--duration-us") == 0) value = &experiment_duration_us; // Horizonte 2/4/8 s
            else if (strcmp(argv[i], "--step-us") == 0) value = &experiment_step_us; // Paso 50/10/1 µs
            else if (strcmp(argv[i], "--med3-us") == 0) value = &overrides.med3_wcet_us; // Barrido carga med_3
            else if (strcmp(argv[i], "--phase-us") == 0) value = &overrides.asi_phase_us; // Sensibilidad fase ASI
            else if (strcmp(argv[i], "--select-us") == 0) value = &overrides.select_us; // Sensibilidad crítica
            else if (strcmp(argv[i], "--med1-period-us") == 0) value = &overrides.med1_period_us; // Sensibilidad T1
            else if (strcmp(argv[i], "--med2-period-us") == 0) value = &overrides.med2_period_us; // Sensibilidad T2
            if (!value || i + 1 >= argc || read_us(argv[++i], value)) { // Opción desconocida o valor malo
                usage(argv[0]); // Muestra ayuda
                return 2; // Código 2 = error de uso
            } // Fin error de opción
        } // Fin if cadena de opciones
    } // Fin for argumentos

    if (!scenario) { // Sin --scenario no hay qué correr
        usage(argv[0]); // Ayuda
        return 2; // Error de uso
    } // Fin guarda escenario

    scenario_id_t id; // Id interno S0..S3
    if (strcmp(scenario, "s0") == 0) { // Texto "s0"
        id = SCENARIO_S0; // → S0 base
    } else if (strcmp(scenario, "s1") == 0) { // Texto "s1"
        id = SCENARIO_S1; // → S1 fallo
    } else if (strcmp(scenario, "s2") == 0) { // Texto "s2"
        id = SCENARIO_S2; // → S2 parche
    } else if (strcmp(scenario, "s3") == 0) { // Texto "s3"
        id = SCENARIO_S3; // → S3 control
    } else { // Texto desconocido
        usage(argv[0]); // Ayuda
        return 2; // Error de uso
    } // Fin mapeo texto→id

    scenario_config_t cfg = *scenario_get(id); // Copia la fila base S0..S3
    if (overrides.med3_wcet_us) cfg.med3_wcet_us = overrides.med3_wcet_us; // Aplica barrido med_3 si se dio
    if (overrides.asi_phase_us) cfg.asi_phase_us = overrides.asi_phase_us; // Aplica fase si se dio
    if (overrides.select_us) cfg.select_us = overrides.select_us; // Aplica crítica si se dio
    if (overrides.med1_period_us) cfg.med1_period_us = overrides.med1_period_us; // Aplica T1 si se dio
    if (overrides.med2_period_us) cfg.med2_period_us = overrides.med2_period_us; // Aplica T2 si se dio

    FILE *out = NULL; // Manejador de traza
    if (out_path) { // Si pidió --out
        out = fopen(out_path, "w"); // Abre .txt para escritura
        if (!out) { // Si falló abrir
            perror(out_path); // Mensaje sistema
            return 1; // Error IO
        } // Fin error apertura
    } // Fin si hay out_path

    scenario_result_t r = scenario_run(&cfg, out); // EJECUTA el escenario elegido
    if (out) { // Si se abrió archivo
        fclose(out); // Ciérralo (trace_close ya escribió el JS)
    } // Fin cierre

    printf("scenario=%s pip=%d shared=%d\n", // Eco de config efectiva
           cfg.name, cfg.pip, cfg.shared_mutex); // Nombre, herencia, compartido
    printf("resets=%d deadline_misses=%d max_block_ms=%.3f\n", // Firma numérica
           r.resets, r.deadline_misses, (double)r.max_block_us / 1000.0); // Resets, MISS, espera ms
    if (r.resets > 0) { // Si hubo watchdog
        printf("WATCHDOG: RESET\n"); // Mensaje visible de fallo (S1)
    } else { // Sin resets
        printf("OK\n"); // Éxito (S0/S2/S3)
    } // Fin mensaje final
    return 0; // Éxito del proceso (aunque S1 falle lógicamente, el run OK)
} // Fin main
