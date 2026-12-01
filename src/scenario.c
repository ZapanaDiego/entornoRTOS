/*
 * scenario.c — AQUÍ SE DEFINEN S0/S1/S2/S3. Archivo clave del estudio.
 *
 * configs[]: S0={pip0,shared1,med3 5ms} base; S1={0,1,150ms} fallo;
 * S2={1,1,150ms} parche herencia; S3={0,0,150ms} control sin contención.
 * scenario_run() levanta todo: rtos_init, traza, pipe, 1 o 2 mutex,
 * bus, vuelo, 8 tareas (sim_stop+7 vuelo) y rtos_run hasta sim_stop.
 */
#include "scenario.h" // scenario_result_t + prototipos get/run
#include "rtos.h" // rtos_init/run/stop, task_spawn, contadores
#include "sem.h" // sem_mcreate para select_mutex / asi+dist
#include "pipe.h" // pipe_create
#include "bus1553.h" // bus1553_init
#include "flight_sw.h" // flight_sw_init + tareas bc_*/med_*/asi/t_exec
#include "trace.h" // trace_init/event/summary/close

uint64_t experiment_duration_us = SIM_DURATION_US; // Horizonte real: 2 s (CLI lo cambia a 4/8 s)
uint64_t experiment_step_us = 50; // Paso máx. cpu_work: 50 µs (CLI prueba 10/1 µs)

static void sim_stop(void) { // Tarea prio 0 que termina la simulación
    task_delay(experiment_duration_us); // Duerme todo el horizonte (2/4/8 s)
    rtos_stop(); // Al despertar pide fin del scheduler
} // Fin sim_stop

static const scenario_config_t configs[] = { // Tabla de los 4 escenarios
    { SCENARIO_S0, "S0", 0, 1, MED3_WCET_LOW_US, ASI_PHASE_US, SELECT_WCET_US, MED1_PERIOD_US, MED2_PERIOD_US }, // S0: baja, sin PIP, compartido
    { SCENARIO_S1, "S1", 0, 1, MED3_WCET_HIGH_US, ASI_PHASE_US, SELECT_WCET_US, MED1_PERIOD_US, MED2_PERIOD_US }, // S1: alta, sin PIP, compartido → FALLA 3
    { SCENARIO_S2, "S2", 1, 1, MED3_WCET_HIGH_US, ASI_PHASE_US, SELECT_WCET_US, MED1_PERIOD_US, MED2_PERIOD_US }, // S2: alta, CON PIP, compartido → SE SALVA
    { SCENARIO_S3, "S3", 0, 0, MED3_WCET_HIGH_US, ASI_PHASE_US, SELECT_WCET_US, MED1_PERIOD_US, MED2_PERIOD_US }, // S3: alta, sin PIP, SEPARADOS → control 0
}; // Fin tabla configs

const scenario_config_t *scenario_get(scenario_id_t id) { // Busca fila por id
    size_t n = sizeof(configs) / sizeof(configs[0]); // Nº filas = 4
    for (size_t i = 0; i < n; i++) { // Recorre S0..S3
        if (configs[i].id == id) { // Si coincide el id pedido
            return &configs[i]; // Devuelve puntero a la fila (estática)
        } // Fin si coincide
    } // Fin for
    return NULL; // Id desconocido → NULL (main valida antes)
} // Fin scenario_get

scenario_result_t scenario_run(const scenario_config_t *cfg, FILE *out) { // Ejecuta un escenario completo
    scenario_result_t result = { 0, 0, 0 }; // Firma a cero: resets, max_block, misses
    if (!cfg) { // Defensa contra config nula
        return result; // Devuelve ceros
    } // Fin guarda nula

    rtos_init(); // Limpia tareas, tiempo, semáforos y pipes
    trace_init(out, cfg->name, cfg->pip, cfg->shared_mutex); // Cabecera "# scenario S1 pip=.."

    pipe_t *pipe = pipe_create(); // Crea el tubo de datos (1 solo)
    sem_t *asi_mutex; // Mutex que usará asi_met en select()
    sem_t *dist_mutex; // Mutex que usará bc_dist al escribir

    if (cfg->shared_mutex) { // S0/S1/S2: recurso compartido (causa de inversión)
        sem_t *shared = sem_mcreate("select_mutex", cfg->pip); // Un mutex; pip=1 solo en S2
        asi_mutex = shared; // Ambas puntas apuntan al mismo
        dist_mutex = shared; // Contención real → posible WAIT largo
    } else { // S3: control sin contención
        asi_mutex = sem_mcreate("asi_select_mutex", 0); // Mutex privado ASI/MET
        dist_mutex = sem_mcreate("dist_select_mutex", 0); // Mutex privado bc_dist
    } // Fin elección mutex

    bus1553_init(); // Prepara bus_sem y ciclo=0
    flight_sw_init(asi_mutex, dist_mutex, pipe, cfg); // Guarda globales de vuelo + métricas a 0

    trace_event("START", NULL, "scenario=%s pip=%d shared=%d", // Marca inicio en traza/visor
                cfg->name, cfg->pip, cfg->shared_mutex); // Detalle: qué escenario corre

    task_spawn("sim_stop", 0, sim_stop); // Tarea fin: prio 0 (máxima), duerme horizonte
    task_spawn("bc_sched", 1, bc_sched); // Watchdog 125 ms, prio 1
    task_spawn("bc_dist", 3, bc_dist); // Distribuidor medido, prio 3
    task_spawn("med_1", 4, med_1); // Interferencia 3 ms/20 ms, prio 4
    task_spawn("med_2", 5, med_2); // Interferencia 4 ms/25 ms, prio 5
    task_spawn("med_3", 6, med_3); // Ráfaga 5 o 150 ms/500 ms, prio 6
    task_spawn("asi_met", 7, asi_met); // Científica que retiene mutex, prio 7 (baja)
    task_spawn("t_exec", 99, t_exec); // Ociosa prio 99, nunca molesta

    rtos_run(); // Corre el scheduler hasta que sim_stop pide stop

    result.resets = rtos_reset_count(); // Lee RESETs: 0 (S0/S2/S3) o 3 (S1 en 2 s)
    result.max_block_us = flight_max_block_us(); // Peor W: 14/124900cens/2/0 ms
    result.deadline_misses = flight_deadline_misses; // MISS: igual a resets aquí

    trace_event("END", NULL, "resets=%d", result.resets); // Marca fin en visor
    trace_summary(result.resets, result.max_block_us, result.deadline_misses); // Línea "# SUMMARY..." al .txt
    trace_close(); // Genera out/sX_data.js y cierra archivo
    return result; // Devuelve firma para test y main
} // Fin scenario_run
