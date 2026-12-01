#!/usr/bin/env python3
"""Regenera los datos del artículo desde las trazas de ejecuciones limpias."""

import csv
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EVENT = re.compile(r"\[\s*(\d+)\.(\d{6})\]\s+(DIST_\w+)\s+\w+\s+prio=\d+\s+(\d+)")
SUMMARY = re.compile(r"^resets=(\d+) deadline_misses=(\d+) ", re.M)
DEADLINE = 125_000


def run(scenario, **parameters):
    command = [str(ROOT / "entornoRTOS"), "--scenario", scenario.lower(),
               "--no-viewer", "--out", "/dev/stdout"]
    for key, value in parameters.items():
        command.extend(("--" + key.replace("_", "-"), str(value)))
    output = subprocess.check_output(command, cwd=ROOT, text=True)
    resets, misses = map(int, SUMMARY.search(output).groups())
    jobs = {}
    for s, us, event, job in EVENT.findall(output):
        stamps = jobs.setdefault(int(job), {})
        assert event not in stamps, (scenario, job, event)
        stamps[event] = int(s) * 1_000_000 + int(us)

    rows = []
    for job, marks in sorted(jobs.items()):
        release = marks["DIST_REL"]
        request = marks.get("DIST_REQ")
        got = marks.get("DIST_GOT")
        critical_end = marks.get("DIST_CS")
        done = marks.get("DIST_DONE")
        deadline = release + DEADLINE
        assert request is None or release <= request
        assert got is None or request <= got
        assert critical_end is None or got <= critical_end
        assert done is None or critical_end <= done < deadline
        assert "DIST_ABORT" not in marks or done is None
        status = ("cumple" if done is not None else
                  "fuera_horizonte" if deadline >= parameters.get("duration_us", 2_000_000) else "incumple")
        rows.append(dict(scenario=scenario, job=job, release_us=release,
                         request_us=request, acquired_us=got,
                         critical_end_us=critical_end, done_us=done,
                         deadline_us=deadline, status=status,
                         wait_us=None if got is None else got - request,
                         wait_lower_us=deadline - request
                         if got is None and request is not None and status == "incumple"
                         else None,
                         critical_elapsed_us=None if critical_end is None else critical_end - got,
                         response_us=None if done is None else done - release))
    assert resets == misses == sum(row["status"] == "incumple" for row in rows), parameters
    return rows


def summary(rows):
    def maximum(field):
        return max((r[field] for r in rows if r[field] is not None), default=None)

    return dict(misses=sum(r["status"] == "incumple" for r in rows),
                completed=sum(r["status"] == "cumple" for r in rows),
                max_wait_us=maximum("wait_us"),
                wait_lower_us=maximum("wait_lower_us"),
                max_response_us=maximum("response_us"))


