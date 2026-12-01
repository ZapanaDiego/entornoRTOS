#!/usr/bin/env python3
"""Valida las trazas y los datos del visor de entornoRTOS.

Comprueba que los resúmenes, los eventos y los archivos embebidos sean
coherentes entre sí. No sustituye a las pruebas C: las complementa con un
oráculo independiente sobre la salida.

Uso:
    python3 tests/validate_traces.py [--root .]
"""

import argparse
import json
import re
import sys
from pathlib import Path

TRACES = {
    "S0": "out/s0_pip_off.txt",
    "S1": "out/s1_pip_off.txt",
    "S2": "out/s2_pip_on.txt",
    "S3": "out/s3_control.txt",
}
DATA = {
    "S0": "out/s0_data.js",
    "S1": "out/s1_data.js",
    "S2": "out/s2_data.js",
    "S3": "out/s3_data.js",
}
EXPECTED = {
    "S0": {"pip": 0, "shared": 1, "resets": 0, "misses": 0, "block_ms": 17.0},
    "S1": {"pip": 0, "shared": 1, "resets": 3, "misses": 3, "block_ms": 125.0},
    "S2": {"pip": 1, "shared": 1, "resets": 0, "misses": 0, "block_ms": 5.0},
    "S3": {"pip": 0, "shared": 0, "resets": 0, "misses": 0, "block_ms": 3.0},
}

EVENT_KEYS = {"t", "type", "task", "prio", "file", "line", "func", "detail", "snap"}


class Failure(Exception):
    pass


def check(condition, message):
    if not condition:
        raise Failure(message)


def load_data(path):
    text = path.read_text(encoding="utf-8")
    match = re.search(
        r'window\.SCENARIOS\["(S[0-3])"\]\s*=\s*(\{.*\});\s*$',
        text,
        re.S,
    )
    check(match is not None, f"{path}: no se encontró el objeto SCENARIOS")
    check(match.group(1) == path.stem[:2].upper(), f"{path}: escenario inesperado")
    return json.loads(match.group(2))


def load_summary(path):
    text = path.read_text(encoding="utf-8")
    match = re.search(
        r"# SUMMARY resets=(\d+) max_block_ms=([0-9.]+) deadline_misses=(\d+)",
        text,
    )
    check(match is not None, f"{path}: falta la línea SUMMARY")
    return {
        "resets": int(match.group(1)),
        "max_block_ms": float(match.group(2)),
        "deadline_misses": int(match.group(3)),
    }


def count(events, kind):
    return sum(1 for event in events if event["type"] == kind)


def events_of(events, kind, task=None, detail=None):
    result = []
    for event in events:
        if event["type"] != kind:
            continue
        if task is not None and event["task"] != task:
            continue
        if detail is not None and event["detail"] != detail:
            continue
        result.append(event)
    return result


def task_snapshot(event, name):
    for task in event.get("snap", {}).get("tasks", []):
        if task["name"] == name:
            return task
    return None


def validate_source_points(root, data):
    sources = data.get("sources") or {}
    check(len(sources) == 18, f"se esperaban 18 fuentes, hay {len(sources)}")
    call_lines = {}
    for key, value in sources.items():
        check(key and value, f"fuente vacía: {key!r}")
        path = root / key
        check(path.is_file(), f"fuente inexistente: {key}")
        check(path.read_text(encoding="utf-8") == value, f"fuente embebida distinta: {key}")
        # GCC and Clang may report different lines of a multiline invocation.
        call_lines[key] = set()
        for call in re.finditer(r"^\s*trace_event\([^;]*\);", value, re.M):
            start = value.count("\n", 0, call.start()) + 1
            end = value.count("\n", 0, call.end()) + 1
            call_lines[key].update(range(start, end + 1))
    for event in data["events"]:
        if not event.get("file"):
            continue
        path = root / event["file"]
        check(path.is_file(), f"evento {event['type']}: archivo inexistente {path}")
        lines = sources.get(event["file"], "").splitlines()
        check(1 <= event["line"] <= len(lines),
              f"evento {event['type']}: línea {event['line']} fuera de {event['file']}")
        check(event["line"] in call_lines[event["file"]],
              f"evento {event['type']}: la línea {event['line']} no traza")


