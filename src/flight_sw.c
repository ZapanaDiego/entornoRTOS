#include "flight_sw.h"
#include "bus1553.h"
#include "vxworks_like.h"
#include "trace.h"

volatile int bc_dist_done = 1;
int flight_deadline_misses = 0;

static sem_t *g_asi_mutex;
static sem_t *g_dist_mutex;
static pipe_t *g_pipe;
static scenario_config_t g_config;
static uint64_t g_max_block_us;

static rtos_fd_set g_rfds;
static uint8_t g_packet[64];
static uint8_t g_data[64];

static void wait_until(uint64_t t) {
    uint64_t now = rtos_now_us();
    if (t > now) {
        task_delay(t - now);
    }
}

void flight_sw_init(sem_t *asi_mutex, sem_t *dist_mutex, pipe_t *pipe,
                    const scenario_config_t *cfg) {
    g_asi_mutex = asi_mutex;
    g_dist_mutex = dist_mutex;
    g_pipe = pipe;
    g_config = *cfg;
    g_max_block_us = 0;
    bc_dist_done = 1;
    flight_deadline_misses = 0;
}

uint64_t flight_max_block_us(void) {
    return g_max_block_us;
}

void bc_sched(void) {
    uint64_t next = CYCLE_US;
    for (;;) {
        wait_until(next);
        next += CYCLE_US;

        if (!bc_dist_done) {
            flight_deadline_misses++;
            trace_event("MISS", rtos_current(), "bc_dist");
            rtos_reset();
            bc_dist_done = 1;
        }

        bc_dist_done = 0;
        trace_event("DIST_REL", rtos_current(), "%d", bus1553_cycle_count() + 1);
        bus1553_cycle();
        cpu_work(BC_SCHED_WCET_US);
    }
}

void bc_dist(void) {
    for (;;) {
        if (bus1553_wait() != 0) {
            continue;
        }

        int job = bus1553_cycle_count();
        int generation = rtos_reset_count();
        uint64_t t0 = rtos_now_us();
        int rc = pipe_write_selected(g_pipe, g_dist_mutex, g_packet,
                                     (int)sizeof(g_packet), job);
        uint64_t dt = rtos_now_us() - t0;
        if (dt > g_max_block_us) {
            g_max_block_us = dt;
        }

        if (rc >= 0) {
            cpu_work(BC_DIST_WCET_US);
        }
        if (rc < 0 || generation != rtos_reset_count()) {
            trace_event("DIST_ABORT", rtos_current(), "%d", job);
            continue;
        }
        trace_event("DIST_DONE", rtos_current(), "%d", job);
        bc_dist_done = 1;
    }
}

void asi_met(void) {
    uint64_t next = g_config.asi_phase_us;
    for (;;) {
        wait_until(next);
        next += ASI_PERIOD_US;

        RTOS_FD_ZERO(&g_rfds);
        (void)rtos_select(g_asi_mutex, g_pipe, g_pipe->id + 1,
                          &g_rfds, NULL, WAIT_FOREVER, g_config.select_us);
        (void)pipe_read(g_pipe, g_data, (int)sizeof(g_data));
    }
}

static void med_task(uint64_t period_us, uint64_t wcet_us) {
    uint64_t next = 0;
    for (;;) {
        wait_until(next);
        next += period_us;
        cpu_work(wcet_us);
    }
}

void med_1(void) {
    med_task(g_config.med1_period_us, MED1_WCET_US);
}

void med_2(void) {
    med_task(g_config.med2_period_us, MED2_WCET_US);
}

void med_3(void) {
    uint64_t next = 0;
    for (;;) {
        wait_until(next);
        next += MED3_PERIOD_US;
        trace_event("BURST", rtos_current(), "compression");
        cpu_work(g_config.med3_wcet_us);
    }
}

void t_exec(void) {
    for (;;) {
        task_delay(1000000ULL);
    }
}
