/*
 * trace.c — Trazas legibles + datos del visor (común S0–S3, firma distinta).
 *
 * S0: 470 eventos aprox, sin INHERIT/MISS/RESET. S1: ~562 con WAIT/MISS/
 * RESET/UNWIND en 625/1125/1625. S2: ~577 con 3 INHERIT en 500/1000/1500.
 * S3: ~565 con dos mutex y sin WAIT. Genera .txt y out/sX_data.js con
 * fuentes, asm y disasm para viewer.html.
 */
#include "trace.h" // API trace_* y macro trace_event
#include "config.h" // experiment_duration_us/step para cabecera
#include "rtos.h" // rtos_current/task_at/count, reset_count, estados
#include "sem.h" // sem_total/at para snapshot de mutex
#include "bus1553.h" // bus1553_cycle_count para snapshot
#include "flight_sw.h" // flight_deadline_misses para snapshot/resumen

#include <ctype.h> // tolower para "S1"→"s1" en nombre JS
#include <stdarg.h> // va_list para detalle printf
#include <stdio.h> // FILE, fprintf, fopen, fread...
#include <stdlib.h> // malloc, free, exit, realloc
#include <string.h> // memset, strcmp, snprintf...
#include <sys/stat.h> // mkdir("out") multiplataforma (aquí Linux)

#define INITIAL_TRACE_EVENTS 2048 // Capacidad inicial (crece ×2 hasta 2509+ en 8 s)
#define MAX_DETAIL 256 // Máx. caracteres del detalle printf
#define MAX_NAME 32 // Máx. nombre tarea/mutex en snapshot

typedef struct { // Foto de una tarea en un instante
    char name[MAX_NAME]; // Nombre ("bc_dist")
    char state[16]; // "READY"/"RUNNING"/"BLOCKED"...
    int base_priority; // Base (7 para asi_met)
    int effective_priority; // Efectiva (3 si heredada en S2)
    char waiting[MAX_NAME]; // En qué mutex espera ("" si ninguno)
} task_snap_t; // Tipo foto tarea

typedef struct { // Foto de un semáforo
    char name[MAX_NAME]; // Nombre ("select_mutex")
    char owner[MAX_NAME]; // Dueño actual ("" si libre)
    int pip; // Herencia on/off
    int nwaiters; // Cuántos esperan
    char waiters[MAX_TASKS][MAX_NAME]; // Nombres de los que esperan
} sem_snap_t; // Tipo foto sem

typedef struct { // Un evento completo con snapshot incluido
    uint64_t t; // Tiempo virtual µs cuando ocurrió
    char type[16]; // "WAIT","INHERIT","MISS","RESET","SWITCH","SNAP"...
    char task[MAX_NAME]; // Tarea protagonista ("" si sistema)
    int prio; // Su prioridad efectiva en ese instante
    char file[64]; // Archivo C origen (__FILE__)
    int line; // Línea origen (__LINE__) → el visor la resalta
    char func[64]; // Función origen (__func__)
    char detail[MAX_DETAIL]; // Detalle printf ("select_mutex", "cycle=4"...)
    char current[MAX_NAME]; // Quién estaba RUNNING
    int bus_cycle; // Ciclos bus hasta ahora
    int resets; // RESETs hasta ahora
    int misses; // MISS hasta ahora
    int n_tasks; // Nº tareas en la foto
    task_snap_t tasks[MAX_TASKS]; // Fotos de tareas
    int n_sems; // Nº semáforos en la foto
    sem_snap_t sems[MAX_SEMS]; // Fotos de semáforos
} trace_record_t; // Tipo registro (base del visor)

static FILE *trace_out; // Archivo .txt de traza (o /dev/null si out NULL)
static int trace_owned; // 1 si abrimos /dev/null y debemos cerrarlo
static int data_active; // 1 si hay que generar JS del visor (--no-viewer lo apaga)
static int viewer_enabled = 1; // Flag global: 1 genera JS, 0 solo texto

void trace_disable_viewer(void) { // La llama main con --no-viewer
    viewer_enabled = 0; // Apaga generación JS (barridos rápidos)
} // Fin trace_disable_viewer
static char scenario_name[16]; // "S0".."S3" para cabecera y JS
static int scenario_pip; // pip de esta corrida (para cabecera/JS)
static int scenario_shared; // shared de esta corrida
static int record_count; // Nº registros guardados
static trace_record_t *records; // Vector dinámico de registros (crece con realloc)
static size_t record_capacity; // Capacidad actual del vector
static uint64_t last_snapshot_us; // Último SNAP periódico (cada 10 ms)

