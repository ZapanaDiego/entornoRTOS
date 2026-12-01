# AGENTS.md — Entorno RTOS C + ensamblador

> **Estado:** vivo. Leer al iniciar. Actualizar al cerrar cada turno.
> **Última actualización:** 2026-12-01 · Muse Spark (comentado línea por línea S0–S3)
> **Documento maestro del repositorio:** `../AGENTS.md`.
> **Este archivo es el contrato local de `entornoRTOS/`.**

## 0. Registro local

Los cambios de código, pruebas, datos y documentación se registran en §10–§12 y en el AGENTS.md de la raíz del proyecto. Las entradas anteriores describen la versión que se verificó en cada fecha.

## 1. Estado al 2026-12-01

- 2026-12-01: visualización de resultados ordenada explícitamente por `S0 -> S1 -> S2 -> S3` con etiquetas descriptivas en `src/main.c` (`--scenario all` e individuales), `tests/test_signatures.c` y `tests/experimentos.py`, conservando intactos los hashes de todos los CSV y trazas.
- 2026-12-01: comentado línea por línea todo `include/*.h`, `src/*.c`, `src/switch.S` y `tests/test_*.c` con cabecera S0–S3 + comentario por línea. Sin cambios de lógica. `make clean && make` OK sin warnings; `make test` PASS con firmas S0 0/17/0, S1 3/125/3, S2 0/5/0, S3 0/3/0, bus 15, contexto y determinismo. `validate_traces.py` PASS (4/4).

## 1. Estado al 2026-11-30

- 2026-11-30: creado `ritmi.md` (qué se hace + vínculo con `../investigacion/main.tex` RQ1–RQ3 y flujo CSV→docs/rtos). Repo inicializado y pusheado a `git@github.com:ZapanaDiego/entornoRTOS.git` rama `main` (commit 6a5450d, 294 archivos). Sin cambios de lógica del simulador. Próximo hito: revisión humana; sin pruebas locales pendientes.

## 1. Estado al 2026-11-17 (histórico)

- Revisión cerrada: horizonte y paso configurables; valor base 2 s/50 µs. Cortes anticipados y registro de 2509 eventos hasta 8 s verificados. 104 pares de sensibilidad sin cambio de desenlace; 30 corridas de paso, diferencias de espera hasta 49 µs en fases desplazadas. `make clean robustez` reproduce todo. El ZIP final se ejecutó en extracción limpia; CSV y derivados idénticos. Próximo hito: revisión humana; no quedan pruebas locales pendientes del plan.

- Implementación de revisión: C11 y contexto x86-64. La ruta de escritura solicita el mutex de notificación que usa ASI/MET en select().
- S0, S1, S2 y S3: 0, 3, 0 y 0 incumplimientos en 15 trabajos por escenario.
- Esperas máximas: 14 ms en S0, tres observaciones censuradas a 124,9 ms en S1, 2 ms en S2 y 0 ms en S3.
- Barrido nominal con 14 cargas y dos protocolos. Cambio entre 79,899 y 79,900 ms.
- Sensibilidad: 122 corridas. Incumplimientos en 26 de 61 corridas sin herencia (20 de 52 configuraciones únicas) y en 0 de sus pares con herencia. Tres pruebas adicionales verifican el empate del plazo.
- Próximo hito: revisión científica del artículo por los integrantes del equipo.

## 2. Objeto y ejecución

El modelo estudia una dependencia temporal sobre un mutex y el efecto de la herencia. Conserva los niveles relativos pertinentes al caso y usa números, costos y fases sintéticos. El mutex es compartido en S0–S2 y separado en S3. En un evento de recuperación se invalida el recurso, se cancela el trabajo pendiente de distribución y continúan los contextos y el calendario. El bus se reduce a una señal cada 125 ms y el consumo de CPU se comprueba en pasos de hasta 50 μs.

## 3. Evidencia y comandos