def predicted_wait(med3_us):
    # Releases at the same instant as the pending unlock execute first.
    w = 2_000 + med3_us
    while True:
        nxt = (2_000 + med3_us + 3_000 * ((w + 100) // 20_000 + 1)
               + 4_000 * ((w + 100) // 25_000 + 1))
        if nxt == w:
            return w
        w = nxt


def write_csv(name, rows):
    with (ROOT / "resultados" / name).open("w", newline="") as f:
        output = csv.DictWriter(f, fieldnames=rows[0])
        output.writeheader()
        output.writerows(rows)


def main():
    jobs, baseline, sweep, sensitivity = [], [], [], []
    for scenario, expected in (("S0", 0), ("S1", 3), ("S2", 0), ("S3", 0)):
        rows = run(scenario)
        jobs.extend(rows)
        totals = summary(rows)
        assert len(rows) == 15 and totals["misses"] == expected
        baseline.append(dict(scenario=scenario, **totals))
    assert [row["max_wait_us"] for row in baseline] == [14_000, 0, 2_000, 0]
    assert baseline[1]["wait_lower_us"] == 124_900

    values = (5_000, 10_000, 20_000, 30_000, 50_000, 75_000, 79_000,
              79_899, 79_900, 79_901, 80_000, 100_000, 125_000, 150_000)
    for m in values:
        wait = predicted_wait(m)
        for scenario in ("S1", "S2"):
            rows = run(scenario, med3_us=m)
            totals = summary(rows)
            job = rows[3]  # Release at 500 ms, unique reference window.
            if scenario == "S1":
                assert (job["status"] == "incumple") == (wait + 5_100 >= DEADLINE)
                if job["wait_us"] is not None:
                    assert job["wait_us"] == wait
            else:
                assert totals["misses"] == 0 and job["wait_us"] == 2_000
            sweep.append(dict(scenario=scenario, med3_us=m,
                              predicted_window_wait_us=wait if scenario == "S1" else None,
                              job4_wait_us=job["wait_us"], job4_response_us=job["response_us"],
                              **totals))

    boundary = []
    for cost, expected in ((120_899, "cumple"), (120_900, "incumple"),
                           (120_901, "incumple")):
        job = run("S2", select_us=cost)[3]
        assert job["status"] == expected
        assert job["acquired_us"] + 5_000 == 625_000 + cost - 120_900
        boundary.append(dict(select_us=cost,
                             candidate_done_us=job["acquired_us"] + 5_000,
                             **job))

    for group, parameter_sets in (
        ("fase_carga", [dict(phase_us=p, med3_us=m)
                        for p in (490_000, 495_000, 497_000, 498_000, 499_000, 500_000, 501_000)
                        for m in (5_000, 79_000, 80_000, 150_000)]),
        ("seccion", [dict(select_us=c, med3_us=m) for c in (1_000, 2_000, 3_000, 5_000, 8_000)
                      for m in (79_000, 80_000, 150_000)]),
        ("periodo_med1", [dict(med1_period_us=p, med3_us=m) for p in (15_000, 20_000, 25_000)
                           for m in (79_000, 80_000, 150_000)]),
        ("periodo_med2", [dict(med2_period_us=p, med3_us=m) for p in (20_000, 25_000, 30_000)
                           for m in (79_000, 80_000, 150_000)]),
    ):
        for parameters in parameter_sets:
            for scenario in ("S1", "S2"):
                totals = summary(run(scenario, **parameters))
                sensitivity.append(dict(group=group, scenario=scenario,
                                        phase_us=parameters.get("phase_us", 499_000),
                                        med3_us=parameters.get("med3_us", 150_000),
                                        select_us=parameters.get("select_us", 3_000),
                                        med1_period_us=parameters.get("med1_period_us", 20_000),
                                        med2_period_us=parameters.get("med2_period_us", 25_000),
                                        **totals))
    for name, data in (("trabajos.csv", jobs), ("escenarios.csv", baseline),
                       ("barrido_v2.csv", sweep), ("sensibilidad.csv", sensitivity),
                       ("limite_plazo.csv", boundary)):
        write_csv(name, data)
    print("=== Resumen de resultados ordenados por escenario (S0 -> S1 -> S2 -> S3) ===")
    labels = {
        "S0": "Linea base (carga baja 5 ms, PIP off, mutex compartido)",
        "S1": "Fallo (carga alta 150 ms, PIP off, mutex compartido)",
        "S2": "Correccion (carga alta 150 ms, PIP on, mutex compartido)",
        "S3": "Control (carga alta 150 ms, PIP off, mutex separados)",
    }
    for row in sorted(baseline, key=lambda r: ("S0", "S1", "S2", "S3").index(r["scenario"])):
        sc = row["scenario"]
        wait_str = (f">={row['wait_lower_us']/1000:.1f} ms (censurada)"
                    if row["wait_lower_us"] else f"{row['max_wait_us']/1000:.1f} ms")
        print(f"  [{sc}] {labels[sc]}: completados={row['completed']}/15, "
              f"incumplimientos={row['misses']}, espera_max={wait_str}, "
              f"respuesta_max={row['max_response_us']/1000:.1f} ms")
    print(f"PASS: {len(jobs)} trabajos, {len(sweep)} corridas del barrido, "
          f"{len(sensitivity)} corridas de sensibilidad")


if __name__ == "__main__":
    main()