static int summary_resets; // Resumen: resets (para JS)
static int summary_misses; // Resumen: misses
static uint64_t summary_max_block_us; // Resumen: peor espera

static const char *state_name(task_state_t state) { // Enum → texto legible
    switch (state) { // Según estado
        case TASK_READY:   return "READY"; // Lista
        case TASK_RUNNING: return "RUNNING"; // En CPU
        case TASK_BLOCKED: return "BLOCKED"; // Espera mutex (bc_dist en S1)
        case TASK_SLEEPING:return "SLEEPING"; // Espera plazo
        case TASK_DEAD:    return "DEAD"; // Terminada
        default:           return "?"; // Desconocido (nunca)
    } // Fin switch
} // Fin state_name

static void capture_snapshot(trace_record_t *r) { // Rellena fotos de tareas+sem en r
    task_t *cur = rtos_current(); // Quién corre ahora
    snprintf(r->current, sizeof(r->current), "%s", cur ? cur->name : ""); // Guarda su nombre
    r->bus_cycle = bus1553_cycle_count(); // Copia ciclos bus
    r->resets = rtos_reset_count(); // Copia RESETs
    r->misses = flight_deadline_misses; // Copia MISS
    r->n_tasks = rtos_task_count(); // Nº tareas
    if (r->n_tasks > MAX_TASKS) { // Si excede (nunca)
        r->n_tasks = MAX_TASKS; // Recorta por seguridad
    } // Fin recorte tareas
    for (int i = 0; i < r->n_tasks; i++) { // Para cada tarea
        task_t *t = rtos_task_at(i); // TCB i
        task_snap_t *dst = &r->tasks[i]; // Destino en el registro
        if (!t) { // Si nula (nunca)
            memset(dst, 0, sizeof(*dst)); // Limpia
            continue; // Siguiente
        } // Fin nula
        snprintf(dst->name, sizeof(dst->name), "%s", t->name ? t->name : ""); // Nombre
        snprintf(dst->state, sizeof(dst->state), "%s", state_name(t->state)); // Estado texto
        dst->base_priority = t->base_priority; // Base
        dst->effective_priority = t->effective_priority; // Efectiva (S2 muestra 3 en asi_met)
        snprintf(dst->waiting, sizeof(dst->waiting), "%s", // En qué espera
                 t->waiting_on ? t->waiting_on->name : ""); // "" si corre/libre
    } // Fin for tareas

    r->n_sems = sem_total(); // Nº semáforos
    if (r->n_sems > MAX_SEMS) { // Si excede
        r->n_sems = MAX_SEMS; // Recorta
    } // Fin recorte sems
    for (int i = 0; i < r->n_sems; i++) { // Para cada semáforo
        sem_t *s = sem_at(i); // Sem i
        sem_snap_t *dst = &r->sems[i]; // Destino
        if (!s) { // Si nulo
            memset(dst, 0, sizeof(*dst)); // Limpia
            continue; // Siguiente
        } // Fin nulo
        snprintf(dst->name, sizeof(dst->name), "%s", s->name ? s->name : ""); // Nombre mutex
        snprintf(dst->owner, sizeof(dst->owner), "%s", // Dueño
                 s->owner ? s->owner->name : ""); // "" si libre (tras RESET)
        dst->pip = s->pip; // Herencia on/off
        dst->nwaiters = s->nwaiters; // Nº en cola
        if (dst->nwaiters > MAX_TASKS) { // Si excede
            dst->nwaiters = MAX_TASKS; // Recorta
        } // Fin recorte waiters
        for (int j = 0; j < dst->nwaiters; j++) { // Copia nombres de espera
            snprintf(dst->waiters[j], sizeof(dst->waiters[j]), "%s", // Waiter j
                     s->waiters[j]->name ? s->waiters[j]->name : ""); // Nombre o ""
        } // Fin for waiters
    } // Fin for sems
} // Fin capture_snapshot