def validate_common(name, data, summary):
    expected = EXPECTED[name]
    events = data["events"]

    check(data["scenario"] == name, "nombre de escenario incoherente")
    check(data["duration_us"] == 2_000_000, "duración distinta de 2 s")
    check(data["pip"] == expected["pip"], "bandera PIP incoherente")
    check(data["shared"] == expected["shared"], "bandera shared incoherente")
    check(events, "no hay eventos")
    check(events[0]["type"] == "START", "el primer evento no es START")
    check(events[-1]["type"] == "END", "el último evento no es END")
    check(all(EVENT_KEYS <= set(event) for event in events),
          "algún evento no tiene todas las claves")
    times = [event["t"] for event in events]
    check(times == sorted(times), "los timestamps no son monótonos")
    check(data["summary"] == {
        "resets": expected["resets"],
        "max_block_ms": expected["block_ms"],
        "deadline_misses": expected["misses"],
    }, f"resumen del visor inesperado: {data['summary']}")
    check(summary == data["summary"],
          f"resumen de texto {summary} != resumen del visor {data['summary']}")
    check(count(events, "RESET") == expected["resets"],
          "RESET no coincide con el resumen")
    check(count(events, "MISS") == expected["misses"],
          "MISS no coincide con el resumen")
    check(count(events, "BUS") == 15, "no hay 15 eventos BUS")
    check(count(events, "SWITCH") > 0, "no hay eventos SWITCH")
    check(count(events, "SNAP") > 100, "no hay suficientes instantáneas")

    tasks = events[-1]["snap"]["tasks"]
    names = {task["name"] for task in tasks}
    check(names == {
        "sim_stop", "bc_sched", "bc_dist", "med_1",
        "med_2", "med_3", "asi_met", "t_exec",
    }, f"tareas inesperadas: {sorted(names)}")
    check(max(event["snap"]["bus_cycle"] for event in events) == 15,
          "el bus no llega a 15 ciclos")

    check(data["asm"] and "rtos_switch:" in data["asm"],
          "falta switch.S en los datos")
    check(data["asm"] and "pushq %rbp" in data["asm"],
          "switch.S no contiene el prólogo esperado")
    check(data["disasm"] and "<rtos_switch>:" in data["disasm"],
          "la desensamblación no contiene rtos_switch")
    check(data["disasm"] and "<sem_take>:" in data["disasm"],
          "la desensamblación no contiene sem_take")


def validate_s0(data):
    events = data["events"]
    check(count(events, "UNWIND") == 0, "S0 no debe tener UNWIND")
    check(events_of(events, "LOCK", "asi_met", "select_mutex"), "falta LOCK de asi_met")
    check(events_of(events, "WAIT", "bc_dist", "select_mutex"), "falta WAIT de bc_dist")
    check(events_of(events, "UNLOCK", "asi_met", "select_mutex"), "falta UNLOCK de asi_met")
    check(events_of(events, "BURST", "med_3", "compression"), "falta BURST de med_3")


def validate_s1(data):
    events = data["events"]
    check(count(events, "UNWIND") == 3, "S1 debe tener 3 UNWIND")
    check(all(event["task"] == "asi_met" for event in events_of(events, "UNWIND")),
          "UNWIND debe ser de asi_met")
    check(len(events_of(events, "LOCK", "asi_met", "select_mutex")) == 4,
          "S1 debe tener 4 LOCK de asi_met")
    check(len(events_of(events, "WAIT", "bc_dist", "select_mutex")) == 3,
          "S1 debe tener 3 WAIT de bc_dist en select_mutex")
    check(len(events_of(events, "UNLOCK", "asi_met", "select_mutex")) == 0,
          "S1 no debe completar ningún UNLOCK de asi_met")
    check(len(events_of(events, "BURST", "med_3", "compression")) == 4,
          "S1 debe tener 4 ráfagas de med_3")
    check(len(events_of(events, "RESET", "bc_sched", "watchdog")) == 3,
          "S1 debe tener 3 RESET de bc_sched")
    check(len(events_of(events, "MISS", "bc_sched", "bc_dist")) == 3,
          "S1 debe tener 3 MISS de bc_sched")
    reset_times = [event["t"] for event in events_of(events, "RESET")]
    check(reset_times == [625_000, 1_125_000, 1_625_000],
          f"tiempos de RESET inesperados: {reset_times}")
    wait_times = [event["t"] for event in events_of(events, "WAIT", "bc_dist", "select_mutex")]
    check(wait_times == [500_100, 1_000_100, 1_500_100],
          f"tiempos de WAIT inesperados: {wait_times}")


