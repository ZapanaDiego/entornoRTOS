/*
 * trace.h — Registro de eventos y snapshots para traza y visor (S0–S3).
 *
 * Qué hace: declara trace_init/event/snapshot/summary/close y la macro
 * trace_event que captura __FILE__/__LINE__/__func__. Guarda texto
 * legible ([t] EVENTO tarea) y JS estructurado out/sX_data.js con
 * fuentes, asm y disasm para viewer.html.
 *
 * Cobertura S0–S3: común. En S1 verás WAIT/MISS/RESET/UNWIND; en S2
 * verás INHERIT; en S3 no verás WAIT sobre el mismo mutex.
 */
#ifndef TRACE_H // Guarda de inclusión
#define TRACE_H // Marca TRACE_H incluido

#include <stdio.h> // FILE* para el .txt de traza
#include "rtos.h" // task_t para anotar tarea en cada evento

void trace_disable_viewer(void); // Modo --no-viewer: solo texto, sin JS
void trace_init(FILE *out, const char *scenario, int pip, int shared); // Abre cabecera "# scenario S1..."
void trace_event_at(const char *file, int line, const char *func, // Función real (la macro pone origen)
                    const char *event, const task_t *t, const char *fmt, ...); // Evento + tarea + detalle printf
void trace_snapshot(void); // Foto periódica de tareas/semáforos (cada 10 ms)
void trace_summary(int resets, uint64_t max_block_us, int deadline_misses); // Línea "# SUMMARY..." final
void trace_close(void); // Escribe out/sX_data.js y cierra archivo

/*
 * La macro captura el punto de origen para que el visualizador pueda // Propósito de la macro
 * resaltar la línea C que produjo cada evento. // Cómo ayuda al viewer.html
 */
/* Atajo trace_event: la macro pone file/line/func sola para el visor. */
#define trace_event(event, t, ...) \
    trace_event_at(__FILE__, __LINE__, __func__, (event), (t), __VA_ARGS__) // Expande con origen automático

#endif // Fin guarda TRACE_H