Desde este directorio, make evidence ejecuta pruebas, genera trazas, las valida, produce los CSV y escribe los fragmentos para LaTeX. make view prepara el visor. tests/mutation_test.sh ejecuta las mutaciones en copias temporales. README.md documenta los parámetros de línea de comandos. En el artículo se usan los CSV por trabajo. El contador max_block_ms de compatibilidad mide una llamada completa y puede incluir retornos después de la recuperación. Los CSV barrido_med3.csv y analitico_med3.csv, junto con resultados/README.md, documentan la versión anterior.

## 10. Inventario

Actualización 17/11: modificados include/config.h, src/main.c, src/rtos.c, src/scenario.c, src/trace.c, tests/experimentos.py, tests/figuras.py, Makefile y README; añadido tests/robustez.py y resultados/robustez_{horizonte,sensibilidad,paso}.csv. Se regenera docs/rtos/frontera.tex. La base original de cinco CSV conserva sus hashes.

Vigentes al 2026-11-16: Makefile (objetivo evidence), include/{config,flight_sw,pipe,trace}.h, src/{main,scenario,flight_sw,pipe,trace}.c, tests/{experimentos,figuras,validate_traces}.py, tests/mutation_test.sh, resultados/{trabajos,escenarios,barrido_v2,sensibilidad,limite_plazo}.csv, matriz y logs de mutaciones y out/ (trazas y visor regenerados). README.md documenta esta versión. Los registros anteriores se conservan como historial de implementación.

| Ruta | Tipo | Propósito | Estado |
| :--- | :--- | :--- | :--- |
| `AGENTS.md` | Documento | Contrato local | Activo |
| `ritmi.md` | Documento | Resumen RITMI: qué se hace + vínculo con investigacion/main.tex | Activo |
| `.git/` + `origin/main` | Git | Repo ZapanaDiego/entornoRTOS, rama main, primer push 2026-11-30 | Activo |
| `README.md` | Documento | Build, run, escenarios, visualizador, límites y enlace al reporte | Completo |
| `Makefile` | Build | Compilar, testear, ejecutar, visualizar | Completo |
| `.gitignore` | Git | Excluir binarios y datos generados | Activo |
| `include/` | Cabeceras | API del RTOS, bus y vuelo | Completo |
| `src/switch.S` | Ensamblador | Cambio de contexto x86-64 | Completo |
| `src/` | C | Scheduler, mutex, pipe/select, bus, vuelo, traza | Completo |
| `tests/test_signatures.c` | C | Firmas S0–S3 | Completo |
| `tests/test_bus.c` | C | 15 ciclos 1553 en 2 s | Completo |
| `tests/test_context.c` | C | Cambio de contexto y canarios | Completo |
| `tests/test_determinism.sh` | Shell | Dos ejecuciones idénticas | Completo |
| `tests/validate_traces.py` | Python | Valida resúmenes, eventos y fuentes de las trazas | Completo |
| `tests/mutation_test.sh` | Shell | 10 mutaciones controladas en copias | Completo |
| `viewer/viewer.html` | HTML/JS | Visualizador C/asm/tareas | Completo |
| `out/s0_pip_off.txt` … `out/s3_control.txt` | Trazas | Evidencia legible | Completo |
| `out/disasm.txt` | Generado | Desensamblación para el visor | Generado |
| `out/sX_data.js` | Generado | Datos del visor | Generado |
| `out/viewer.html` | Generado | Copia del visor | Generado |
| `resultados/README.md` | Documento | Reporte de resultados S0–S3 y validación | Completo |
| `resultados/test_matrix.csv` | Datos | Matriz de pruebas, variantes y mutaciones | Completo |
| `resultados/barrido_med3.csv` | Datos | Barrido de carga de `med_3` (5–150 ms) | Completo |
| `resultados/mutaciones/mutaciones.csv` | Datos | Matriz de 10 mutaciones | Completo |
| `resultados/hashes/` | Datos | SHA-256 de trazas, datos y variantes | Completo |
| `resultados/logs/` | Logs | Build, test, runs, mutaciones, cobertura y UBSan | Completo |
| `resultados/viewer_s1.png` | Imagen | Captura del visor en S1 | Completo |
| `resultados/viewer_s2.png` | Imagen | Captura del visor en S2 | Completo |
| `resultados/barrido_med3.csv` | Datos | Barrido de `med_3` (5–150 ms, 11 valores), S1 y S2 | Completo (regenerado 2026-11-09) |
| `resultados/analitico_med3.csv` | Datos | Predicción analítica del bloqueo y del reinicio | Completo |
| `tests/barrido_med3.sh` | Shell | Regenera el barrido en copia temporal | Completo |
| `tests/analisis_bloqueo.py` | Python | Punto fijo de la recurrencia de tiempo de respuesta | Completo |

