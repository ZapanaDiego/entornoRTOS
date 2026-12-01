#!/usr/bin/env python3
"""Cálculo analítico del bloqueo de bc_dist en S1 y S2 (sin herencia de prioridad).

Tras la expropiación de ASI/MET a 500,0 ms, bc_dist llega a 500,1 ms. Su espera
w es el punto fijo de:

    w = C_asi + m + C_med1 * n1(500,1 + w) + C_med2 * n2(500,1 + w)

donde m es el WCET de med_3 y n_i(t) cuenta las liberaciones de med_i en
[500,0 ms, t). El bloqueo medido es w + 3 ms (sección crítica de select()).
bc_dist termina la distribución a 500,1 + w + 3 + 2 ms; si ese instante supera
los 625,0 ms, el watchdog reinicia. Todo en microsegundos enteros.

Uso:
    python3 tests/analisis_bloqueo.py [--out resultados/analitico_med3.csv]
"""

import argparse
import csv
import sys
from pathlib import Path

INICIO_BC_DIST = 500_100
ASI_RESTANTE = 2_000
SELECT_CS = 3_000
BC_DIST_TRABAJO = 2_000
MED1 = (20_000, 3_000)
MED2 = (25_000, 4_000)
ORIGEN = 500_000
CHECK = 625_000
DIVERGE = 10_000_000


def liberaciones(periodo, hasta):
    k = 0
    while ORIGEN + k * periodo < hasta:
        k += 1
    return k


def espera(m_us):
    w = ASI_RESTANTE + m_us + MED1[1] + MED2[1]
    while True:
        fin = INICIO_BC_DIST + w
        nuevo = (ASI_RESTANTE + m_us
                 + MED1[1] * liberaciones(MED1[0], fin)
                 + MED2[1] * liberaciones(MED2[0], fin))
        if nuevo == w:
            return w
        if nuevo > DIVERGE:
            return None
        w = nuevo


def predecir(m_ms):
    w = espera(m_ms * 1000)
    if w is None:
        return None, True
    fin_ciclo = INICIO_BC_DIST + w + SELECT_CS + BC_DIST_TRABAJO
    return (w + SELECT_CS) / 1000, fin_ciclo > CHECK


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=None)
    parser.add_argument("--values", nargs="*", type=int,
                        default=[5, 10, 20, 30, 50, 75, 79, 80, 100, 125, 150])
    args = parser.parse_args()

    filas = []
    for m in args.values:
        bloqueo, reinicio = predecir(m)
        filas.append((m, bloqueo, reinicio))
        if bloqueo is None:
            print(f"med_3={m} ms: divergente -> reinicio")
        else:
            estado = "reinicio" if reinicio else "sin reinicio"
            print(f"med_3={m} ms: bloqueo={bloqueo:.1f} ms, {estado}")

    if args.out:
        destino = Path(args.out)
        destino.parent.mkdir(parents=True, exist_ok=True)
        with destino.open("w", newline="") as f:
            f.write("med3_ms,bloqueo_analitico_ms,reinicio_predicho\n")
            for m, bloqueo, reinicio in filas:
                valor = "" if bloqueo is None else f"{bloqueo:.3f}"
                f.write(f"{m},{valor},{int(reinicio)}\n")
        print(f"Escrito: {destino}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
