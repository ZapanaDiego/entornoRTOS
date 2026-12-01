> Registro histórico: los valores de bloqueo de este documento miden la llamada completa. Para las métricas vigentes por trabajo y parámetros, consultar `../../docs/mejora/METRICAS_Y_PARAMETROS.md`. El resumen vigente de configuraciones únicas es `resumen_sensibilidad.csv`.

# Evidencia de la edición de revisión

**2026-11-16.** Para regenerar los datos, ejecutar make evidence desde entornoRTOS/; para los valores exactos usar trabajos.csv, escenarios.csv, barrido_v2.csv, sensibilidad.csv y limite_plazo.csv.

| Escenario | Completados de 15 | Incumplimientos | Espera del mutex |
|---|---:|---:|---:|
| S0 | 15 | 0 | 14 ms máximos |
| S1 | 12 | 3 | 3 solicitudes sin adquisición al chequeo, censuradas a 124,9 ms |
| S2 | 15 | 0 | 2 ms máximos |
| S3 | 15 | 0 | 0 ms |

El barrido nominal tiene 28 ejecuciones y la transición en S1 se observa entre 79,899 y 79,900 ms. En sensibilidad hubo 26/61 configuraciones con incumplimientos sin herencia y 0/61 con herencia. Los tres casos de plazo cumplen antes y se cancelan en igualdad o después. Las pruebas y trazas pasaron en GCC y Clang. UBSan no reportó errores y se detectaron diez mutaciones. El nombre max_block_ms se conserva para compatibilidad con los resúmenes del visor e incluye trabajo propio o retorno tras recuperación.

## Resultados históricos de noviembre de 2026

El contenido siguiente documenta los experimentos previos a la medición por trabajo y a la ruta de escritura revisada. Corresponde a la implementación histórica.

# Reporte de resultados — Simulación del fallo de Mars Pathfinder (S0–S3)

> **Fecha:** 2026-11-07
> **Host:** AMD Ryzen AI 7 350, x86-64, Linux 7.3.3
> **Compiladores:** GCC 16.2.1 y Clang 23.1.4
> **Modelo:** C11 + ensamblador x86-64 (`src/switch.S`)
>
> **Aviso de honestidad:** este documento reporta los resultados de un modelo
> determinista. **No es VxWorks**, no es el binario de vuelo y no usa telemetría.
> Los tiempos son parámetros de calibración declarados. El fallo histórico
> ocurrió en el ordenador de vuelo del lander, no en el rover Sojourner.

## 1. Resumen ejecutivo

Se ejecutaron los cuatro escenarios del modelo, se repitieron 10 veces por
escenario, se probaron variantes de compilación y carga del host, se aplicaron
10 mutaciones controladas y se validaron las trazas y el visor.

| Escenario | PIP | Carga | Mutex | Reinicios | Bloqueo máx. | Fallos de plazo |
| :--- | :---: | :--- | :--- | :---: | :---: | :---: |
| **S0** | off | baja (`med_3` 5 ms) | compartido | **0** | 17.000 ms | 0 |
| **S1** | off | alta (`med_3` 150 ms) | compartido | **3** | 125.000 ms | 3 |
| **S2** | on | alta | compartido | **0** | 5.000 ms | 0 |
| **S3** | off | alta | separados | **0** | 3.000 ms | 0 |

Resultados de la validación:

- `make test`: **3/3 corridas PASS**, con firmas exactas.
- Repeticiones: **40/40 ejecuciones idénticas** (10 por escenario).
- Mutaciones: **10/10 detectadas**.
- Barrido de carga: S1 cruza el umbral entre **79 y 80 ms** (predicho por el cálculo
  analítico y confirmado por simulación); S2 permanece estable.
- Trazas: **4/4 escenarios PASS** con 470–577 eventos cada uno.
- Visor: **4/4 escenarios cargan**; capturas S1 y S2 verificadas.
- Cobertura: **89.09%** de líneas en los archivos del modelo.
- UBSan: **sin errores en tiempo de ejecución**.

La conclusión es que el modelo reproduce el mecanismo causal y que la suite
detecta fallos reales, no solo ejecuciones que terminan en `PASS`.

## 2. Configuración del experimento

### 2.1. Tareas

