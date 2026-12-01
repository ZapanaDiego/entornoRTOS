# entornoRTOS — Simulación Determinista del Fallo de Prioridades en Mars Pathfinder

![C11](https://img.shields.io/badge/C11-GCC%20%2F%20Clang-blue?logo=c)
![x86-64](https://img.shields.io/badge/ASM-x86--64-informational)
![Python 3](https://img.shields.io/badge/Python-3.x-yellow?logo=python)
![Platform](https://img.shields.io/badge/OS-Linux%20x86--64-lightgrey?logo=linux)
![Determinism](https://img.shields.io/badge/Simulaci%C3%B3n-100%25%20Determinista-brightgreen)

Reconstrucción determinista de un núcleo de tiempo real (**RTOS**) con planificación expulsiva por prioridad fija en **C11 y ensamblador x86-64**, desarrollada como base empírica del trabajo de investigación del curso de **Sistemas Operativos** (Universidad La Salle, Arequipa).

El entorno reproduce paso a paso el mecanismo causal de la **inversión de prioridades no acotada** ocurrido en julio de 1997 en el ordenador de vuelo del módulo de aterrizaje (*lander*) **Mars Pathfinder** sobre VxWorks, contrastándolo con:
- **`S0`** — Línea base de carga baja sin herencia de prioridad (`PIP off`).
- **`S1`** — Escenario del fallo con carga alta y sin herencia de prioridad (`PIP off`).
- **`S2`** — Escenario corregido con carga alta y **herencia de prioridad activada (`PIP on`)**.
- **`S3`** — Escenario de control con carga alta y **mutex separados** (sin contención).

> **Nota de precisión:** Los reinicios ocurrieron en el ordenador de vuelo del *lander* Pathfinder (Carl Sagan Memorial Station), no en el rover Sojourner. Este proyecto es un modelo determinista de eventos discretos y cambio de contexto real en x86-64; no es el código propietario de VxWorks ni telemetría cruda de vuelo.

---

## Tabla de contenidos

- [1. ¿Qué problema reproduce la simulación?](#1-qué-problema-reproduce-la-simulación)
- [2. Cómo funciona internamente el simulador RTOS](#2-cómo-funciona-internamente-el-simulador-rtos)
  - [2.1. Reloj virtual y avance de CPU (`cpu_work`)](#21-reloj-virtual-y-avance-de-cpu-cpu_work)
  - [2.2. Cambio de contexto real en ensamblador x86-64 (`src/switch.S`)](#22-cambio-de-contexto-real-en-ensamblador-x86-64-srcswitchs)
  - [2.3. Planificador expulsivo por prioridad fija (`src/rtos.c`)](#23-planificador-expulsivo-por-prioridad-fija-srcrtosc)
  - [2.4. Semáforos, mutex y herencia de prioridad (`src/sem.c`)](#24-semáforos-mutex-y-herencia-de-prioridad-srcsemc)
  - [2.5. Canal `pipe`, `rtos_select()` y ruta de escritura (`src/pipe.c`)](#25-canal-pipe-rtos_select-y-ruta-de-escritura-srcpipec)
  - [2.6. Bus MIL-STD-1553 y supervisión *watchdog* (`src/bus1553.c`, `src/flight_sw.c`)](#26-bus-mil-std-1553-y-supervisión-watchdog-srcbus1553c-srcflight_swc)
- [3. Arquitectura de tareas y parámetros temporales](#3-arquitectura-de-tareas-y-parámetros-temporales)
- [4. Los 4 escenarios experimentales (S0 → S1 → S2 → S3)](#4-los-4-escenarios-experimentales-s0--s1--s2--s3)
  - [4.1. Cronología exacta de la colisión en el trabajo 4 (S1 vs S2)](#41-cronología-exacta-de-la-colisión-en-el-trabajo-4-s1-vs-s2)
- [5. Métricas por trabajo, modelo analítico y experimentos](#5-métricas-por-trabajo-modelo-analítico-y-experimentos)
  - [5.1. Métricas por trabajo ($W_i, L_i, R_i$) y censura](#51-métricas-por-trabajo-w_i-l_i-r_i-y-censura)
  - [5.2. Ecuación analítica de punto fijo](#52-ecuación-analítica-de-punto-fijo)
  - [5.3. Barrido de carga, frontera (79,899 vs 79,900 ms), sensibilidad y robustez](#53-barrido-de-carga-frontera-79899-vs-79900-ms-sensibilidad-y-robustez)
- [6. Capturas y análisis del visualizador interactivo](#6-capturas-y-análisis-del-visualizador-interactivo)
- [7. Cómo compilar, ejecutar y ver los resultados ordenados](#7-cómo-compilar-ejecutar-y-ver-los-resultados-ordenados)
- [8. Batería de pruebas, validación de trazas y mutaciones](#8-batería-de-pruebas-validación-de-trazas-y-mutaciones)
- [9. Explicación archivo por archivo del repositorio](#9-explicación-archivo-por-archivo-del-repositorio)
- [10. Límites del modelo](#10-límites-del-modelo)

---

## 1. ¿Qué problema reproduce la simulación?

El software de vuelo del *lander* operaba sincronizado con un ciclo de bus **MIL-STD-1553 a 8 Hz (cada 125 ms)**. En cada ciclo:
1. La tarea planificadora del bus (`bc_sched`, prioridad muy alta) revisaba que la tarea de distribución de datos del ciclo anterior (`bc_dist`, prioridad alta) hubiera terminado.
2. Si `bc_dist` aún no había concluido al cumplirse los **125 ms**, `bc_sched` declaraba un incumplimiento de plazo estricto (`MISS`) y disparaba un reinicio por *watchdog* (`RESET`).

El problema nacía en la ruta de los datos meteorológicos hacia la tarea científica `asi_met` (prioridad baja):
- `asi_met` esperaba datos invocando `select()` sobre un `pipe`, cuya implementación interna tomaba un mutex (`select_mutex`) para registrar la espera.
- `bc_dist` publicaba datos con `pipeWrite()`, que solicitaba **ese mismo `select_mutex`** para notificar a las tareas en `select()`.
- Cuando `asi_met` era desalojada dentro de `select()` teniendo tomado `select_mutex`, y a continuación `bc_dist` pedía el mutex, `bc_dist` pasaba a estado **`BLOCKED`**.
- Mientras tanto, un conjunto de tareas de prioridad intermedia (`med_1`, `med_2`, `med_3`) desalojaba a `asi_met` (que seguía en **`READY`** con prioridad baja) y acaparaba la CPU sin usar siquiera el mutex.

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

## 2. Cómo funciona internamente el simulador RTOS

A diferencia de una simulación puramente abstracta de colas, `entornoRTOS` ejecuta **tareas reales en C con pilas independientes de 64 KiB** que se conmutan en ensamblador x86-64, gobernadas por un reloj virtual determinista.

### 2.1. Reloj virtual y avance de CPU (`cpu_work`)

- El tiempo no depende del reloj del sistema operativo anfitrión (`wall-clock`) ni usa `pthread` o señales asíncronas. Se representa con el entero `sim_time_us` (en microsegundos).
- Cuando una tarea consume procesador llamando a `cpu_work(us)`, el núcleo avanza `sim_time_us` en pequeños pasos de hasta **`experiment_step_us` (por defecto `50 µs`**, configurable a `10 µs` o `1 µs`).
- En cada paso de `cpu_work()`:
  1. Si el paso rebasaría el horizonte del experimento (`experiment_duration_us`), se recorta exactamente al borde del horizonte.
  2. Se despiertan las tareas cuyo temporizador (`wake_time_us`) haya vencido en ese instante (`wake_sleepers()`).
  3. Se toma una instantánea periódica para el visor si han transcurrido 10 ms (`trace_snapshot()`).
  4. Se consulta `pick_next()`: si alguna tarea en estado `TASK_READY` tiene **mayor prioridad efectiva** (menor número) que la tarea actual, la tarea en curso pasa a `TASK_READY` y cede inmediatamente la CPU (`rtos_schedule()`). Si la tarea desalojada es `asi_met`, se registra el evento `PREEMPT`.
- Cuando ninguna tarea está lista (`pick_next() == NULL`), el planificador salta directamente en el tiempo hasta el próximo evento programado (`advance_to_next_event()`).

### 2.2. Cambio de contexto real en ensamblador x86-64 (`src/switch.S`)

Cada tarea posee su propio bloque de control (`task_t`) y una pila privada de 64 KiB alineada a 16 bytes con un **canario de integridad** (`0x5A5A5A5A5A5A5A5A`) en la base:
- `task_stack_init()` construye en el tope de la pila un marco inicial con los 6 registros *callee-saved* de la ABI System V AMD64 (`r15`, `r14`, `r13`, `r12`, `rbx`, `rbp`) puestos a cero y la dirección de retorno apuntando a `task_trampoline()`.
- `rtos_switch(void **old_sp, void *new_sp)` en `src/switch.S` ejecuta 6 `pushq`, guarda `%rsp` en `*old_sp`, carga `new_sp` en `%rsp`, ejecuta 6 `popq` y finaliza con `ret`, saltando a la tarea destino exactamente donde había quedado suspendida.

### 2.3. Planificador expulsivo por prioridad fija (`src/rtos.c`)

- **Convención de prioridades (estilo VxWorks):** menor número significa **mayor prioridad** (`0` es la máxima, `99` es la tarea ociosa).
- `pick_next()` recorre `task_pool` y selecciona la tarea en estado `TASK_READY` con menor `effective_priority` (desempatando por menor `id` de creación).
- Toda conmutación emite en la traza estructurada el evento `SWITCH` con archivo, línea y función de origen.

### 2.4. Semáforos, mutex y herencia de prioridad (`src/sem.c`)

El módulo `src/sem.c` implementa dos tipos de sincronizadores:
1. **`SEM_TYPE_BINARY` (`bus_sem`):** sincroniza el inicio del ciclo 1553 entre `bc_sched` y `bc_dist`.
2. **`SEM_TYPE_MUTEX` (`select_mutex`):** exclusión mutua con propietario (`owner`), cola de espera (`waiters[]`) y bandera `pip` (`0` o `1`):
   - **Adquisición libre (`sem_take`):** asigna `sem->owner = cur`, `sem->count = 1` y emite `LOCK`.
   - **Bloqueo (`block_current`):** si otro posee el mutex, pone la tarea en `TASK_BLOCKED`, la agrega a `sem->waiters[]` y emite `WAIT`.
   - **Herencia de prioridad (`sem->pip == 1`, escenario S2):** inmediatamente después de bloquear a la tarea solicitante, `sem_take()` invoca `sem_update_priority(sem->owner)` y emite `INHERIT`. La función `sem_update_priority()` calcula el mínimo entre la `base_priority` del dueño y la `effective_priority` de todas las tareas que esperan en cualquier mutex poseído por él (elevando a `asi_met` de prioridad `7` a **`3`**).
   - **Liberación (`sem_give`):** emite `UNLOCK`, elige al bloqueado más prioritario (`highest_waiter()`), le transfiere directamente la propiedad del mutex (`sem->owner = next`), lo pasa a `TASK_READY` (`WAKE`) y recalcula las prioridades efectivas tanto del nuevo dueño como del antiguo (restaurando a `asi_met` de `3` a `7`). Si el nuevo dueño tiene mayor prioridad que quien libera, cede la CPU de inmediato.

### 2.5. Canal `pipe`, `rtos_select()` y ruta de escritura (`src/pipe.c`)

Modela el acoplamiento entre `asi_met` y `bc_dist` a través del mecanismo interno de `select()`:
- **`rtos_select()` (ejecutada por `asi_met`):** solicita el mutex (`sem_take`), permanece **`3 ms` (`SELECT_WCET_US`)** dentro de la sección crítica (`cpu_work(critical_us)`), verifica si hay datos en el buffer circular de 4096 bytes y libera el mutex (`sem_give`). Esos 3 ms representan la ventana vulnerable en la que `asi_met` puede ser desalojada mientras retiene el mutex.
- **`pipe_write_selected()` (ejecutada por `bc_dist`):** registra el evento `DIST_REQ` (instante $q_i$), solicita el mutex (`sem_take`), al obtenerlo registra `DIST_GOT` (instante $a_i$), consume **`3 ms` (`PIPE_NOTIFY_US`)** de notificación bajo el mutex, verifica que no haya ocurrido un reinicio en medio, registra `DIST_CS` (instante $u_i$), escribe los 64 bytes en el buffer y libera el mutex (`sem_give`).

### 2.6. Bus MIL-STD-1553 y supervisión *watchdog* (`src/bus1553.c`, `src/flight_sw.c`)

- **`bc_sched` (prioridad 1):** despierta exactamente cada **`125 ms` (`CYCLE_US`)**.
  1. Comprueba el flag `bc_dist_done` del trabajo anterior.
  2. Si `bc_dist_done == 0`, incrementa `flight_deadline_misses`, emite `MISS` e invoca `rtos_reset()`.
  3. A continuación pone `bc_dist_done = 0`, emite `DIST_REL` (instante de liberación $r_i$ del nuevo trabajo), llama a `bus1553_cycle()` (que incrementa `cycle_count`, hace `sem_give(bus_sem)` despertando a `bc_dist` y emite `BUS`) y ejecuta **`0,1 ms` (`BC_SCHED_WCET_US`)** de CPU.
- **Recuperación tras reinicio (`rtos_reset()`):**
  - Incrementa `reset_count`, llama a `sem_reset_all()` (que anula dueños y colas de espera y marca `lost_mutex = 1` en quien retenía un mutex), restaura todas las prioridades efectivas a su prioridad base y despierta a las tareas bloqueadas con `wake_reason = 2`.
  - Cuando el trabajo bloqueado de `bc_dist` despierta por `wake_reason == 2` (o detecta que cambió la generación `rtos_reset_count()`), aborta su ejecución emitiendo `DIST_ABORT` sin tocar `bc_dist_done`, evitando confundir un trabajo cancelado con el trabajo del ciclo siguiente.
  - Cuando `asi_met` termina más tarde su sección crítica e intenta liberar el mutex que el reset invalidó, `sem_give()` detecta `lost_mutex == 1`, lo limpia y emite el evento `UNWIND`.

---

## 3. Arquitectura de tareas y parámetros temporales

Todas las tareas se crean en `src/scenario.c` al iniciar cada escenario:

| Tarea | Prioridad base | Período / Fase inicial | Costo CPU (WCET) | Recurso utilizado | Rol en la simulación |
| :--- | :---: | :---: | :---: | :---: | :--- |
| `sim_stop` | `0` | Una vez en `2 s` (`--duration-us`) | — | — | Detiene el planificador exactamente al cumplirse el horizonte |
| `bc_sched` | `1` | Período `125 ms` (8 Hz) | `0,1 ms` (`100 µs`) | `bus_sem` | Controlador del ciclo 1553 y *watchdog* de plazos |
| `bc_dist` | `3` | Activada por `bus_sem` cada `125 ms` | `3 ms` bajo mutex + `2 ms` post | `bus_sem` y mutex de distribución | Distribuye datos del bus; trabajo medido ($i = 1 \dots 15$) |
| `med_1` | `4` | Período `20 ms`, fase `0 ms` | `3 ms` | Ninguno | Tarea intermedia periódica de comunicaciones/control |
| `med_2` | `5` | Período `25 ms`, fase `0 ms` | `4 ms` | Ninguno | Tarea intermedia periódica de telemetría |
| `med_3` | `6` | Período `500 ms`, fase `0 ms` | **`5 ms` (S0)** / **`150 ms` (S1–S3)** | Ninguno | Ráfaga intermedia de compresión/imágenes (`BURST`) |
| `asi_met` | `7` | Período `500 ms`, fase **`499 ms`** | `3 ms` dentro de `rtos_select()` | Mutex de `select()` | Tarea científica/meteorológica de baja prioridad |
| `t_exec` | `99` | Duerme `1 s` en bucle | — | Ninguno | Tarea ociosa (*idle*) del sistema |

> La utilización periódica de las tareas intermedias frecuentes `med_1` y `med_2` es $\frac{3}{20} + \frac{4}{25} = 0{,}31$ (31 % de la CPU), lo que garantiza que cuando `med_3` (prioridad 6) inyecta su ráfaga de 150 ms en $t = 500\text{ ms}$, `med_1` y `med_2` sigan encadenándose y amplificando la espera de cualquier tarea de prioridad 7.

---

## 4. Los 4 escenarios experimentales (S0 → S1 → S2 → S3)

Los cuatro escenarios están definidos en `src/scenario.c` (`configs[]`) y se evalúan sobre un horizonte base de **2 segundos (15 trabajos de `bc_dist`)**:

| Orden | Escenario | Carga `med_3` | Herencia (`pip`) | Mutex (`shared`) | Trabajos a tiempo | Incumplimientos (`MISS`) | Reinicios (`RESET`) | Espera máx. por mutex ($W_{\max}$) | Respuesta máx. ($R_{\max}$) | Llamada completa (`max_block_ms`) |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **1.º** | **`S0`** *(Línea base)* | Baja (`5 ms`) | `0` (off) | `1` (`select_mutex`) | **15 / 15** | **0** | **0** | `14,0 ms` | `19,1 ms` | `17,000 ms` |
| **2.º** | **`S1`** *(Fallo)* | Alta (`150 ms`) | `0` (off) | `1` (`select_mutex`) | **12 / 15** | **3** | **3** | **`≥ 124,9 ms`** *(censurada)* | `5,1 ms` *(solo terminados)* | `125,000 ms` |
| **3.º** | **`S2`** *(Corrección PIP)* | Alta (`150 ms`) | **`1` (on)** | `1` (`select_mutex`) | **15 / 15** | **0** | **0** | **`2,0 ms`** | `7,1 ms` | `5,000 ms` |
| **4.º** | **`S3`** *(Control)* | Alta (`150 ms`) | `0` (off) | **`0` (separados)** | **15 / 15** | **0** | **0** | **`0,0 ms`** | `5,1 ms` | `3,000 ms` |

*Fuente de datos: [`resultados/escenarios.csv`](resultados/escenarios.csv) y [`resultados/trabajos.csv`](resultados/trabajos.csv).*

**Tres contrastes experimentales directos:**
1. **`S0` vs `S1` (efecto de la carga intermedia):** Ambos tienen el mismo mutex compartido sin herencia, pero con `med_3 = 5 ms` (`S0`) el bloqueo dura solo `14 ms` ($2\text{ ms resto de ASI/MET} + 3\text{ ms } \text{med\_1} + 4\text{ ms } \text{med\_2} + 5\text{ ms } \text{med\_3}$) y el trabajo termina en `19,1 ms` (muy por debajo de 125 ms). Al subir `med_3` a `150 ms` (`S1`), la cadena de interferencias supera el ciclo de 125 ms y provoca 3 reinicios (en los trabajos 4, 8 y 12).
2. **`S1` vs `S2` (efecto de la herencia de prioridad):** Con la misma carga alta de `150 ms` y el mismo mutex compartido, activar `pip = 1` en `S2` eleva a `asi_met` de prioridad 7 a 3 en cuanto `bc_dist` pide el mutex. `asi_met` completa los `2 ms` que le faltaban sin ser desalojada por `med_1..3`, reduce la espera de `≥ 124,9 ms` a **`2,0 ms`** y elimina los 3 reinicios.
3. **`S1` vs `S3` (efecto de la contención por recurso compartido):** En `S3` la carga sigue siendo alta (`150 ms`) y no hay herencia (`pip = 0`), pero `asi_met` usa `asi_select_mutex` y `bc_dist` usa `dist_select_mutex`. La espera cae a **`0,0 ms`** y hay **0 reinicios**, probando que la carga alta por sí sola no basta para causar el fallo si no existe contención sobre el mismo mutex.

### 4.1. Cronología exacta de la colisión en el trabajo 4 (S1 vs S2)

La primera colisión ocurre alrededor de $t = 500\text{ ms}$ (trabajo 4 de `bc_dist`):

| Instante (ms) | Evento en **`S1` (`PIP off`)** | Evento en **`S2` (`PIP on`)** |
| :---: | :--- | :--- |
| **`499,000`** | `asi_met` (prio 7) despierta y toma `select_mutex` (`LOCK`). Ejecuta `1 ms` de sus `3 ms` de sección crítica. | Idéntico: `asi_met` toma `select_mutex` y ejecuta `1 ms` (le restan `2 ms`). |
| **`500,000`** | `bc_sched` (prio 1) desaloja a `asi_met` (`PREEMPT`), libera el trabajo 4 (`DIST_REL 4`, `BUS cycle=4`) y consume `0,1 ms`. | Idéntico: `bc_sched` libera el trabajo 4 y consume `0,1 ms`. |
| **`500,100`** | `bc_dist` (prio 3) pide `select_mutex` (`DIST_REQ 4`) y se bloquea (`WAIT`). Como `pip=0`, `asi_met` conserva prio 7 y pasan a correr `med_1` (prio 4) y `med_2` (prio 5). | `bc_dist` pide `select_mutex` (`WAIT`) y **`asi_met` hereda prioridad 3 (`INHERIT`)**, ejecutándose por encima de `med_1..3`. |
| **`502,100`** | `med_1` sigue usando la CPU (`asi_met` sigue esperando en `READY`). | `asi_met` completa sus `2 ms` restantes, libera `select_mutex` (`UNLOCK`), baja a prio 7 y despierta a `bc_dist` (`WAKE`, `DIST_GOT 4`). |
| **`505,100`** | `med_2` está en CPU. | `bc_dist` termina sus `3 ms` bajo mutex (`DIST_CS 4`, `UNLOCK`). |
| **`507,100`** | `med_3` (prio 6) inicia su ráfaga de compresión de `150 ms` (`BURST`), intercalada con nuevas llegadas de `med_1` y `med_2`. | `bc_dist` completa sus `2 ms` finales (`DIST_DONE 4`, respuesta total **`7,1 ms`**). Recién ahora corren `med_1`, `med_2` y `med_3`. |
| **`625,000`** | `bc_sched` despierta para el ciclo 5, ve `bc_dist_done == 0`, declara **`MISS`** y dispara **`RESET`** (espera censurada a **`124,9 ms`**). `bc_dist` aborta el trabajo 4 (`DIST_ABORT 4`). | `bc_sched` ve `bc_dist_done == 1` y lanza normalmente el trabajo 5 sin fallos. |

El mismo patrón se repite en los múltiplos de 500 ms: trabajos **4** ($500 \to 625\text{ ms}$), **8** ($1000 \to 1125\text{ ms}$) y **12** ($1500 \to 1625\text{ ms}$).

---

## 5. Métricas por trabajo, modelo analítico y experimentos

### 5.1. Métricas por trabajo ($W_i, L_i, R_i$) y censura

Para cada trabajo $i$ de `bc_dist`, `tests/experimentos.py` extrae de la traza cinco marcas de tiempo en microsegundos:
- $r_i$ (`DIST_REL`): liberación del trabajo al inicio del ciclo.
- $q_i$ (`DIST_REQ`): instante en que `bc_dist` solicita el mutex ($r_i + 100\ \mu\text{s}$).
- $a_i$ (`DIST_GOT`): instante en que `bc_dist` adquiere el mutex.
- $u_i$ (`DIST_CS`): fin de los 3 ms de sección crítica bajo el mutex.
- $f_i$ (`DIST_DONE`): finalización completa del trabajo (tras los 2 ms posteriores).

Con ellas se calculan:

$$W_i = a_i - q_i \quad (\text{espera del mutex}), \qquad L_i = u_i - a_i \quad (\text{tramo crítico}), \qquad R_i = f_i - r_i \quad (\text{tiempo de respuesta})$$

- **Criterio de plazo estricto:** un trabajo cumple si y solo si registra $f_i < d_i = r_i + 125\,000\ \mu\text{s}$. En empate exacto en el reloj del modelo, `bc_sched` (prioridad 1) corre antes que `bc_dist` (prioridad 3).
- **Observación censurada:** si el *watchdog* salta en $d_i$ antes de que `bc_dist` adquiera el mutex ($a_i$ no existe), la espera real sin corte habría sido mayor; se reporta la cota inferior observada $W_i \ge d_i - q_i = 124{,}9\text{ ms}$ (`wait_lower_us = 124900`).
- **Trabajos al cierre del horizonte:** si el chequeo $d_i$ de un trabajo cae en o después de `experiment_duration_us`, se clasifica como `fuera_horizonte` sin imputarle un incumplimiento falso.

### 5.2. Ecuación analítica de punto fijo

Para el trabajo 4 liberado en $b = 500\text{ ms}$ en la configuración nominal sin herencia (`S1`), cuando `bc_dist` pide el mutex en $q = 500{,}1\text{ ms}$ a `asi_met` le restan $2\text{ ms}$ dentro de `rtos_select()`. La espera total $w$ (en ms) hasta que `asi_met` logra completar esos $2\text{ ms}$ frente a una ráfaga $m$ de `med_3` y las activaciones periódicas de `med_1` ($C_1=3, T_1=20$) y `med_2` ($C_2=4, T_2=25$) satisface la recurrencia de tiempo de respuesta:

$$N_1(w) = 1 + \left\lfloor \frac{w + 0{,}1}{20} \right\rfloor, \qquad N_2(w) = 1 + \left\lfloor \frac{w + 0{,}1}{25} \right\rfloor$$

$$w = 2 + m + 3\,N_1(w) + 4\,N_2(w)$$

Si no hubiese reinicio, el trabajo 4 terminaría en $R_4 = 0{,}1 + w + 3 + 2 = w + 5{,}1\text{ ms}$, por lo que cumple el plazo de 125 ms si y solo si $w < 119{,}9\text{ ms}$. Esta ecuación (implementada en `tests/experimentos.py` y `tests/analisis_bloqueo.py`) **predice con 0 µs de error** la espera medida en la simulación en todos los puntos no censurados.

### 5.3. Barrido de carga, frontera (79,899 vs 79,900 ms), sensibilidad y robustez

1. **Barrido de carga de `med_3` (`resultados/barrido_v2.csv`, 14 cargas × 2 modos = 28 corridas):**
   - Evalúa `med_3` en `5, 10, 20, 30, 50, 75, 79, 79.899, 79.900, 79.901, 80, 100, 125, 150 ms`.
   - **Transición exacta en `S1`:**
     - Con **`m = 79,899 ms`**: $w = 119{,}899\text{ ms}$, el trabajo 4 termina en $t = 624{,}999\text{ ms}$ ($R_4 = 124{,}999\text{ ms} < 125\text{ ms}$) → **0 incumplimientos**.
     - Con **`m = 79,900 ms`** (+1 µs): en $t = 620{,}000\text{ ms}$ se activa una nueva instancia de `med_1` ($3\text{ ms}$) justo antes de que `asi_met` libere el mutex; la espera salta de golpe a $w = 122{,}900\text{ ms}$, `bc_dist` adquiere el mutex en $t = 623{,}000\text{ ms}$, pero aún le faltan $5\text{ ms}$ de ejecución cuando salta el chequeo en $t = 625{,}000\text{ ms}$ → **3 incumplimientos**.
   - En **`S2` (`PIP on`)**, los 14 valores mantienen espera constante de **`2,0 ms`** y **0 incumplimientos**.
2. **Prueba del límite de empate (`resultados/limite_plazo.csv`):**
   - En `S2`, forzando la sección crítica de `asi_met` (`--select-us`) a `120899`, `120900` y `120901 µs`, el trabajo 4 termina en `624,999 ms` (**cumple**), `625,000 ms` (**incumple** por empate con el watchdog) y `625,001 ms` (**incumple**).
3. **Sensibilidad multiparamétrica (`resultados/sensibilidad.csv` y `resultados/resumen_sensibilidad.csv`):**
   - 122 corridas (61 pares `S1`/`S2` en 4 bloques: fase × carga, duración de sección crítica `select_us`, período de `med_1` y período de `med_2`), que corresponden a **52 configuraciones únicas por modo**.
   - Sin herencia (`S1`), **20 de las 52 configuraciones únicas** (26 de 61 corridas) presentan incumplimientos. Con herencia (`S2`), **0 de 52 configuraciones** fallan.
4. **Robustez de horizonte y paso (`resultados/robustez_horizonte.csv`, `robustez_sensibilidad.csv`, `robustez_paso.csv`):**
   - **Horizontes de 2, 4 y 8 segundos:** `15`, `31` y `63` trabajos liberados; `S1` registra `3`, `7` y `15` incumplimientos respectivamente, mientras `S0`, `S2` y `S3` mantienen `0` incumplimientos y las mismas marcas temporales en los trabajos comunes.
   - **104 pares de sensibilidad a 2 s vs 8 s:** ninguna de las 52 configuraciones cambia su condición de presencia/ausencia de fallos al cuadruplicar el horizonte.
   - **30 corridas de resolución de paso (`50`, `10` y `1 µs`):** en fases desplazadas fuera de la rejilla de 50 µs (`498999` y `499001 µs`), la espera varía hasta **`49 µs`** entre pasos, sin cambiar el desenlace de cumplimiento en ningún caso.

---

## 6. Capturas y análisis del visualizador interactivo

El visualizador web (`viewer/viewer.html`, copiado a `out/viewer.html` con `make view`) permite recorrer evento por evento los escenarios `S0`–`S3`, resaltando en simultáneo la línea de código C ejecutada, el ensamblador `src/switch.S`, el desensamblado `objdump` (`out/disasm.txt`), el estado y prioridad efectiva de las 8 tareas, la cola de los semáforos y los ciclos del bus 1553.

### Escenario S1 — Carga alta sin herencia de prioridad (`PIP off`)

![Visualizador en escenario S1 sin herencia de prioridad](resultados/viewer_s1.png)

- En **`t = 0.500100 s` (ciclo 4)**: `bc_dist` (prio 3) queda en **`BLOCKED`** esperando `select_mutex`, cuyo dueño es `asi_met` (prio 7, en estado **`READY`**). Sin herencia, `med_1` (prio 4) toma la CPU (**`RUNNING`**), iniciando la inversión no acotada que culmina en **3 reinicios por watchdog**.

### Escenario S2 — Carga alta con herencia de prioridad (`PIP on`)

![Visualizador en escenario S2 con herencia de prioridad](resultados/viewer_s2.png)

- En **`t = 0.500100 s` (ciclo 4)**: cuando `bc_dist` pide `select_mutex`, el evento **`INHERIT`** eleva la prioridad efectiva de `asi_met` de `7` a **`3` (`eff=3 (base 7)`)**. `asi_met` pasa inmediatamente a **`RUNNING`**, libera el mutex en `2 ms` y evita todos los reinicios.

---

## 7. Cómo compilar, ejecutar y ver los resultados ordenados

### Requisitos
- Linux x86-64
- `gcc` o `clang` con soporte C11, GNU `make`, `objdump` (`binutils`)
- Python 3 (solo biblioteca estándar)

### Compilación y ejecución ordenada por escenario (S0 → S1 → S2 → S3)

```bash
# Limpiar y compilar el simulador
make clean && make

# Ejecutar y mostrar los 4 escenarios ordenados por S0, S1, S2 y S3
./entornoRTOS --scenario all
```

Salida de `./entornoRTOS --scenario all`:

```text
=== [S0] S0 (Linea base: carga baja 5 ms, PIP off, mutex compartido) ===
scenario=S0 pip=0 shared=1
resets=0 deadline_misses=0 max_block_ms=17.000
OK
=== [S1] S1 (Fallo: carga alta 150 ms, PIP off, mutex compartido) ===
scenario=S1 pip=0 shared=1
resets=3 deadline_misses=3 max_block_ms=125.000
WATCHDOG: RESET
=== [S2] S2 (Correccion: carga alta 150 ms, PIP on, mutex compartido) ===
scenario=S2 pip=1 shared=1
resets=0 deadline_misses=0 max_block_ms=5.000
OK
=== [S3] S3 (Control: carga alta 150 ms, PIP off, mutex separados) ===
scenario=S3 pip=0 shared=0
resets=0 deadline_misses=0 max_block_ms=3.000
OK
```

### Batería de pruebas rápidas (`make test`)

```bash
make test
```

Salida esperada:

```text
./test_signatures
=== Resultados ordenados por escenario (S0 -> S1 -> S2 -> S3) ===
[S0 - Base carga baja, PIP off, mutex compartido]   S0: resets=0 max_block_ms=17.000 misses=0
[S1 - Fallo carga alta, PIP off, mutex compartido]  S1: resets=3 max_block_ms=125.000 misses=3
[S2 - Parche carga alta, PIP on, mutex compartido]  S2: resets=0 max_block_ms=5.000 misses=0
[S3 - Control carga alta, PIP off, mutex separados] S3: resets=0 max_block_ms=3.000 misses=0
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

### Visualizador web, evidencia del artículo y pruebas de robustez

```bash
# Generar trazas S0-S3, datos JS y preparar el visualizador en out/viewer.html
make view

# Regenerar toda la evidencia (test + trazas + validador + CSV + figuras LaTeX)
make evidence

# Ejecutar además todas las pruebas de robustez (horizontes 2/4/8 s y pasos 50/10/1 us)
make robustez
```

### Ejecución parametrizada por CLI

Todas las opciones numéricas reciben enteros positivos en **microsegundos** (hasta `60000000`):

```bash
./entornoRTOS --scenario s1 --no-viewer --med3-us 79900 --out /dev/stdout
```

| Opción CLI | Valor por defecto | Descripción |
| :--- | :---: | :--- |
| `--scenario s0\|s1\|s2\|s3\|all` | *(obligatorio)* | Ejecuta un escenario individual o los cuatro en orden `S0 → S1 → S2 → S3` |
| `--out <archivo>` | `/dev/null` | Ruta donde se escribe la traza de texto legible |
| `--no-viewer` | *(visor activo)* | Desactiva la escritura de `out/sX_data.js` (acelera barridos masivos) |
| `--duration-us <n>` | `2000000` (2 s) | Horizonte total de simulación en microsegundos |
| `--step-us <n>` | `50` (50 µs) | Paso máximo de consumo de CPU en `cpu_work()` |
| `--med3-us <n>` | `5000` (S0) / `150000` (S1–S3) | Costo de ejecución (WCET) de la ráfaga `med_3` |
| `--phase-us <n>` | `499000` (499 ms) | Fase del primer despertar de `asi_met` |
| `--select-us <n>` | `3000` (3 ms) | Duración de la sección crítica de `asi_met` bajo el mutex de `select()` |
| `--med1-period-us <n>` | `20000` (20 ms) | Período de activación de la tarea intermedia `med_1` |
| `--med2-period-us <n>` | `25000` (25 ms) | Período de activación de la tarea intermedia `med_2` |

---

## 8. Batería de pruebas, validación de trazas y mutaciones

1. **Pruebas unitarias y de regresión en C/Bash (`make test`):**
   - `tests/test_signatures.c`: exige las firmas exactas en `S0`, `S1`, `S2` y `S3` (`0/3/0/0` reinicios y `17/125/5/3 ms` de `max_block_ms`).
   - `tests/test_bus.c`: verifica que el bus 1553 complete exactamente 15 ciclos en 2 s.
   - `tests/test_context.c`: conmuta dos tareas 5 veces cada una con `src/switch.S` y verifica que ningún canario de pila (`0x5A5A5A5A5A5A5A5A`) haya sido alterado (`bad_stacks=0`).
   - `tests/test_determinism.sh`: ejecuta `S1` dos veces y comprueba igualdad byte a byte tanto en la traza `.txt` como en `_data.js`.
2. **Oráculo validador de trazas (`python3 tests/validate_traces.py`):**
   - Verifica en `S0`–`S3` que los timestamps sean monótonos, que `summary` coincida con el conteo real de eventos `RESET` y `MISS`, que `S1` contenga los 3 `WAIT`, 3 `MISS`, 3 `RESET` (en `625`, `1125` y `1625 ms`) y 3 `UNWIND`, que `S2` contenga los 3 `INHERIT` con prioridad efectiva `3` y posterior restauración a `7`, que `S3` use mutex separados, y que cada evento con archivo y línea apunte a una llamada `trace_event(...)` real dentro de los 18 archivos fuente embebidos.
3. **Pruebas de mutación (`./tests/mutation_test.sh`):**
   - Aplica **10 mutaciones controladas** (`M1`–`M10`) en copias temporales (encender PIP en S1, apagar PIP en S2, compartir mutex en S3, reducir `med_3`, quitar `rtos_reset()`, ignorar `sem->pip` en `sem_take()`, invertir `pick_next()`, congelar `cycle_count`, corromper `%rsp` en `switch.S` y falsear `summary_resets` en `trace.c`). Las **10/10 mutaciones** son detectadas por `make test` o `validate_traces.py`.

---

## 9. Explicación archivo por archivo del repositorio

Todos los archivos de `include/`, `src/` y `tests/test_*.c` están **comentados línea por línea** explicando qué hace cada instrucción y cómo interviene en `S0`, `S1`, `S2` y `S3`:

```text
entornoRTOS/
├── include/
│   ├── config.h          # Constantes globales (µs), prioridades implícitas y struct scenario_config_t (S0-S3)
│   ├── rtos.h            # Estados de tarea, TCB (task_t) y API del planificador y reloj virtual
│   ├── sem.h             # Estructura sem_t (mutex/binario, owner, waiters[], flag pip) y API de sincronización
│   ├── pipe.h            # Buffer circular de 4096 B, rtos_fd_set, rtos_select() y pipe_write_selected()
│   ├── bus1553.h         # Interfaz del ciclo MIL-STD-1553 a 8 Hz (125 ms)
│   ├── flight_sw.h       # Prototipos de las 7 tareas de vuelo (bc_sched, bc_dist, asi_met, med_1..3, t_exec)
│   ├── scenario.h        # Firma scenario_result_t y prototipos scenario_get() / scenario_run()
│   ├── trace.h           # API de trazas y macro trace_event() con captura de __FILE__, __LINE__, __func__
│   └── vxworks_like.h    # Wrappers inline con nombres estilo VxWorks (semMCreate, SEM_INVERSION_SAFE, etc.)
├── src/
│   ├── switch.S          # Cambio de contexto real en ensamblador x86-64 System V AMD64 (rtos_switch)
│   ├── rtos.c            # Planificador expulsivo (pick_next), reloj virtual, cpu_work(), pilas y rtos_reset()
│   ├── sem.c             # sem_take(), sem_give(), herencia de prioridad (sem_update_priority) y UNWIND post-reset
│   ├── pipe.c            # Implementación del pipe, rtos_select() y escritura instrumentada por trabajo (DIST_*)
│   ├── bus1553.c         # Semáforo binario bus_sem y contador de ciclos de 125 ms
│   ├── flight_sw.c       # Lógica periódica de bc_sched (watchdog), bc_dist, asi_met, med_1..3 y t_exec
│   ├── scenario.c        # Tabla configs[] que define S0, S1, S2 y S3, creación de mutex/tareas y ejecución
│   ├── trace.c           # Registro dinámico de eventos/snapshots y generador de out/sX_data.js para el visor
│   └── main.c            # CLI (--scenario s0|s1|s2|s3|all y overrides en µs) con salida ordenada S0 -> S3
├── tests/
│   ├── test_signatures.c # Verifica y muestra en orden S0 -> S1 -> S2 -> S3 las firmas exactas de calibración
│   ├── test_bus.c        # Verifica los 15 ciclos del bus 1553 en el horizonte base de 2 s
│   ├── test_context.c    # Verifica el cambio de contexto en switch.S y los canarios de pila
│   ├── test_determinism.sh # Comprueba que dos corridas de S1 produzcan archivos byte a byte idénticos
│   ├── validate_traces.py  # Oráculo en Python que audita trazas, eventos, prioridades heredadas y fuentes
│   ├── experimentos.py   # Extrae métricas por trabajo (W_i, L_i, R_i) y genera los 5 CSV principales
│   ├── resumen_sensibilidad.py # Consolida las 61 corridas por modo en 52 configuraciones únicas
│   ├── robustez.py       # Ejecuta contrastes de horizonte (2/4/8 s) y resolución de paso (50/10/1 µs)
│   ├── figuras.py        # Genera las tablas y gráficos TikZ/PGFPlots para el artículo IEEE en LaTeX
│   ├── analisis_bloqueo.py # Punto fijo analítico e histórico de la recurrencia de tiempo de respuesta
│   └── mutation_test.sh  # Suite de 10 mutaciones controladas en copias temporales
├── viewer/
│   └── viewer.html       # Visualizador web interactivo C + ASM + desensamblado + estados + línea de tiempo
├── resultados/           # CSV experimentales, logs de validación, hashes SHA-256, diffs de mutación y capturas
├── out/                  # Trazas generadas (s0..s3*.txt), desensamblado (disasm.txt) y datos del visor
├── ritmi.md              # Resumen ejecutivo del proyecto y su conexión con el artículo de investigación IEEE
└── Makefile              # Objetivos: all, test, all-scenarios, view, evidence, robustez, clean
```

---

## 10. Límites del modelo

- **Fidelidad causal, no emulación de binario:** El simulador reproduce la relación de orden entre prioridades, el bloqueo sobre el mutex compartido de `select()` y la interferencia de tareas medias descritos por Glenn E. Reeves (1997, 1999), usando números de prioridad (`1, 3, 4–6, 7`), fases y duraciones sintéticas declaradas.
- **Abstracción del bus y del reinicio:** El tráfico del bus 1553 se modela como una activación periódica cada `125 ms`. Cuando el *watchdog* dispara `rtos_reset()`, invalida el mutex, libera a las tareas bloqueadas y cancela el trabajo de distribución en curso (`DIST_ABORT`) conservando las pilas y el calendario periódico para observar los ciclos siguientes.
- **Herencia directa sobre un mutex:** `sem_update_priority()` modela herencia directa sobre los mutex poseídos por una tarea, suficiente para el grafo de un recurso compartido del caso (sin cadenas transitivas multinivel).
- **Resolución y horizonte:** El paso por defecto es `50 µs` y el horizonte base es `2 s` (extendido hasta `8 s` y `1 µs` en `make robustez`). Una simulación de horizonte finito verifica de forma exacta las trazas observadas, pero no sustituye una prueba formal de planificabilidad sobre un horizonte infinito.
