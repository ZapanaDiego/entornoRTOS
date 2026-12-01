#!/usr/bin/env bash
# Barrido del WCET de med_3 (carga alta) en S1 y S2.
# Trabaja en una copia temporal: el árbol canónico no se modifica.
# Uso: tests/barrido_med3.sh [valores_en_ms...]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${TMPDIR:-/tmp}/opencode/entornoRTOS-barrido"
OUT="$ROOT/resultados/barrido_med3.csv"
VALUES="${*:-5 10 20 30 50 75 79 80 100 125 150}"

rm -rf "$WORK"
mkdir -p "$WORK"
cp -a "$ROOT/." "$WORK/"

printf 'med3_ms,s1_resets,s1_max_block_ms,s1_misses,s2_resets,s2_max_block_ms,s2_misses\n' > "$OUT"

summary() {
    "$WORK/entornoRTOS" --scenario "$1" --out /dev/null | sed -n '2p'
}

for m in $VALUES; do
    ( cd "$WORK" \
      && sed -i "s/#define MED3_WCET_HIGH_US .*/#define MED3_WCET_HIGH_US $((m * 1000))ULL/" include/config.h \
      && make -s clean >/dev/null \
      && make -s >/dev/null )
    s1="$(summary s1)"
    s2="$(summary s2)"
    parse() { echo "$1" | sed -E 's/.*resets=([0-9]+) deadline_misses=([0-9]+) max_block_ms=([0-9.]+).*/\1,\3,\2/'; }
    printf '%s,%s,%s\n' "$m" "$(parse "$s1")" "$(parse "$s2")" >> "$OUT"
    echo "med_3=${m} ms: S1 [$(parse "$s1")] S2 [$(parse "$s2")]"
done
echo "Escrito: $OUT"
