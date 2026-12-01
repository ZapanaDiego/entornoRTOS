# entornoRTOS — Simulación del Fallo de Prioridades en Mars Pathfinder

![C11](https://img.shields.io/badge/C11-GCC%20%2F%20Clang-blue?logo=c)
![x86-64](https://img.shields.io/badge/ASM-x86--64-informational)
![Python 3](https://img.shields.io/badge/Python-3.x-yellow?logo=python)
![Platform](https://img.shields.io/badge/OS-Linux%20x86--64-lightgrey?logo=linux)
![Determinism](https://img.shields.io/badge/Simulaci%C3%B3n-100%25%20Determinista-brightgreen)

Reconstrucción determinista de un núcleo de tiempo real (RTOS) con planificación por prioridad fija en **C11 y ensamblador x86-64**, desarrollada para el trabajo final del curso de **Sistemas Operativos** (Universidad La Salle, Arequipa).

El entorno reproduce el incidente de **inversión de prioridades no acotada** ocurrido en julio de 1997 en el ordenador de vuelo del módulo de aterrizaje (*lander*) **Mars Pathfinder** (VxWorks), junto con su contrafactual con **herencia de prioridad (PIP)** y un escenario de control sin recurso compartido.

> **Nota de precisión:** El fallo ocurrió en el ordenador de vuelo del *lander* Pathfinder, no en el rover Sojourner. El código aquí presente es una reconstrucción académica determinista y no el código propietario original de VxWorks.

---

## Tabla de contenidos

- [1. ¿Qué problema reproduce este proyecto?](#1-qué-problema-reproduce-este-proyecto)
- [2. Arquitectura de tareas y prioridades](#2-arquitectura-de-tareas-y-prioridades)
- [3. Escenarios experimentales y resultados](#3-escenarios-experimentales-y-resultados)
- [4. Capturas y análisis del visualizador](#4-capturas-y-análisis-del-visualizador)
- [5. Cómo compilar y ejecutar](#5-cómo-compilar-y-ejecutar)
- [6. Batería de pruebas y validación](#6-batería-de-pruebas-y-validación)
- [7. Estructura del repositorio](#7-estructura-del-repositorio)
- [8. Límites del modelo y robustez](#8-límites-del-modelo-y-robustez)

---

## 1. ¿Qué problema reproduce este proyecto?

El ordenador de vuelo operaba sobre un ciclo de bus **MIL-STD-1553 a 8 Hz (125 ms)**. En cada ciclo, la tarea de distribución `bc_dist` debía completar su trabajo antes del siguiente chequeo de `bc_sched` (watchdog).

Cuando la tarea meteorológica de baja prioridad (`ASI/MET`) retenía el mutex interno de `select()` y era desalojada por tareas de prioridad intermedia (`med_1`–`med_3`), `bc_dist` quedaba bloqueada esperando el mismo mutex sin que `ASI/MET` pudiera avanzar para liberarlo. Al cumplirse los 125 ms sin que `bc_dist` terminara, el watchdog disparaba un reinicio del sistema.

```mermaid
flowchart LR
    A["1. ASI/MET (prio 7)<br/>toma select_mutex"] --> B["2. bc_sched (prio 1)<br/>inicia ciclo 1553"]
    B --> C["3. bc_dist (prio 3)<br/>pide select_mutex y se bloquea"]
    C --> D{"¿Herencia de<br/>prioridad (PIP)?"}
    D -- "No (S1)" --> E["med_1..3 (prio 4-6)<br/>ocupan la CPU"]
    E --> F["Supera 125 ms<br/>Watchdog reinicia"]
    D -- "Sí (S2)" --> G["ASI/MET hereda prio 3<br/>y libera mutex en 2 ms"]
    G --> H["bc_dist termina a tiempo<br/>0 reinicios"]
```

---

## 2. Arquitectura de tareas y prioridades

Menor número representa **mayor prioridad** (convención estilo VxWorks):

| Tarea | Prioridad | Rol en la simulación | Recurso compartido |
| :--- | :---: | :--- | :--- |
| `bc_sched` | `1` | Planificador del bus 1553 y supervisión tipo *watchdog* cada 125 ms | — |
| `bc_dist` | `3` | Distribuye datos del bus mediante `pipeWrite()` | `select_mutex` |
| `med_1`, `med_2`, `med_3` | `4`–`6` | Carga intermedia de CPU (comunicaciones, telemetría, etc.) | Ninguno |
| `asi_met` | `7` | Tarea científica/meteorológica que invoca `select()` | `select_mutex` |

---

## 3. Escenarios experimentales y resultados

Se evalúan **4 escenarios** durante un horizonte nominal de 2 segundos (15 ciclos completos del bus 1553):

| Escenario | Configuración | A tiempo | Incumplimientos / Reinicios | Espera máx. por mutex | Tiempo de respuesta máx. ($R_{\max}$) |
| :---: | :--- | :---: | :---: | :---: | :---: |
| **S0** | Carga baja, PIP desactivado | 15 / 15 | **0** | 14.0 ms | 19.1 ms |
| **S1** | Carga alta, **PIP desactivado** (fallo) | 12 / 15 | **3** | ≥ 124.9 ms *(cortada por watchdog)* | 5.1 ms *(solo trabajos terminados)* |
| **S2** | Carga alta, **PIP activado** (parche) | 15 / 15 | **0** | 2.0 ms | 7.1 ms |
| **S3** | Carga alta, **mutex separados** (control) | 15 / 15 | **0** | 0.0 ms | 5.1 ms |

*Fuente: [`resultados/escenarios.csv`](resultados/escenarios.csv) y [`resultados/trabajos.csv`](resultados/trabajos.csv).*

**Lectura clave:**
- En **S1**, la inversión de prioridades no ocurre por error del planificador ni porque las tareas medias usen el mutex, sino porque impiden que `asi_met` recupere la CPU para soltarlo.
- En **S2**, habilitar herencia de prioridad (`PIP on`) reduce la espera máxima de ≥ 124.9 ms a **2.0 ms** y elimina por completo los 3 reinicios.

---

## 4. Capturas y análisis del visualizador

El proyecto incluye un visualizador web interactivo (`viewer/viewer.html`) que muestra en simultáneo el código C ejecutado, su desensamblado en ensamblador x86-64 (`objdump`), el estado de las tareas, la propiedad del mutex y los contadores del bus 1553.

### Escenario S1 — Carga alta sin herencia de prioridad (`PIP off`)

![Visualizador en escenario S1 sin herencia de prioridad](resultados/viewer_s1.png)

**Análisis de la captura (`t = 0.500100 s`, ciclo 4):**
- `bc_dist` (prioridad 3) aparece en estado **`BLOCKED`** esperando `select_mutex`.
- El dueño del mutex es `asi_met` (prioridad 7), que permanece en **`READY`** sin poder ejecutarse.
- Con `PIP = off`, la tarea intermedia `med_1` (prioridad 4) pasa a **`RUNNING`** y ocupa la CPU.
- Resultado del escenario: **3 fallos / 3 reinicios** y bloqueo máximo de **125 ms**.

---

### Escenario S2 — Carga alta con herencia de prioridad (`PIP on`)

![Visualizador en escenario S2 con herencia de prioridad](resultados/viewer_s2.png)

**Análisis de la captura (`t = 0.500100 s`, ciclo 4):**
- En el mismo instante en que `bc_dist` se bloquea por `select_mutex`, `sem_take()` eleva dinámicamente la **prioridad efectiva** de `asi_met` de `7` a **`3`** (`INHERIT`).
- `asi_met` pasa inmediatamente a **`RUNNING`** por encima de `med_1`, `med_2` y `med_3`, libera el mutex en 2 ms y devuelve el control a `bc_dist`.
- Resultado del escenario: **0 fallos / 0 reinicios**.

---

## 5. Cómo compilar y ejecutar

### Requisitos
- Linux x86-64
- `gcc` o `clang` (C11), GNU `make`, `objdump` (`binutils`)
- Python 3 (solo biblioteca estándar)

### Compilación y pruebas rápidas

```bash
# Limpiar y compilar el simulador
make clean && make

# Ejecutar la batería unitaria y de determinismo
make test
```

Salida esperada de `make test`:

```text
./test_signatures
S0: resets=0 max_block_ms=17.000 misses=0
S1: resets=3 max_block_ms=125.000 misses=3
S2: resets=0 max_block_ms=5.000 misses=0
S3: resets=0 max_block_ms=3.000 misses=0
PASS
./test_bus
bus: cycles=15 (esperado 15)
PASS
./test_context
context: a=5 b=5 bad_stacks=0
PASS
./tests/test_determinism.sh
determinism: PASS
```

### Visualizador local y evidencia completa

```bash
# Generar los 4 escenarios (S0-S3) y preparar el visualizador web en out/viewer.html
make view

# Regenerar trazas, experimentos, sensibilidad y figuras
make evidence

# Ejecutar además la verificación de robustez (horizontes 2/4/8 s y pasos 50/10/1 us)
make robustez
```

### Ejecución parametrizada por CLI

Todas las opciones numéricas de la CLI se expresan en **microsegundos**:

```bash
./entornoRTOS --scenario s1 --no-viewer --med3-us 79900 --out /dev/stdout
```

Opciones disponibles: `--phase-us`, `--select-us`, `--med1-period-us`, `--med2-period-us`, `--med3-us`, `--duration-us` (defecto `2000000`), `--step-us` (defecto `50`).

---

## 6. Batería de pruebas y validación

La verificación se organiza en dos niveles:

1. **Pruebas rápidas en C y Bash (`make test`):**
   - `tests/test_context.c`: verifica el cambio de contexto en ensamblador x86-64 (`src/switch.S`) sin corrupción de pilas.
   - `tests/test_bus.c`: comprueba que el bus 1553 complete exactamente 15 ciclos en el horizonte base.
   - `tests/test_signatures.c`: valida las firmas exactas de reinicios, incumplimientos y bloqueos en `S0`–`S3`.
   - `tests/test_determinism.sh`: ejecuta `S1` dos veces y compara byte a byte las salidas (`.txt` y `_data.js`).
2. **Validación, sensibilidad y robustez (`make evidence`, `make robustez`, `tests/mutation_test.sh`):**
   - `tests/validate_traces.py`: comprueba la coherencia estructural y temporal de las trazas.
   - `tests/experimentos.py` y `tests/resumen_sensibilidad.py`: ejecutan barridos de carga y generan los CSV en `resultados/`.
   - `tests/robustez.py`: contrasta horizontes de **2, 4 y 8 segundos** (`15/31/63` trabajos; `S1` con `3/7/15` incumplimientos) y resoluciones de paso de **50, 10 y 1 µs**.
   - `tests/mutation_test.sh`: evalúa 10 variantes mutadas en copias temporales y guarda la matriz en `resultados/test_matrix.csv`.

---

## 7. Estructura del repositorio

```text
entornoRTOS/
├── include/          # Cabeceras del núcleo RTOS, semáforos, pipes, bus 1553 y escenarios
├── src/              # Implementación en C11 (rtos.c, sem.c, pipe.c, bus1553.c, flight_sw.c, ...) y switch.S
├── tests/            # Pruebas unitarias en C, scripts de determinismo, mutación y validación en Python
├── viewer/           # Visualizador web interactivo (viewer.html)
├── resultados/       # CSV de experimentos, sensibilidad, robustez y capturas (viewer_s1.png, viewer_s2.png)
├── out/              # Artefactos generados al compilar y ejecutar (trazas, desensamblado, datos del visor)
└── Makefile          # Objetivos: all, test, all-scenarios, view, evidence, robustez, clean
```

---

## 8. Límites del modelo y robustez

- **Parámetros sintéticos:** los niveles numéricos de prioridad, costos de ejecución y fases iniciales son sintéticos y calibrados para reproducir el mecanismo causal descrito por Reeves (1997, 1999).
- **Resolución temporal:** el paso de CPU por defecto es de 50 µs (`--step-us`). En las pruebas de robustez (`50`, `10` y `1` µs), la espera en casos no alineados varió hasta 49 µs sin alterar ningún desenlace.
- **Horizonte finito:** los ensayos hasta 8 s (`robustez_horizonte.csv` y `robustez_sensibilidad.csv`, 104 pares en 52 configuraciones) confirman estabilidad sin cambios de presencia/ausencia de fallos, aunque constituyen una observación finita y no una prueba formal de planificabilidad ilimitada.
- **Abstracciones:** se modela herencia directa sobre un recurso compartido y se abstrae el bus 1553 como señal periódica; al dispararse el reset, se invalida el mutex y se cancela el trabajo pendiente conservando calendario y contextos.