static trace_record_t *next_record(void) { // Reserva un registro (crece si hace falta)
    if ((size_t)record_count >= record_capacity) { // Si lleno
        size_t capacity = record_capacity ? record_capacity * 2 : INITIAL_TRACE_EVENTS; // Dobla o 2048 inicial
        trace_record_t *grown = realloc(records, capacity * sizeof(*records)); // Realloc
        if (!grown) { fputs("trace allocation failed\n", stderr); exit(3); } // Si sin memoria: aborta con código 3
        records = grown; // Actualiza puntero (puede moverse)
        record_capacity = capacity; // Actualiza capacidad (verificado 2509 en 8 s)
    } // Fin si lleno
    trace_record_t *r = &records[record_count++]; // Toma siguiente y cuenta
    memset(r, 0, sizeof(*r)); // Limpia
    return r; // Devuelve para rellenar
} // Fin next_record

void trace_init(FILE *out, const char *scenario, int pip, int shared) { // Inicia traza de un escenario
    if (out) { // Si main dio --out archivo
        trace_out = out; // Usa ese FILE (no lo cerramos aquí)
        trace_owned = 0; // No es nuestro → no cerrar
    } else { // Si out NULL (tests o sin archivo)
        trace_out = fopen("/dev/null", "w"); // Descarta texto pero sigue guardando JS
        trace_owned = 1; // Sí debemos cerrarlo
    } // Fin elección salida
    snprintf(scenario_name, sizeof(scenario_name), "%s", scenario ? scenario : "?"); // Guarda "S1"
    scenario_pip = pip; // Guarda pip para cabecera/JS
    scenario_shared = shared; // Guarda shared
    data_active = viewer_enabled; // JS activo salvo --no-viewer
    record_count = 0; // Cero registros (records se reutiliza, capacity se conserva)
    last_snapshot_us = 0; // Reinicia reloj de SNAP
    summary_resets = 0; // Limpia resumen
    summary_misses = 0; // Limpia
    summary_max_block_us = 0; // Limpia
    if (!trace_out) { // Si ni /dev/null se pudo abrir (raro)
        return; // Sale sin cabecera
    } // Fin guarda
    fprintf(trace_out, "# Pathfinder RTOS model - scenario %s\n", scenario_name); // Cabecera legible
    fprintf(trace_out, "# pip=%d shared=%d duration=%.6fs step_us=%llu\n", // Parámetros de la corrida
            pip, shared, (double)experiment_duration_us / 1000000.0, // Duración en s
            (unsigned long long)experiment_step_us); // Paso en µs
} // Fin trace_init

void trace_event_at(const char *file, int line, const char *func, // Punto origen + datos
                    const char *event, const task_t *t, const char *fmt, ...) { // Evento, tarea, formato
    if (!trace_out && !data_active) { // Si no hay salida ni JS
        return; // Nada que hacer
    } // Fin guarda

    char detail[MAX_DETAIL]; // Buffer del detalle
    detail[0] = '\0'; // Vacío por defecto
    if (fmt && *fmt) { // Si hay formato no vacío
        va_list ap; // Lista de args variables
        va_start(ap, fmt); // Inicia
        vsnprintf(detail, sizeof(detail), fmt, ap); // Formatea ("select_mutex", job...)
        va_end(ap); // Termina
    } // Fin formato

    const char *ev = event ? event : ""; // Normaliza evento nulo a ""
    int text_visible = strcmp(ev, "SWITCH") != 0 && strcmp(ev, "BUS") != 0; // SWITCH/BUS solo al JS (evitan ruido .txt)
    if (trace_out && text_visible) { // Si hay archivo y el evento es visible en texto
        double sec = (double)rtos_now_us() / 1000000.0; // Tiempo en s con 6 decimales
        fprintf(trace_out, "[%9.6f] %-7s", sec, ev); // "[  0.500100] WAIT   "
        if (t) { // Si hay tarea protagonista
            fprintf(trace_out, " %-8s prio=%d", t->name, t->effective_priority); // " bc_dist  prio=3"
        } else { // Si es sistema (START/END)
            fprintf(trace_out, " %-8s        ", "-"); // Rellena
        } // Fin con/sin tarea
        if (detail[0]) { // Si hay detalle
            fprintf(trace_out, " %s", detail); // Añade " select_mutex" o " 4"
        } // Fin detalle
        fputc('\n', trace_out); // Fin de línea
    } // Fin texto

    if (!data_active) { // Si --no-viewer
        return; // No guarda en JS
    } // Fin guarda JS
    trace_record_t *r = next_record(); // Reserva registro
    if (!r) { // Si falló (nunca: next_record aborta antes)
        return; // Sale
    } // Fin guarda
    r->t = rtos_now_us(); // Tiempo µs
    snprintf(r->type, sizeof(r->type), "%s", event ? event : ""); // Tipo
    snprintf(r->task, sizeof(r->task), "%s", t ? t->name : ""); // Tarea
    r->prio = t ? t->effective_priority : 0; // Prio (0 si sistema)
    snprintf(r->file, sizeof(r->file), "%s", file ? file : ""); // Archivo origen
    r->line = line; // Línea origen (el visor la ilumina)
    snprintf(r->func, sizeof(r->func), "%s", func ? func : ""); // Función origen
    snprintf(r->detail, sizeof(r->detail), "%s", detail); // Detalle
    capture_snapshot(r); // Añade foto completa de tareas+sem en este instante
} // Fin trace_event_at (la macro trace_event le pasa file/line/func sola)