| Tarea | Prioridad | Período / activación | WCET | Rol |
| :--- | :---: | :--- | :---: | :--- |
| `sim_stop` | 0 | 2 s | — | Termina la simulación |
| `bc_sched` | 1 | 125 ms | 100 µs | Ciclo 1553 y watchdog |
| `bc_dist` | 3 | Tras el bus | 2 ms | Distribuye datos; `select()` |
| `med_1` | 4 | 20 ms | 3 ms | Carga de CPU |
| `med_2` | 5 | 25 ms | 4 ms | Carga de CPU |
| `med_3` | 6 | 500 ms | 150 ms (alta) / 5 ms (baja) | Ráfaga de compresión |
| `asi_met` | 7 | 500 ms (fase 499 ms) | 0,4 ms + 3 ms de `select()` | Sensores |
| `t_exec` | 99 | — | — | CPU ociosa |

Menor número = mayor prioridad. El tiempo es simulado en microsegundos y
`cpu_work()` avanza en pasos de 50 µs.

### 2.2. Escenarios

| Escenario | PIP | `med_3` | Mutex | Propósito |
| :--- | :---: | :---: | :--- | :--- |
| S0 | off | 5 ms | compartido | Línea base de carga baja |
| S1 | off | 150 ms | compartido | Reproducir la inversión |
| S2 | on | 150 ms | compartido | Aplicar la corrección |
| S3 | off | 150 ms | separados | Control sin recurso compartido |

## 3. Resultados globales

```text
S0: resets=0 max_block_ms=17.000 misses=0
S1: resets=3 max_block_ms=125.000 misses=3
S2: resets=0 max_block_ms=5.000 misses=0
S3: resets=0 max_block_ms=3.000 misses=0
PASS
bus: cycles=15 (esperado 15)
PASS
context: a=5 b=5 bad_stacks=0
PASS
determinism: PASS
```

`max_block_ms` se mide desde antes de `rtos_select()` hasta su retorno; incluye
la espera y la sección crítica de 3 ms.

## 4. Trazas representativas

### 4.1. S1 — reproducción del fallo

```text
[0.499000] LOCK    asi_met  prio=7 select_mutex
[0.500000] PREEMPT asi_met  prio=7 bc_sched
[0.500000] WAKE    bc_dist  prio=3 bus_sem
[0.500100] WAIT    bc_dist  prio=3 select_mutex
[0.507100] BURST   med_3    prio=6 compression
[0.625000] MISS    bc_sched prio=1 bc_dist
[0.625000] RESET   bc_sched prio=1 watchdog
[0.733200] UNWIND  asi_met  prio=7 select_mutex
```

Secuencia: `ASI/MET` (prioridad 7) toma el mutex de `select()`; `bc_sched`
(prioridad 1) la expropia en el ciclo de 125 ms; `bc_dist` (prioridad 3) se
bloquea en el mismo mutex; las tareas medias 4–6 consumen CPU y no dejan correr
a `ASI/MET`; a los 625 ms `bc_sched` detecta que `bc_dist` no terminó y el
watchdog reinicia. El patrón se repite a 1.125 s y 1.625 s: **3 reinicios**.
El evento `UNWIND` registra la liberación del mutex que el reset invalidó.

### 4.2. S2 — corrección con PIP

```text
[0.500100] WAIT    bc_dist  prio=3 select_mutex
[0.500100] INHERIT asi_met  prio=3 select_mutex
[0.502100] UNLOCK  asi_met  prio=3 select_mutex
[0.502100] WAKE    bc_dist  prio=3 select_mutex
[0.505100] UNLOCK  bc_dist  prio=3 select_mutex
```

`ASI/MET` hereda la prioridad 3, corre por encima de las tareas medias, termina
sus 2 ms restantes y libera el mutex. `bc_dist` completa su sección crítica de
3 ms. **0 reinicios**, bloqueo máximo 5 ms.

### 4.3. S3 — control

`ASI/MET` y `bc_dist` usan mutex separados (`asi_select_mutex` y
`dist_select_mutex`). `ASI/MET` puede retrasarse, pero no bloquea a `bc_dist`.
`bc_dist` tarda 3 ms en su propia sección crítica. **0 reinicios**. Esto
demuestra que la causa es el recurso compartido, no la carga por sí sola.

### 4.4. S0 — línea base

Con `med_3` de 5 ms, el bloqueo máximo es 17 ms:

```text
3 ms (med_1) + 4 ms (med_2) + 5 ms (med_3) + 2 ms (resto de ASI/MET) + 3 ms (select de bc_dist)
```