## 11. Bitácora

| 2026-12-01 | Gemini 4 Argon | `src/main.c`, `tests/test_signatures.c`, `tests/experimentos.py`, `src/flight_sw.c`, `src/sem.c`, `src/switch.S` | Resultados ordenados y etiquetados por `S0 -> S1 -> S2 -> S3` (`--scenario all`, tests y resumen de experimentos) sin alterar hashes de CSV/trazas | `make test` PASS; `validate_traces.py` PASS; `experimentos.py` PASS; CSV intactos |
| 2026-12-01 | Muse Spark | `include/*.h`, `src/*.c`, `src/switch.S`, `tests/test_*.c` | Comentado línea por línea + cabecera S0–S3 en cada archivo, sin tocar lógica | `make clean && make` OK; `make test` PASS S0–S3, bus, contexto, determinismo |
| 2026-11-30 | Muse Spark | `ritmi.md`, `.gitignore`, `.git/` | Creación de ritmi.md, init, primer commit (294 archivos) y push a `origin/main` | `git push -u origin main` OK; status limpio |
| 2026-11-17 | Codex | Configuración, reloj, registro, CLI, extractor, generador, robustez, CSV y documentación | Implementadas I06–I14 del plan autorizado: duración/paso, corte exacto, registro dinámico y contrastes | make clean robustez PASS; extracción limpia del ZIP PASS; datos base intactos, 2509 eventos completos, 104 pares y 30 corridas de paso. |

**2026-11-16 · Codex.** Se instrumentó la ruta de escritura y se distinguió la cancelación del trabajo frente al inicio del siguiente. Se introdujeron parámetros de fase, carga y costos, se verificó el límite y se generaron datos y figuras desde la traza. GCC y Clang: misma evidencia numérica, pruebas y validador correctos. UBSan sin errores en pruebas y experimentos. Diez mutaciones detectadas.