void trace_snapshot(void) { // Foto periódica sin evento (fondo del visor)
    if (!data_active) { // Si sin JS
        return; // Nada
    } // Fin guarda
    uint64_t now = rtos_now_us(); // Ahora
    if (now - last_snapshot_us < 10000) { // Si pasaron <10 ms desde el último
        return; // Aún no toca (evita millones de SNAP)
    } // Fin filtro 10 ms
    last_snapshot_us = now; // Actualiza marca
    trace_record_t *r = next_record(); // Reserva
    if (!r) { // Si nulo
        return; // Sale
    } // Fin guarda
    r->t = now; // Tiempo
    snprintf(r->type, sizeof(r->type), "SNAP"); // Tipo SNAP
    capture_snapshot(r); // Foto
} // Fin trace_snapshot

void trace_summary(int resets, uint64_t max_block_us, int deadline_misses) { // Guarda resumen final
    summary_resets = resets; // Copia para el JS
    summary_max_block_us = max_block_us; // Copia
    summary_misses = deadline_misses; // Copia
    if (!trace_out) { // Si no hay archivo
        return; // Solo queda en memoria para JS
    } // Fin guarda
    fprintf(trace_out, // Línea legible "# SUMMARY resets=3 max_block_ms=125.000..."
            "# SUMMARY resets=%d max_block_ms=%.3f deadline_misses=%d\n",
            resets, (double)max_block_us / 1000.0, deadline_misses); // Convierte µs→ms
    fflush(trace_out); // Vacía buffer al disco
} // Fin trace_summary

static void json_string(FILE *f, const char *s) { // Escribe cadena escapada JSON "..."
    fputc('"', f); // Abre comillas
    if (!s) { // Si nula
        s = ""; // Usa vacía
    } // Fin normaliza
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) { // Recorre bytes
        switch (*p) { // Según byte
            case '"':  fputs("\\\"", f); break; // Comilla → \"
            case '\\': fputs("\\\\", f); break; // Barra invertida escapada
            case '\n': fputs("\\n", f); break; // Salto → \n
            case '\r': fputs("\\r", f); break; // Retorno → \r
            case '\t': fputs("\\t", f); break; // Tab → \t
            default: // Otro byte
                if (*p < 0x20) { // Si control no imprimible
                    fprintf(f, "\\u%04x", *p); // Escapa \u00xx
                } else { // Si imprimible/UTF-8
                    fputc(*p, f); // Copia tal cual
                } // Fin control o no
                break; // Fin default
        } // Fin switch
    } // Fin for
    fputc('"', f); // Cierra comillas
} // Fin json_string

static char *read_file(const char *path) { // Lee archivo completo a memoria (para JS)
    FILE *f = fopen(path, "rb"); // Abre binario lectura
    if (!f) { // Si no existe (p.ej. disasm antes de make)
        char *empty = malloc(1); // Reserva 1 byte
        if (empty) { // Si pudo
            empty[0] = '\0'; // Vacío
        } // Fin si malloc ok
        return empty; // Devuelve "" (el JS sigue válido)
    } // Fin si no abre
    if (fseek(f, 0, SEEK_END) != 0) { // Salta al final para medir
        fclose(f); // Cierra
        return NULL; // Falla
    } // Fin seek end
    long n = ftell(f); // Tamaño en bytes
    if (n < 0) { // Si error
        n = 0; // A 0
    } // Fin guarda
    if (fseek(f, 0, SEEK_SET) != 0) { // Vuelve al inicio
        fclose(f); // Cierra
        return NULL; // Falla
    } // Fin seek set
    char *buf = malloc((size_t)n + 1); // Reserva tamaño+1
    if (!buf) { // Si sin memoria
        fclose(f); // Cierra
        return NULL; // Falla
    } // Fin guarda malloc
    size_t got = fread(buf, 1, (size_t)n, f); // Lee todo
    buf[got] = '\0'; // Termina en C (por si n cambió)
    fclose(f); // Cierra archivo
    return buf; // Devuelve texto (el llamador lo libera)
} // Fin read_file

