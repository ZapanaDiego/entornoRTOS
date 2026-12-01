#include "scenario.h"
#include "trace.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(const char *prog) {
    fprintf(stderr, "usage: %s --scenario s0|s1|s2|s3 [--out file] [--no-viewer] [--duration-us n] [--step-us n] [--med3-us n] [--phase-us n] [--select-us n] [--med1-period-us n] [--med2-period-us n]\n", prog);
}

static int read_us(const char *arg, uint64_t *value) {
    char *end;
    if (*arg < '0' || *arg > '9') return -1;
    errno = 0;
    unsigned long long n = strtoull(arg, &end, 10);
    if (errno || *end || n == 0 || n > 60000000ULL) return -1;
    *value = (uint64_t)n;
    return 0;
}

int main(int argc, char **argv) {
    const char *scenario = NULL;
    const char *out_path = NULL;

    scenario_config_t overrides = {0};

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) {
            scenario = argv[++i];
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "--no-viewer") == 0) {
            trace_disable_viewer();
        } else {
            uint64_t *value = NULL;
            if (strcmp(argv[i], "--duration-us") == 0) value = &experiment_duration_us;
            else if (strcmp(argv[i], "--step-us") == 0) value = &experiment_step_us;
            else if (strcmp(argv[i], "--med3-us") == 0) value = &overrides.med3_wcet_us;
            else if (strcmp(argv[i], "--phase-us") == 0) value = &overrides.asi_phase_us;
            else if (strcmp(argv[i], "--select-us") == 0) value = &overrides.select_us;
            else if (strcmp(argv[i], "--med1-period-us") == 0) value = &overrides.med1_period_us;
            else if (strcmp(argv[i], "--med2-period-us") == 0) value = &overrides.med2_period_us;
            if (!value || i + 1 >= argc || read_us(argv[++i], value)) {
                usage(argv[0]);
                return 2;
            }
        }
    }

    if (!scenario) {
        usage(argv[0]);
        return 2;
    }

    scenario_id_t id;
    if (strcmp(scenario, "s0") == 0) {
        id = SCENARIO_S0;
    } else if (strcmp(scenario, "s1") == 0) {
        id = SCENARIO_S1;
    } else if (strcmp(scenario, "s2") == 0) {
        id = SCENARIO_S2;
    } else if (strcmp(scenario, "s3") == 0) {
        id = SCENARIO_S3;
    } else {
        usage(argv[0]);
        return 2;
    }

    scenario_config_t cfg = *scenario_get(id);
    if (overrides.med3_wcet_us) cfg.med3_wcet_us = overrides.med3_wcet_us;
    if (overrides.asi_phase_us) cfg.asi_phase_us = overrides.asi_phase_us;
    if (overrides.select_us) cfg.select_us = overrides.select_us;
    if (overrides.med1_period_us) cfg.med1_period_us = overrides.med1_period_us;
    if (overrides.med2_period_us) cfg.med2_period_us = overrides.med2_period_us;

    FILE *out = NULL;
    if (out_path) {
        out = fopen(out_path, "w");
        if (!out) {
            perror(out_path);
            return 1;
        }
    }

    scenario_result_t r = scenario_run(&cfg, out);
    if (out) {
        fclose(out);
    }

    printf("scenario=%s pip=%d shared=%d\n",
           cfg.name, cfg.pip, cfg.shared_mutex);
    printf("resets=%d deadline_misses=%d max_block_ms=%.3f\n",
           r.resets, r.deadline_misses, (double)r.max_block_us / 1000.0);
    if (r.resets > 0) {
        printf("WATCHDOG: RESET\n");
    } else {
        printf("OK\n");
    }
    return 0;
}