Sin reinicios y sin fallos de plazo.

## 5. Validación de la suite

### 5.1. Pruebas base

`make test` se ejecutó tres veces consecutivas con resultados idénticos:

- `test_signatures`: S0 0, S1 3, S2 0, S3 0; bloqueos 17/125/5/3 ms; fallos 0/3/0/0.
- `test_bus`: 15 ciclos en 2 s.
- `test_context`: `a=5 b=5 bad_stacks=0`.
- `test_determinism.sh`: dos ejecuciones de S1 idénticas.

`test_signatures` se endureció para exigir los valores exactos, no solo
`S1 >= 1`. Los valores de calibración quedaron congelados en la prueba.

### 5.2. Repeticiones y variantes

| Prueba | Casos | Resultado |
| :--- | :---: | :--- |
| 10 ejecuciones por escenario | 40 | 40/40 idénticas; un solo hash por escenario |
| Orden invertido (S3, S2, S1, S0) | 4 | 4/4 idénticas |
| Carga del host con `taskset` + `yes` | 3 | 3/3 idénticas |
| GCC vs Clang | 4 | 4/4 trazas idénticas |
| `-O0` vs `-O3` | 8 | 8/8 trazas idénticas |
| Compilación limpia final | 1 | Hashes idénticos a la línea base |

Nota: los `data.js` de GCC y Clang no se comparan completos porque embeben la
desensamblación de cada binario. La comparación de portabilidad se hizo sobre
las trazas de texto.

### 5.3. Mutaciones controladas

Cada mutación se aplicó en una copia en `/tmp/opencode`; el árbol canónico no se
modificó. Una mutación se considera detectada si `make test` o el validador de
trazas falla.

| # | Mutación | Observación | Detectada por |
| :---: | :--- | :--- | :--- |
| M1 | S1 con PIP encendido | S1: 0 reinicios, 5 ms | `test_signatures` |
| M2 | S2 con PIP apagado | S2: 3 reinicios, 125 ms | `test_signatures` |
| M3 | S3 con mutex compartido | S3: 3 reinicios, 125 ms | `test_signatures` |
| M4 | `med_3` alta reducida a 5 ms | S1: 0 reinicios, 17 ms | `test_signatures` |
| M5 | Quitar `rtos_reset()` | S1: 0 reinicios, 227.1 ms, 3 fallos | `test_signatures` |
| M6 | `sem_take` ignora PIP | S2: 3 reinicios, 125 ms | `test_signatures` |
| M7 | `pick_next` invertido | S1/S2/S3: 4 reinicios, 3 ms | `test_signatures` |
| M8 | `cycle_count` no incrementa | 0 ciclos | `test_bus` |
| M9 | `switch.S` corrompe el retorno | violación de segmento | `test_signatures` / `test_context` |
| M10 | `trace_summary` falsea reinicios | `make test` pasa; la traza miente | `validate_traces.py` |

Resultado: **10/10 detectadas**. M10 demuestra por qué no basta con que
`make test` pase: la validación de trazas detecta una salida incoherente que las
pruebas C no miran.

### 5.4. Barrido de carga

Se varió `MED3_WCET_HIGH_US` en una copia temporal con
`tests/barrido_med3.sh` (el árbol canónico no se modifica). Los valores 79 y
80 ms se añadieron después para verificar la predicción analítica.

| `med_3` (ms) | S1 reinicios | S1 bloqueo (ms) | S1 fallos | S2 reinicios | S2 bloqueo (ms) |
| :---: | :---: | :---: | :---: | :---: | :---: |
| 5 | 0 | 17.000 | 0 | 0 | 5.000 |
| 10 | 0 | 22.000 | 0 | 0 | 5.000 |
| 20 | 0 | 39.000 | 0 | 0 | 5.000 |
| 30 | 0 | 52.000 | 0 | 0 | 5.000 |
| 50 | 0 | 86.000 | 0 | 0 | 5.000 |
| 75 | 0 | 118.000 | 0 | 0 | 5.000 |
| 79 | 0 | 122.000 | 0 | 0 | 5.000 |
| 80 | 3 | 126.100 | 3 | 0 | 5.000 |
| 100 | 3 | 125.000 | 3 | 0 | 5.000 |
| 125 | 3 | 125.000 | 3 | 0 | 5.000 |
| 150 | 3 | 125.000 | 3 | 0 | 5.000 |