def validate_s2(data):
    events = data["events"]
    inherit = events_of(events, "INHERIT", "asi_met", "select_mutex")
    check(len(inherit) == 3, "S2 debe tener 3 INHERIT de asi_met")
    check(all(event["prio"] == 3 for event in inherit),
          "S2 debe heredar prioridad 3")
    check(count(events, "UNWIND") == 0, "S2 no debe tener UNWIND")
    check(len(events_of(events, "WAIT", "bc_dist", "select_mutex")) == 3,
          "S2 debe tener 3 WAIT de bc_dist en select_mutex")
    check(len(events_of(events, "LOCK", "asi_met", "select_mutex")) == 4,
          "S2 debe tener 4 LOCK de asi_met")
    check(len(events_of(events, "UNLOCK", "asi_met", "select_mutex")) == 3,
          "S2 debe tener 3 UNLOCK de asi_met")
    for event in inherit:
        task = task_snapshot(event, "asi_met")
        check(task is not None, "falta la instantánea de asi_met")
        check(task["eff"] == 3, "la instantánea no muestra la prioridad heredada")
    after = events_of(events, "UNLOCK", "asi_met", "select_mutex")[0]
    start = events.index(after)
    restored = None
    for event in events[start:start + 10]:
        task = task_snapshot(event, "asi_met")
        if task is not None and task["eff"] == 7:
            restored = event
            break
    check(restored is not None,
          "asi_met no recupera su prioridad base tras liberar")


def validate_s3(data):
    events = data["events"]
    names = {sem["name"] for event in events for sem in event["snap"]["sems"]}
    check("asi_select_mutex" in names, "falta asi_select_mutex")
    check("dist_select_mutex" in names, "falta dist_select_mutex")
    check("select_mutex" not in names, "S3 no debe compartir select_mutex")
    check(events_of(events, "LOCK", "bc_dist", "dist_select_mutex"),
          "falta LOCK de bc_dist en dist_select_mutex")
    check(events_of(events, "LOCK", "asi_met", "asi_select_mutex"),
          "falta LOCK de asi_met en asi_select_mutex")
    check(count(events, "INHERIT") == 0, "S3 no debe tener herencia")
    check(count(events, "UNWIND") == 0, "S3 no debe tener UNWIND")


def validate_scenario(root, name):
    data = load_data(root / DATA[name])
    summary = load_summary(root / TRACES[name])
    validate_common(name, data, summary)
    if name == "S0":
        validate_s0(data)
    elif name == "S1":
        validate_s1(data)
    elif name == "S2":
        validate_s2(data)
    elif name == "S3":
        validate_s3(data)
    validate_source_points(root, data)
    return len(data["events"])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=".", help="directorio de entornoRTOS")
    parser.add_argument("--scenario", choices=sorted(TRACES), action="append")
    args = parser.parse_args()
    root = Path(args.root).resolve()

    scenarios = args.scenario or sorted(TRACES)
    failures = 0
    for name in scenarios:
        try:
            total = validate_scenario(root, name)
            print(f"{name}: PASS ({total} eventos)")
        except Failure as exc:
            failures += 1
            print(f"{name}: FAIL - {exc}")
        except Exception as exc:  # noqa: BLE001
            failures += 1
            print(f"{name}: FAIL - error inesperado: {exc}")

    print("validate_traces: PASS" if failures == 0 else "validate_traces: FAIL")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
