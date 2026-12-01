# RITMI — entornoRTOS: simulación determinista del fallo de Mars Pathfinder

> Fecha: 2026-11-30
> Directorio local: `entornoRTOS/`
> Repositorio remoto: `git@github.com:ZapanaDiego/entornoRTOS.git` (rama `main`)
> Estado: sin cambios de lógica pendientes; última revisión cerrada 2026-11-17 (`make clean robustez PASS`)

## 1. Qué se está haciendo

Reconstrucción académica determinista de un núcleo de tiempo real (RTOS) con
planificación por prioridad fija en **C11 + ensamblador x86-64**, para el trabajo
final de Sistemas Operativos (Universidad La Salle, Arequipa).

Se reproduce el mecanismo causal de la **inversión de prioridades no acotada** del
ordenador de vuelo del *lander* Mars Pathfinder (julio 1997, VxWorks):

- Ciclo de bus **MIL-STD-1553 a 8 Hz (125 ms)**. En cada ciclo `bc_dist` debe
  terminar antes del siguiente chequeo de `bc_sched` (watchdog).
- `ASI/MET` (prio baja 7) toma el `select_mutex` y es desalojada por tareas
  medias `med_1..med_3` (prios 4–6). `bc_dist` (prio 3) queda bloqueada sin que
  `ASI/MET` pueda avanzar para liberarlo. A los 125 ms el watchdog reinicia.
- Contrafactual con **herencia de prioridad (PIP)**: `ASI/MET` hereda prio 3,
  libera en 2 ms y se eliminan los reinicios.
- Control con **mutex separados**: demuestra que la causa es el recurso
  compartido, no solo la carga.

Prioridades (menor número = mayor prioridad, convención VxWorks):

| Tarea | Prio | Rol |
| :--- | :---: | :--- |
| `bc_sched` | 1 | planificador bus 1553 + watchdog cada 125 ms |
| `bc_dist` | 3 | distribuye datos vía `pipeWrite()` (`select_mutex`) |
| `med_1/2/3` | 4–6 | carga intermedia de CPU |
| `asi_met` | 7 | tarea científica, `select()` sobre el mismo mutex |

### 1.1 Escenarios y resultado vigente (horizonte base 2 s, 15 trabajos)

Fuente: `resultados/escenarios.csv`, `resultados/trabajos.csv`.

| Esc. | Configuración | A tiempo | Incumpl./reinicios | Espera máx. mutex |
| :---: | :--- | :---: | :---: | :---: |
| S0 | carga baja, PIP off, mutex compartido | 15/15 | 0 | 14 ms |
| S1 | carga alta, PIP off (fallo) | 12/15 | 3 | ≥124,9 ms (censurada por watchdog) |
| S2 | carga alta, PIP on (parche) | 15/15 | 0 | 2,0 ms |
| S3 | carga alta, PIP off, mutex separados (control) | 15/15 | 0 | 0 ms |

Hallazgos de robustez (2026-11-17, verificados en extracción limpia del ZIP):

- Horizonte y paso configurables: `--duration-us` (defecto 2000000), `--step-us`
  (defecto 50). Cortes exactos, marca `fuera_horizonte`, registro dinámico
  (traza de 8 s = 2509 eventos, supera el límite previo de 2048).
- Barrido `med_3` (14 cargas, 2 protocolos): transición S1 entre
  **79,899 y 79,900 ms**. Cálculo analítico de punto fijo
  (`tests/analisis_bloqueo.py`) reproduce el barrido sin censura.
- Sensibilidad: 122 corridas; 26/61 con incumplimientos sin herencia
  (20/52 configuraciones únicas), **0/61 con herencia**. 104 pares 2 s vs 8 s
  sin cambio de desenlace. 30 corridas de paso (50/10/1 µs): diferencias de
  espera hasta 49 µs en fases desplazadas, sin cambiar ningún desenlace.
- Validación: `make test` PASS (firmas, bus 15 ciclos, contexto, determinismo
  byte a byte); `validate_traces.py` PASS S0–S3; 10/10 mutaciones detectadas
  (`tests/mutation_test.sh`); GCC vs Clang idénticos; UBSan sin errores;
  cobertura 89,09%.

### 1.2 Cómo reproducir (desde `entornoRTOS/`)

```bash
make clean && make
make test          # firmas S0–S3, bus, contexto, determinismo
make view          # 4 escenarios + out/viewer.html
make evidence      # test + trazas + validación + CSV + fragmentos LaTeX
make robustez      # evidence + horizontes 2/4/8 s y pasos 50/10/1 µs
./entornoRTOS --scenario s1 --no-viewer --med3-us 79900 --out /dev/stdout
```

Documentación del proyecto: `README.md` (uso y límites),
`resultados/README.md` (reporte S0–S3 + robustez), `AGENTS.md` (contrato local,
bitácora y checklist).

## 2. Conexión con el documento de investigación

El documento activo está en el repositorio hermano:

```text
../investigacion/
  main.tex          # artículo IEEE dos columnas (edición 2026-11-24: 11 pág. totales, 7983 palabras texto)
  references.bib
  main.pdf
  docs/rtos/        # tablas y datos de figuras generados automáticamente
  slides/, simulacion3D/, fuentes/, docs/mejora/
```