El umbral de S1 está entre **79 y 80 ms**. Para 100 ms o más, el valor
125,000 es **censurado**: el reset llega a 625 ms y corta el bloqueo. A 80 ms, el
valor 126,100 incluye 0,1 ms de la reanudación tras el reset; el bloqueo sin
censura sería 126,0 ms (`tests/analisis_bloqueo.py`). S2 se mantiene en 5 ms en
todo el barrido.

El cálculo analítico de la espera de `bc_dist` (punto fijo de la recurrencia de
tiempo de respuesta sobre `med_1`, `med_2` y `med_3`) reproduce los valores
medidos sin censura, con 0 ms de diferencia en 7 de 7 puntos sin reinicio, y
predice el reinicio a partir de 80 ms. Ver `analitico_med3.csv`.

### 5.5. Validador de trazas

`python3 tests/validate_traces.py` verificó:

- S0: 470 eventos; S1: 562; S2: 577; S3: 565.
- `summary.resets == count(RESET)` y `summary.deadline_misses == count(MISS)`.
- S1: 3 `RESET` en 625/1125/1625 ms, 3 `MISS`, 3 `UNWIND`.
- S2: 3 `INHERIT` de `asi_met` con prioridad 3 en 500.1/1000.1/1500.1 ms.
- S3: `asi_select_mutex` y `dist_select_mutex`, sin `select_mutex`.
- 8 tareas en las instantáneas; bus con 15 ciclos.
- Cada evento con `file`/`line` apunta a una línea existente que contiene `trace_event`.
- `sources`, `asm` y `disasm` no vacíos.

Resultado: **4/4 PASS**.

### 5.6. Visor

- Validación estructural con Node: `SCENARIOS` contiene S0–S3; los cuatro tienen
  eventos, resumen, 18 fuentes, `switch.S` y desensamblación. **4/4 PASS**.
- Firefox headless, 1600 × 1000:
  - `resultados/viewer_s1.png` (231.310 bytes).
  - `resultados/viewer_s2.png` (227.093 bytes).
  - Las capturas no están en blanco y difieren entre S1 y S2.

### 5.7. Cobertura y UBSan

| Archivo | Líneas | Ejecutadas |
| :--- | :---: | :---: |
| `src/rtos.c` | 170 | 92.94% |
| `src/sem.c` | 166 | 82.53% |
| `src/pipe.c` | 63 | 88.89% |
| `src/flight_sw.c` | 71 | 94.37% |
| `src/bus1553.c` | 16 | 93.75% |
| **Total** | **486** | **89.09%** |

La cobertura es un diagnóstico, no una prueba de validez. Las líneas no
ejecutadas corresponden principalmente a caminos de timeout y error.

UBSan (`-fsanitize=undefined -fno-sanitize-recover=all`) ejecutó `make test`
completo sin errores en tiempo de ejecución. ASan y Valgrind no se usaron como
criterio porque el cambio de pila propio puede confundirlos.

## 6. Interpretación frente a las preguntas de investigación

- **RQ1 — causa raíz:** el mutex compartido de `select()` sin herencia de
  prioridad, combinado con carga de tareas medias. S1 falla; S3, con mutex
  separados, no falla. El barrido muestra que la carga es una condición
  necesaria: con `med_3` ≤ 75 ms no hay reinicio.
- **RQ2 — manifestación temporal:** `bc_dist` queda bloqueada, el ciclo de
  125 ms se incumple y `bc_sched` reinicia. La traza S1 muestra el bloqueo, los
  3 `MISS`, los 3 `RESET` y el `UNWIND` posterior.
- **RQ3 — corrección:** con PIP, `ASI/MET` hereda la prioridad 3, termina la
  sección crítica y `bc_dist` completa antes del siguiente ciclo. S2 tiene
  0 reinicios y 5 ms de bloqueo. S3 confirma que sin recurso compartido no hay
  inversión.

## 7. Límites

1. Modelo determinista, **no emulación de VxWorks**.
2. Tiempos sintéticos calibrados, no telemetría.
3. Visor y traza a nivel de evento, no instrucción por instrucción.
4. Sin caché, pipeline ni protocolo 1553 detallado.
5. El reset no reinicia contextos; libera recursos y descarta la liberación
   pendiente.