| Fecha | Agente | Archivos | Cambio | Verificación |
| :--- | :--- | :--- | :--- | :--- |
| 2026-11-09 | OpenCode (Claude Haiku 5.5) | `tests/barrido_med3.sh`, `tests/analisis_bloqueo.py`, `resultados/barrido_med3.csv`, `resultados/analitico_med3.csv`, `resultados/README.md`, `AGENTS.md` | Cálculo analítico del bloqueo de `bc_dist` (recurrencia de tiempo de respuesta) que reproduce el barrido sin censura. Barrido versionado con 79 y 80 ms para verificar la predicción del umbral. Documentada la censura del bloqueo por el reset. | `make test` PASS; `validate_traces.py` PASS; barrido 9 puntos previos idénticos; 79 ms: 0 reinicios, 122,000 ms; 80 ms: 3 reinicios, 126,100 ms (analítico 126,000 ms sin censura); `config.h` restaurado a 150 ms en el árbol canónico. |
| 2026-11-07 | OpenCode (DeepSeek V4.1 Flash) | `tests/test_signatures.c`, `tests/validate_traces.py`, `tests/mutation_test.sh`, `resultados/`, `README.md`, `AGENTS.md` | Validación completa del entorno: firmas exactas, 40 repeticiones, variantes GCC/Clang/`-O0`/`-O3`/orden/carga, 10 mutaciones, barrido de `med_3`, validador de trazas, visor headless, cobertura y UBSan. Genera `resultados/README.md` y enlaza el reporte desde el README. | 3/3 `make test`; 40/40 idénticas; 10/10 mutaciones; S1 umbral 75–100 ms; 4/4 trazas PASS; visor PASS; 89.09% cobertura; UBSan PASS; hashes finales == baseline. |
| 2026-11-02 | OpenCode (DeepSeek V4.1 Flash) | `src/switch.S`, `include/`, `src/`, `tests/`, `viewer/`, `Makefile`, `README.md`, `AGENTS.md`, `.gitignore` | Migración a C + ensamblador x86-64: contexto propio, bus 1553, traza estructurada, visualizador HTML y pruebas de bus/contexto/determinismo. | `make test` PASS; S0 0/17.000/0, S1 3/125.000/3, S2 0/5.000/0, S3 0/3.000/0; `test_bus` 15 ciclos PASS; `test_context` PASS; determinismo PASS; visor S1/S2 verificado con Firefox headless. |
| 2026-11-02 | OpenCode (DeepSeek V4.1 Flash) | `Makefile`, `include/`, `src/`, `tests/`, `out/` | Implementación previa del entorno RTOS con `ucontext`, mutex/PIP, `select()`, software de vuelo y pruebas S0–S3. | `make test` PASS; S1 3 reinicios; S2 0. |

## 12. Checklist

- [x] Horizonte configurable y clasificación fuera_horizonte comprobados.
- [x] Registro largo completo; errores de memoria explícitos.
- [x] Horizontes 2/4/8 s y pasos 50/10/1 µs; límites medidos documentados.
- [x] Paquete final reproducido y comparado en extracción limpia.
- [x] `ritmi.md` creado (estado + vínculo con investigacion/main.tex RQ1–RQ3).
- [x] Repo GitHub `ZapanaDiego/entornoRTOS` en `main`, primer push OK.
- [x] Comentado línea por línea `include/`, `src/` y `tests/test_*.c` con cabecera S0–S3 (2026-12-01).
- [x] Salida de resultados ordenada y etiquetada por `S0 -> S1 -> S2 -> S3` (2026-12-01).

- [x] Línea base anterior reproducida en copia limpia.
- [x] Ruta de escritura con mutex y eventos por trabajo.
- [x] Firma de los cuatro escenarios, empate, barrido y sensibilidad.
- [x] Trazabilidad, comparación GCC/Clang, UBSan y mutaciones.
- [x] Generación de resultados del artículo con make evidence.
- [x] Documentación global y local actualizada.

- [x] Implementar cambio de contexto en `src/switch.S`.
- [x] Eliminar `ucontext` de `rtos.h` y `rtos.c`.
- [x] Añadir `test_context` con canarios de pila.
- [x] Extraer el bus 1553 a `bus1553.c`.
- [x] Añadir `test_bus` (15 ciclos en 2 s).
- [x] Instrumentar la traza con archivo, línea y función.
- [x] Generar datos estructurados para el visualizador.
- [x] Implementar `viewer/viewer.html`.
- [x] Añadir `test_determinism.sh`.
- [x] Verificar S0–S3.
- [x] Endurecer `test_signatures` con valores exactos.
- [x] Añadir `tests/validate_traces.py`.
- [x] Añadir `tests/mutation_test.sh` y ejecutar 10/10 mutaciones.
- [x] Repetir S0–S3 10 veces y comparar hashes.
- [x] Validar GCC vs Clang, `-O0`/`-O3`, orden y carga del host.
- [x] Barrido de `med_3` (5–150 ms).
- [x] Validar el visor con Node y Firefox headless.
- [x] Medir cobertura y ejecutar UBSan.
- [x] Generar `resultados/README.md`.
- [x] Actualizar README y AGENTS local.
- [ ] Integrar `validate_traces.py` en `make test` (opcional).
- [ ] Revisar PIP transitivo (opcional).
- [ ] Visor instrucción por instrucción (opcional).
- [x] Verificar el umbral de `med_3` entre 79 y 80 ms en copia temporal.
- [x] Versionar el barrido (`tests/barrido_med3.sh`) y el cálculo analítico.
- [x] Documentar la censura del bloqueo en S1.
- [x] Actualizar AGENTS.md global con los resultados de la revisión.