static void write_sources(FILE *f) { // Incusta los 18 fuentes C/ASM/H en el JS
    static const char *files[] = { // Lista fija de fuentes del visor
        "src/rtos.c", // Núcleo
        "src/sem.c", // Mutex/PIP
        "src/pipe.c", // Tubo/select
        "src/bus1553.c", // Bus
        "src/flight_sw.c", // Vuelo
        "src/scenario.c", // S0–S3
        "src/trace.c", // Este archivo
        "src/main.c", // CLI
        "src/switch.S", // ASM
        "include/config.h", // Parámetros
        "include/rtos.h", // TCB
        "include/sem.h", // Sem
        "include/pipe.h", // Pipe
        "include/bus1553.h", // Bus
        "include/flight_sw.h", // Vuelo
        "include/scenario.h", // Escenarios
        "include/trace.h", // Traza
        "include/vxworks_like.h" // Alias VxWorks
    }; // Fin lista
    fputs("\"sources\":{", f); // Abre objeto sources
    size_t n = sizeof(files) / sizeof(files[0]); // 18
    for (size_t i = 0; i < n; i++) { // Para cada fuente
        if (i > 0) { // Desde la segunda
            fputc(',', f); // Coma separadora JSON
        } // Fin coma
        json_string(f, files[i]); // Clave: "src/rtos.c"
        fputc(':', f); // Dos puntos
        char *text = read_file(files[i]); // Lee el archivo (ya comentado)
        if (!text) { // Si falló
            json_string(f, ""); // Vacío
        } else { // Si leyó
            json_string(f, text); // Valor escapado
            free(text); // Libera
        } // Fin si texto
    } // Fin for
    fputc('}', f); // Cierra sources
} // Fin write_sources

static void write_text_file_field(FILE *f, const char *key, const char *path) { // Campo archivo único (asm/disasm)
    json_string(f, key); // Clave ("asm"/"disasm")
    fputc(':', f); // Dos puntos
    char *text = read_file(path); // Lee src/switch.S u out/disasm.txt
    if (!text) { // Si falló
        json_string(f, ""); // Vacío
    } else { // Si ok
        json_string(f, text); // Escapado
        free(text); // Libera
    } // Fin
} // Fin write_text_file_field

