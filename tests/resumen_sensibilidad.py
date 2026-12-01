#!/usr/bin/env python3
"""Cuenta corridas y configuraciones únicas sin eliminar observaciones."""
import csv
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PARAMETERS = ('phase_us', 'med3_us', 'select_us', 'med1_period_us', 'med2_period_us')

def summarize(rows):
    result = []
    for scenario in sorted({r['scenario'] for r in rows}):
        runs = [r for r in rows if r['scenario'] == scenario]
        unique = {}
        for row in runs:
            key = tuple(int(row[k]) for k in PARAMETERS)
            if key in unique:
                for field in ('misses', 'completed', 'max_wait_us', 'wait_lower_us', 'max_response_us'):
                    if row[field] != unique[key][field]:
                        raise ValueError(f'Repetición inconsistente: {scenario}, {key}, {field}')
            unique[key] = row
        result.append(dict(scenario=scenario, corridas=len(runs),
                           configuraciones=len(unique),
                           corridas_con_fallo=sum(int(r['misses']) > 0 for r in runs),
                           configuraciones_con_fallo=sum(int(r['misses']) > 0 for r in unique.values())))
    return result

if __name__ == '__main__':
    with (ROOT / 'resultados/sensibilidad.csv').open(newline='') as f:
        result = summarize(list(csv.DictReader(f)))
    with (ROOT / 'resultados/resumen_sensibilidad.csv').open('w', newline='') as f:
        writer = csv.DictWriter(f, fieldnames=result[0].keys())
        writer.writeheader()
        writer.writerows(result)
    for row in result:
        print(row)
