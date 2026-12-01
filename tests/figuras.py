#!/usr/bin/env python3
"""Generate LaTeX fragments used by main.tex from the final CSV files."""

import csv
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT.parent / "docs"


def read(name):
    with (ROOT / "resultados" / name).open(newline="") as f:
        return list(csv.DictReader(f))


def ms(us):
    if not us:
        return "--"
    return f"{int(us) / 1000:.3f}".rstrip("0").rstrip(".").replace(".", ",")


def latex_row(items):
    return " & ".join(items) + r" \\" + "\n"


def main():
    docs = DOCS / "rtos"
    docs.mkdir(parents=True, exist_ok=True)
    scenarios = read("escenarios.csv")
    baseline = []
    for r in scenarios:
        wait = (r"$\geq$" + ms(r["wait_lower_us"]) + r"$^{a}$"
                if r["wait_lower_us"] else ms(r["max_wait_us"]))
        baseline.append(latex_row([r["scenario"], r["completed"], r["misses"],
                                   wait, ms(r["max_response_us"])]))
    (docs / "escenarios.tex").write_text("".join(baseline) + r"\bottomrule" + "\n", encoding="utf-8")

    sweep = read("barrido_v2.csv")
    for scenario in ("S1", "S2"):
        series = ["carga,espera,cota,prediccion\n"]
        for r in sweep:
            if r["scenario"] != scenario:
                continue
            values = [r[key] for key in ("med3_us", "job4_wait_us", "wait_lower_us",
                                         "predicted_window_wait_us")]
            series.append(",".join(f"{int(v)/1000:g}" if v else "nan"
                                   for v in values) + "\n")
        (docs / (scenario.lower() + ".csv")).write_text("".join(series), encoding="utf-8")

    boundary = []
    for r in sweep:
        if r["scenario"] == "S1" and int(r["med3_us"]) in (79899,79900,79901):
            boundary.append(latex_row([r["med3_us"],r["job4_wait_us"],
                                      str(500000+int(r["job4_response_us"])) if r["job4_response_us"] else "---",
                                      "cumple" if int(r["misses"]) == 0 else "incumple"]))
    (docs / "frontera.tex").write_text("".join(boundary) + r"\bottomrule" + "\n", encoding="utf-8")

    cases = read("sensibilidad.csv")
    phases = sorted({int(r["phase_us"]) for r in cases if r["group"] == "fase_carga"})
    grid = []
    for p in phases:
        samples = [r for r in cases if r["scenario"] == "S1"
                   and r["group"] == "fase_carga" and int(r["phase_us"]) == p]
        grid.append(latex_row([ms(str(p))] + [r["misses"] for r in samples]))
    (docs / "fases.tex").write_text("".join(grid) + r"\bottomrule" + "\n", encoding="utf-8")

    params = []
    for group, key, label in (("seccion", "select_us", r"$C_A$"),
                              ("periodo_med1", "med1_period_us", r"$T_1$"),
                              ("periodo_med2", "med2_period_us", r"$T_2$")):
        rows = [r for r in cases if r["group"] == group and r["scenario"] == "S1"]
        for value in sorted({int(r[key]) for r in rows}):
            samples = [r for r in rows if int(r[key]) == value]
            params.append(latex_row([label, ms(str(value))] + [r["misses"] for r in samples]))
    (docs / "parametros.tex").write_text("".join(params) + r"\bottomrule" + "\n", encoding="utf-8")

    timeline = []
    jobs = {(r["scenario"], r["job"]): r for r in read("trabajos.csv")}
    for event, key in (("Liberación", "release_us"), ("Solicitud", "request_us"),
                       ("Adquisición", "acquired_us"), ("Fin de sección", "critical_end_us"),
                       ("Fin del trabajo", "done_us"), ("Límite", "deadline_us")):
        timeline.append(latex_row([event] + [ms(jobs[s, "4"][key]) for s in ("S1", "S2")]))
    (docs / "secuencia.tex").write_text("".join(timeline) + r"\bottomrule" + "\n", encoding="utf-8")

    # Extract real dispatch intervals for the enlarged window, not illustrative bars.
    styles = {"asi_met": "teal!35", "bc_sched": "violet!60",
              "bc_dist": "blue!55", "med_1": "orange!45",
              "med_2": "orange!45", "med_3": "orange!45"}
    dispatch = []
    for i, scenario in enumerate(("S1", "S2")):
        path = ROOT / "out" / (scenario.lower() + "_data.js")
        encoded = path.read_text(encoding="utf-8").split(" = {\n", 1)[1]
        data = json.loads("{\n" + encoded.strip().removesuffix(";"))
        events = [e for e in data["events"] if e["type"] == "SWITCH"]
        y = 1 - i
        for first, second in zip(events, events[1:]):
            start, end = max(499_000, first["t"]), min(512_000, second["t"])
            if start < end:
                style = styles[first["task"]]
                dispatch.append(
                    rf"\filldraw[fill={style},draw=black!55,line width=.15pt] "
                    rf"({(start-499_000)/1000:g},{y}) rectangle "
                    rf"({(end-499_000)/1000:g},{y + .43});" + "\n"
                )
    (docs / "cpu.tex").write_text("".join(dispatch), encoding="utf-8")


if __name__ == "__main__":
    main()