- **Artículo:** *Análisis técnico de sistemas operativos en tiempo real:
  inversión y herencia de prioridad en el módulo Mars Pathfinder*
  (Diego Zapana, Heydy Castillo, Angelica Huaman, Grecia Mamani — curso SO,
  Mg. Maribel Molina Barriga).
- **Tesis del artículo:** el fallo no fue error del planificador sino inversión
  no acotada habilitada por el mutex de `select()` sin herencia + carga media
  mayor a la prevista; el watchdog lo convirtió en reinicio; activar herencia
  lo acotó.
- **Base empírica del artículo = este directorio.** El motor viejo `sim/` está
  archivado; `investigacion/AGENTS.md §3.8` declara `entornoRTOS/` (S0–S3) como
  base empírica vigente.

### 2.1 Preguntas de investigación → experimentos

| RQ (en `main.tex` y `investigacion/AGENTS.md §3.4`) | Evidencia en `entornoRTOS/` |
| :--- | :--- |
| RQ1. Causa raíz y condiciones | S0 vs S1 (misma config, distinta carga) + S1 vs S3 (misma carga, sin recurso compartido). S3 con 0 ms prueba que se requiere el mutex compartido. Fuentes primarias: Reeves 1997/1999 en `investigacion/fuentes/` |
| RQ2. Manifestación temporal y watchdog | Traza S1: `WAIT → MISS → RESET → UNWIND` en 625/1125/1625 ms; 3 esperas censuradas a 124,9 ms; métricas por trabajo `W_i, L_i, R_i` |
| RQ3. Corrección y por qué funciona | S1 vs S2 (misma carga, PIP off/on): 124,9 ms → 2 ms, 3 → 0 reinicios. Evento `INHERIT` prio 7→3 en 500,1/1000,1/1500,1 ms |

### 2.2 Flujo de datos artículo ↔ simulador

```text
entornoRTOS/
  src/*.c + src/switch.S
    │  make evidence
    ▼
  out/s0..s3*.txt (trazas) + out/disasm.txt
    │  tests/experimentos.py, resumen_sensibilidad.py, robustez.py, figuras.py
    ▼
  resultados/{trabajos,escenarios,barrido_v2,sensibilidad,limite_plazo,
              robustez_horizonte,robustez_sensibilidad,robustez_paso}.csv
    │  tests/figuras.py genera fragmentos
    ▼
investigacion/docs/rtos/{escenarios,secuencia,fases,parametros,frontera,cpu,s1,s2,literatura}.tex
    │  \input{} en main.tex Tablas I–V + Figs. CPU y barrido
    ▼
investigacion/main.pdf (compila con ./build.sh: pdfLaTeX + BibTeX + PGFPlots)
```

- Tabla de mapeo documentado ↔ modelo: `main.tex` Tabla I (`tab:mapeo`).
- Tabla de 15 trabajos por escenario: `main.tex` Tabla II desde
  `docs/rtos/escenarios` (generado por este repo).
- Secuencia del trabajo 4 (S1 vs S2): Tabla III desde `docs/rtos/secuencia`.
- Fases/parámetros/frontera: Tablas IV–VI desde sensibilidad y robustez.
- Figuras: uso de CPU 499–512 ms (desde eventos `SWITCH`) y barrido
  `med_3` 5–150 ms (medición vs punto fijo vs censura).
- Método (`main.tex` §III): describe scheduler, `cpu_work()` en pasos ≤50 µs,
  herencia directa, métricas `W_i=a_i−q_i, L_i=u_i−a_i, R_i=f_i−r_i`, regla de
  empate (watchdog antes que fin) y horizonte `[0,2000)` ms con 15 trabajos.
- Apéndice de reproducción: `make -C entornoRTOS evidence` + `./build.sh`.

### 2.3 Límites compartidos (deben citarse igual en ambos lados)

Modelo determinista, no VxWorks ni telemetría; tiempos sintéticos calibrados
(Reeves); bus abstraído a señal 125 ms; reset invalida mutex y cancela trabajo
conservando contextos/calendario; herencia directa sin cadena transitiva;
observación finita hasta 8 s (no prueba de planificabilidad ilimitada).

## 3. Estado del repositorio

- Rama `main`, remoto `origin = git@github.com:ZapanaDiego/entornoRTOS.git`
  (SSH verificado: `Hi ZapanaDiego!`).
- Primer push incluye código, `include/`, `src/`, `tests/`, `viewer/`,
  `resultados/*.csv`, `out/*.txt`, `Makefile`, `README.md`, `AGENTS.md` y este
  `ritmi.md`. Excluidos por `.gitignore`: binarios (`entornoRTOS`,
  `test_*`, `*.o`) y generados del visor
  (`out/disasm.txt`, `out/*_data.js`, `out/viewer.html`).
- Próximo hito (lado investigación): revisión final del equipo, ensayo
  cronometrado y entrega oficial 29/11/2026; exposiciones 30/11, 01/12, 07/12.
  No quedan pruebas locales pendientes del plan 2026-11-17.