static void write_data_file(void) { // Genera out/sX_data.js para viewer.html
    if (!data_active) { // Si --no-viewer
        return; // No genera (ahorra tiempo en barridos)
    } // Fin guarda
    mkdir("out", 0755); // Crea out/ si no existe (permiso rwxr-xr-x)

    char lower[16]; // Nombre escenario en minúsculas ("S1"→"s1")
    size_t i = 0; // Índice
    for (; scenario_name[i] && i < sizeof(lower) - 1; i++) { // Convierte
        lower[i] = (char)tolower((unsigned char)scenario_name[i]); // A minúscula
    } // Fin for
    lower[i] = '\0'; // Termina cadena

    char path[128]; // Ruta destino
    snprintf(path, sizeof(path), "out/%s_data.js", lower); // "out/s1_data.js"
    FILE *f = fopen(path, "w"); // Abre escritura
    if (!f) { // Si falla (sin permiso)
        return; // Sale silencioso
    } // Fin guarda

    fputs("window.SCENARIOS = window.SCENARIOS || {};\n", f); // Inicializa global JS
    fprintf(f, "window.SCENARIOS[\"%s\"] = {\n", scenario_name); // Abre objeto "S1"
    fputs("\"scenario\":", f); // Clave scenario
    json_string(f, scenario_name); // Valor "S1"
    fprintf(f, ",\n\"pip\":%d,\n\"shared\":%d,\n\"duration_us\":%llu,\n", // Flags y horizonte
            scenario_pip, scenario_shared, (unsigned long long)experiment_duration_us); // Valores
    fprintf(f, // Resumen numérico
            "\"summary\":{\"resets\":%d,\"max_block_ms\":%.3f,"
            "\"deadline_misses\":%d},\n",
            summary_resets, (double)summary_max_block_us / 1000.0, // Resets y espera ms
            summary_misses); // MISS

    fputs("\"events\":[\n", f); // Abre array de eventos
    for (int e = 0; e < record_count; e++) { // Para cada registro guardado
        trace_record_t *r = &records[e]; // Registro e
        if (e > 0) { // Desde el segundo
            fputc(',', f); // Coma
        } // Fin coma
        fprintf(f, "{\"t\":%llu,\"type\":", (unsigned long long)r->t); // Tiempo µs y tipo
        json_string(f, r->type); // "WAIT"/"INHERIT"...
        fputs(",\"task\":", f); // Clave task
        json_string(f, r->task); // Tarea
        fprintf(f, ",\"prio\":%d,\"file\":", r->prio); // Prio y archivo
        json_string(f, r->file); // Archivo origen
        fprintf(f, ",\"line\":%d,\"func\":", r->line); // Línea y función
        json_string(f, r->func); // Función
        fputs(",\"detail\":", f); // Clave detail
        json_string(f, r->detail); // Detalle
        fputs(",\"snap\":{\"current\":", f); // Abre snapshot
        json_string(f, r->current); // Quién corría
        fprintf(f, ",\"bus_cycle\":%d,\"resets\":%d,\"misses\":%d,\"tasks\":[", // Contadores y tareas
                r->bus_cycle, r->resets, r->misses); // Valores
        for (int t = 0; t < r->n_tasks; t++) { // Tareas de la foto
            task_snap_t *ts = &r->tasks[t]; // Foto t
            if (t > 0) { // Desde la segunda
                fputc(',', f); // Coma
            } // Fin coma
            fputs("{\"name\":", f); // Clave name
            json_string(f, ts->name); // Nombre
            fputs(",\"state\":", f); // Clave state
            json_string(f, ts->state); // Estado
            fprintf(f, ",\"base\":%d,\"eff\":%d,\"waiting\":", // Prioridades y espera
                    ts->base_priority, ts->effective_priority); // Valores
            json_string(f, ts->waiting); // Mutex esperado
            fputc('}', f); // Cierra tarea
        } // Fin for tareas
        fputs("],\"sems\":[", f); // Abre semáforos
        for (int s = 0; s < r->n_sems; s++) { // Para cada sem
            sem_snap_t *ss = &r->sems[s]; // Foto s
            if (s > 0) { // Desde el segundo
                fputc(',', f); // Coma
            } // Fin coma
            fputs("{\"name\":", f); // Clave name
            json_string(f, ss->name); // Nombre mutex
            fputs(",\"owner\":", f); // Clave owner
            json_string(f, ss->owner); // Dueño
            fprintf(f, ",\"pip\":%d,\"waiters\":[", ss->pip); // PIP y waiters
            for (int w = 0; w < ss->nwaiters; w++) { // Cola
                if (w > 0) { // Desde el segundo
                    fputc(',', f); // Coma
                } // Fin coma
                json_string(f, ss->waiters[w]); // Nombre waiter
            } // Fin for waiters
            fputs("]}", f); // Cierra sem
        } // Fin for sems
        fputs("]}}", f); // Cierra snap y evento
    } // Fin for eventos
    fputs("\n],\n", f); // Cierra array events

    write_sources(f); // Incrusta los 18 fuentes (ya comentados)
    fputs(",\n", f); // Coma entre secciones
    write_text_file_field(f, "asm", "src/switch.S"); // Campo asm con el ASM comentado
    fputs(",\n", f); // Coma
    write_text_file_field(f, "disasm", "out/disasm.txt"); // Campo disasm de objdump
    fputs("\n};\n", f); // Cierra objeto SCENARIOS["S1"]
    fclose(f); // Cierra JS
} // Fin write_data_file

void trace_close(void) { // Cierre de la traza al fin del escenario
    write_data_file(); // Genera el JS (si activo)
    if (trace_out && trace_owned) { // Si abrimos /dev/null nosotros
        fclose(trace_out); // Ciérralo
    } // Fin si propio
    trace_out = NULL; // Limpia puntero
    trace_owned = 0; // Limpia flag
    data_active = 0; // Apaga hasta el próximo scenario_run
} // Fin trace_close