6. La herencia de prioridad es directa; no se modela una cadena transitiva.
7. Host x86-64; el procesador histórico era de la familia RS6000/PowerPC. La ISA
   del host no afecta a la lógica porque el tiempo es simulado; `switch.S` es un
   cambio de contexto x86-64 real, no una emulación del RS6000.
8. En Reeves, `bc_dist` se bloquea en `pipeWrite()`; el modelo lo representa en
   `rtos_select()`, que usa el mismo mutex interno. Es una compresión declarada.
9. La tarea de prioridad 2 (entrada/aterrizaje) no está modelada.
10. `make test` no ejecuta automáticamente `validate_traces.py` ni
    `mutation_test.sh`; son validaciones separadas y así se reportan.

## 8. Reproducibilidad y evidencia

```bash
cd entornoRTOS
make clean && make && make test
make all-scenarios
make view
python3 tests/validate_traces.py
./tests/mutation_test.sh
```

Evidencia:

- Trazas: `../out/s0_pip_off.txt` … `../out/s3_control.txt`.
- Datos del visor: `../out/s0_data.js` … `../out/s3_data.js`.
- Visor: `../out/viewer.html?scenario=S1&t=500100`.
- Hashes: `hashes/baseline_traces.sha256`, `hashes/final_traces.sha256`,
  `hashes/final_data.sha256`, `hashes/variants.sha256`.
- Matriz de pruebas: `test_matrix.csv`.
- Mutaciones: `mutaciones/mutaciones.csv` y `mutaciones/M1..M10.diff`.
- Barrido: `barrido_med3.csv`, generado con `tests/barrido_med3.sh`.
- Cálculo analítico: `analitico_med3.csv`, generado con
  `python3 tests/analisis_bloqueo.py --out resultados/analitico_med3.csv`.
- Logs: `logs/`.
- Capturas: `viewer_s1.png`, `viewer_s2.png`.

Los hashes de las trazas finales coinciden byte a byte con la línea base
capturada antes de la compilación limpia.

## 9. Conclusión

El modelo reproduce la cadena causal del caso: `ASI/MET` retiene el mutex,
las tareas medias la expropian, `bc_dist` se bloquea y el watchdog reinicia.
Con PIP, el bloqueo se acota y desaparece el reinicio. S3 confirma que el
recurso compartido es la causa.

La evidencia no es solo que `make test` imprima `PASS`: 10 mutaciones
controladas fueron detectadas, incluida una que deja pasar las pruebas C pero
falsea la traza. Las repeticiones, las variantes de compilación y el barrido de
carga muestran que el resultado es estable y sensible a la variable causal.


## Revisión de robustez — 17/11/2026

`make clean robustez` reproduce la base y los contrastes de horizonte/paso. Requiere Linux x86-64, compilador C11, make, binutils y Python 3 (biblioteca estándar). `--duration-us` fija la observación (por defecto 2000000); `--step-us` fija el máximo paso CPU (por defecto 50). Las opciones numéricas admiten enteros positivos hasta 60000000. Las resoluciones evaluadas son 50, 10 y 1 µs; no se atribuye precisión a otros pasos.

La simulación recorta el último paso al horizonte. Un trabajo pendiente cuyo chequeo cae al cierre o después se marca `fuera_horizonte`, sin imputar incumplimiento. El registro estructurado amplía memoria dinámicamente y falla explícitamente si no puede hacerlo; se ensaya una traza de ocho segundos que supera la capacidad anterior de 2048 eventos.

- `robustez_horizonte.csv`: 12 filas S0–S3 a 2/4/8 s; 15/31/63 trabajos y S1 con 3/7/15 incumplimientos; otros escenarios sin incumplimientos.
- `robustez_sensibilidad.csv`: 104 pares (52 configuraciones × dos modos); ningún cambio de presencia/ausencia de fallos entre 2 y 8 s.
- `robustez_paso.csv`: 30 corridas, marcas del cuarto trabajo para tres cargas nominales y dos desfases adicionales. La espera varió hasta 49 µs entre pasos en los casos no alineados, sin cambio de desenlace por el paso.

Los 49 µs son una diferencia medida, no una cota global de error. Ocho segundos constituyen una observación finita, no una prueba de planificabilidad ilimitada. Los cinco CSV base y los siete derivados gráficos anteriores permanecen numéricamente idénticos. Las entradas anteriores de este documento describen versiones históricas.
