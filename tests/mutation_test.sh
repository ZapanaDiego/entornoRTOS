#!/usr/bin/env bash
# Mutaciones controladas para comprobar que la suite detecta fallos reales.
#
# Cada mutación se aplica en una COPIA en /tmp/opencode; el árbol canónico no
# se modifica. Una mutación "capturada" es la que hace fallar make test o el
# validador de trazas.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/entornoRTOS-mutaciones.XXXXXX")"
trap 'rm -rf -- "$WORK"' EXIT
RESULTS="$ROOT/resultados/mutaciones"
LOGS="$ROOT/resultados/logs"
CSV="$RESULTS/mutaciones.csv"

mkdir -p "$WORK" "$RESULTS" "$LOGS"
printf 'id,descripcion,archivo,build,test,scenarios,validate,caught,nota\n' > "$CSV"

mut_m1() {
    perl -0pi -e 's/(\{ SCENARIO_S1, "S1", )0(, 1, MED3_WCET_HIGH_US,)/${1}1${2}/' "$1/src/scenario.c"
}

mut_m2() {
    perl -0pi -e 's/(\{ SCENARIO_S2, "S2", )1(, 1, MED3_WCET_HIGH_US,)/${1}0${2}/' "$1/src/scenario.c"
}

mut_m3() {
    perl -0pi -e 's/(\{ SCENARIO_S3, "S3", 0, )0(, MED3_WCET_HIGH_US,)/${1}1${2}/' "$1/src/scenario.c"
}

mut_m4() {
    perl -0pi -e 's/#define MED3_WCET_HIGH_US 150000ULL/#define MED3_WCET_HIGH_US 5000ULL/' "$1/include/config.h"
}

mut_m5() {
    perl -0pi -e 's/^[ \t]*rtos_reset\(\);\n//m' "$1/src/flight_sw.c"
}

mut_m6() {
    perl -0pi -e 's/if \(sem->pip\) \{\n        sem_update_priority\(sem->owner\);/if (0) {\n        sem_update_priority(sem->owner);/' "$1/src/sem.c"
}

mut_m7() {
    perl -0pi -e 's/t->effective_priority < best->effective_priority/t->effective_priority > best->effective_priority/' "$1/src/rtos.c"
}

mut_m8() {
    perl -0pi -e 's/cycle_count\+\+;/cycle_count += 0;/' "$1/src/bus1553.c"
}

mut_m9() {
    perl -0pi -e 's/    popq %rbp\n    ret/    popq %rbp\n    addq \$8, %rsp\n    ret/' "$1/src/switch.S"
}

mut_m10() {
    perl -0pi -e 's/summary_resets = resets;/summary_resets = 0;/' "$1/src/trace.c"
}

run_mutation() {
    local id="$1"
    local desc="$2"
    local file="$3"
    local mutator="$4"
    local dir="$WORK/$id"
    local build test scenarios validate caught note

    rm -rf "$dir"
    cp -a "$ROOT" "$dir"
    "$mutator" "$dir"

    if diff -u "$ROOT/$file" "$dir/$file" > "$RESULTS/$id.diff"; then
        printf '%s,%s,%s,,,,,0,mutación no aplicada\n' "$id" "$desc" "$file" >> "$CSV"
        return
    fi

    ( cd "$dir" && make clean >/dev/null 2>&1 && timeout 60 make > "$LOGS/mut_${id}_build.log" 2>&1 )
    build=$?
    if [ "$build" -ne 0 ]; then
        printf '%s,%s,%s,%s,,,%s,1,fallo de build\n' \
            "$id" "$desc" "$file" "$build" "" >> "$CSV"
        echo "$id: BUILD_FAIL"
        return
    fi

    ( cd "$dir" && timeout 60 make test > "$LOGS/mut_${id}_test.log" 2>&1 )
    test=$?
    ( cd "$dir" && timeout 60 make all-scenarios > "$LOGS/mut_${id}_scenarios.log" 2>&1 )
    scenarios=$?
    ( cd "$dir" && timeout 60 python3 tests/validate_traces.py > "$LOGS/mut_${id}_validate.log" 2>&1 )
    validate=$?

    caught=0
    note=""
    if [ "$test" -ne 0 ]; then
        caught=1
        note="make test"
    elif [ "$validate" -ne 0 ]; then
        caught=1
        note="validador de trazas"
    elif [ "$scenarios" -ne 0 ]; then
        caught=1
        note="all-scenarios"
    fi

    printf '%s,%s,%s,%s,%s,%s,%s,%s,%s\n' \
        "$id" "$desc" "$file" "$build" "$test" "$scenarios" "$validate" "$caught" "$note" >> "$CSV"
    echo "$id: caught=$caught test=$test validate=$validate"
}

run_mutation M1 "S1 con PIP encendido" "src/scenario.c" mut_m1
run_mutation M2 "S2 con PIP apagado" "src/scenario.c" mut_m2
run_mutation M3 "S3 con mutex compartido" "src/scenario.c" mut_m3
run_mutation M4 "med_3 alta reducida a 5 ms" "include/config.h" mut_m4
run_mutation M5 "watchdog sin rtos_reset" "src/flight_sw.c" mut_m5
run_mutation M6 "sem_take ignora PIP" "src/sem.c" mut_m6
run_mutation M7 "pick_next invertido" "src/rtos.c" mut_m7
run_mutation M8 "cycle_count no incrementa" "src/bus1553.c" mut_m8
run_mutation M9 "switch.S corrompe el retorno" "src/switch.S" mut_m9
run_mutation M10 "trace_summary falsea resets" "src/trace.c" mut_m10

echo
column -s, -t < "$CSV" 2>/dev/null || cat "$CSV"
if ! awk -F, 'NR > 1 && $8 != 1 { failed = 1 } END { exit (failed || NR != 11) }' "$CSV"; then
    echo "MUTACIONES: FAIL (alguna no fue detectada)"
    exit 1
fi
echo "MUTACIONES: PASS (todas detectadas)"