## 13. Criterios de aceptación

1. `make` compila C y ensamblador sin warnings.
2. `make test` pasa: firmas, bus, contexto y determinismo.
3. S0: 0 reinicios; S1: 3; S2: 0; S3: 0.
4. `grep -R ucontext include src` no devuelve nada.
5. Dos ejecuciones de S1 producen archivos idénticos.
6. El visualizador muestra S1 con `LOCK`, `WAIT`, `MISS`, `RESET` y S2 con
   `INHERIT`.
7. No se usa root, wall-clock ni aleatoriedad.
8. `python3 tests/validate_traces.py` pasa en S0–S3.
9. `./tests/mutation_test.sh` detecta 10/10 mutaciones.
10. `resultados/README.md` contiene los resultados reproducibles y sus límites.

## 14. Riesgos

| Riesgo | Mitigación |
| :--- | :--- |
| Error de alineación de pila en asm | `test_context` con canarios y S0–S3 |
| Registros callee-saved mal restaurados | Pruebas con llamadas a `trace_event` |
| Traza no determinista | Sin wall-clock/random; comparación byte a byte |
| Confundir el modelo con VxWorks | Aviso en README y AGENTS; nombres de API explícitos |
| Reset deja estados inconsistentes | `lost_mutex` + evento `UNWIND`; documentado |
| Datos del visor no generados | `make view` los regenera |
| Suite C autoconsistente | Validador de trazas + mutaciones + cálculo analítico |
| Mutación no detectada | Endurecer la prueba antes de cerrar el reporte |
| Documento global desactualizado | Pendiente de autorización; no se toca |

## 15. Protocolo para agentes

1. Leer este archivo y AGENTS.md de la raíz antes de tocar nada.
2. Trabajar solo en `entornoRTOS/` salvo autorización explícita.
3. No modificar `simulacion3D/`, `main.tex`, `references.bib` ni `fuentes/`.
4. No añadir dependencias externas.
5. Mantener el determinismo: sin wall-clock, sin random, sin hilos reales.
6. Actualizar §1, §10, §11 y §12 al cerrar cada turno.
7. Si el disco contradice este documento, prevalece el disco.
8. Commit después de cada milestone.

## 16. Primeros pasos

1. `make test` para verificar el entorno.
2. `make view` y abrir `out/viewer.html`.
3. Revisar S1 en `?scenario=S1&t=500100` y S2 en `?scenario=S2&t=500100`.
4. Decidir si se abordan las mejoras opcionales: PIP transitivo o visor
   instrucción por instrucción.

## Actualización operativa 2026-11-17 — I01–I05

Registro histórico I01–I05 (superado por §1): resumen único implementado; el siguiente paso entonces era I06. Inventario añadido: tests/resumen_sensibilidad.py y resultados/resumen_sensibilidad.csv. Makefile evidence invoca el resumen; README principal e histórico enlazan el diccionario docs/mejora/METRICAS_Y_PARAMETROS.md. Verificación: 52 configuraciones por modo; 20 fallidas S1, cero S2; repetición incoherente rechazada; CSV previos intactos. Bitácora: Codex ejecutó I01–I05 del plan autorizado, sin modificar lógica del simulador. Checklist: resumen [x], documentación [x], horizonte y robustez [ ].
