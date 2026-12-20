#!/usr/bin/env python3
"""Summarize Qio's opt-in startup TSV traces using only the Python standard library.

Usage: python scripts/analyze-startup.py build/profiles/<session> --chrome
Each trace gets startup-summary.json; --chrome also writes startup-trace.json.
An across-run summary is written to the common run-directory parent, or --summary.
Scope times are inclusive wall time, so parent and child totals must not be added.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from dataclasses import dataclass
import json
import os
from pathlib import Path
import statistics
import sys


@dataclass(frozen=True)
class Event:
    kind: str
    start: int
    duration: int
    name: str
    order: int

    @property
    def end(self) -> int:
        return self.start + self.duration


def read_trace(path: Path) -> tuple[list[Event], list[str]]:
    events, warnings = [], []
    # Native Windows console text can use an ANSI code page. Timings and labels
    # are ASCII; preserve undecodable log bytes visibly without aborting a run.
    with path.open("r", encoding="utf-8-sig", errors="replace") as stream:
        for line_number, line in enumerate(stream, 1):
            line = line.rstrip("\r\n")
            if not line:
                continue
            fields = line.split("\t", 3)
            if fields[0] == "kind" and len(fields) == 4:
                continue
            if len(fields) != 4:
                warnings.append(f"Line {line_number}: expected four TSV fields; skipped")
                continue
            kind, start, duration, name = fields
            try:
                start, duration = int(start), int(duration)
            except ValueError:
                warnings.append(f"Line {line_number}: invalid timestamp/duration; skipped")
                continue
            if duration < 0:
                warnings.append(f"Line {line_number}: negative duration; skipped")
                continue
            if kind not in {"scope", "mark", "log"}:
                warnings.append(f"Line {line_number}: unknown event kind {kind!r}; retained")
            # Keep name escapes as written: the producer escapes control chars
            # but not backslashes, so decoding them would corrupt Windows paths.
            events.append(Event(kind, start, duration, name, line_number))
    if not events:
        raise ValueError(f"No valid events in {path}")
    return events, warnings


def union_ms(intervals: list[tuple[int, int]]) -> int:
    total, previous_end = 0, None
    for start, end in sorted(intervals):
        if end <= start:
            continue
        if previous_end is None or start >= previous_end:
            total += end - start
        elif end > previous_end:
            total += end - previous_end
        previous_end = end if previous_end is None else max(previous_end, end)
    return total


def distribution(values: list[int | float]) -> dict:
    return {
        "count": len(values),
        "median": statistics.median(values) if values else None,
        "min": min(values) if values else None,
        "max": max(values) if values else None,
    }


ENDPOINTS = ("first_active_frame", "server_ready")


def endpoint_for(path: Path, requested: str | None) -> str:
    """Dedicated (headless) batches end at server_ready; others at the first frame."""
    if requested:
        return requested
    for directory in (path.parent, path.parent.parent):
        metadata = directory / "metadata.json"
        if metadata.is_file():
            try:
                if json.loads(metadata.read_text(encoding="utf-8-sig")).get("dedicated"):
                    return "server_ready"
            except (OSError, ValueError):
                pass
            break
    return "first_active_frame"


def analyze(path: Path, endpoint: str = "first_active_frame") -> tuple[dict, list[Event]]:
    events, warnings = read_trace(path)
    marks = [event for event in events if event.kind == "mark"]
    starts = [event for event in marks if event.name == "main_enter"]
    start = starts[0].start if starts else min(event.start for event in events)
    if not starts:
        warnings.append("main_enter missing; aggregation starts at first recorded event")
    if len(starts) > 1:
        warnings.append("Multiple main_enter markers; use one trace file per launch")
    finish = next((event for event in marks
                   if event.name == endpoint and event.start >= start), None)
    active = next((event for event in marks
                   if "CA_ACTIVE" in event.name and event.start >= start), None)
    end = finish.start if finish else max(event.end for event in events)
    if finish is None:
        warnings.append(f"{endpoint} missing; run incomplete, aggregation ends at last event")

    def in_window(event: Event) -> bool:
        # A zero-duration event exactly at a boundary is included only when it
        # was written before the endpoint marker.
        return (event.end >= start and event.start <= end
                and (event.start < end or finish is None or event.order < finish.order))

    scopes = [event for event in events if event.kind == "scope" and in_window(event)]
    logs = [event for event in events if event.kind == "log" and in_window(event)]

    def interval(event: Event) -> tuple[int, int]:
        return max(start, event.start), min(end, event.end)

    scope_totals = defaultdict(lambda: {"count": 0, "inclusive_ms": 0,
                                       "inferred_self_ms": 0, "max_ms": 0})
    for parent in scopes:
        parent_start, parent_end = interval(parent)
        duration = max(0, parent_end - parent_start)
        # Scope destruction writes children before parents. This also resolves
        # nested scopes whose millisecond timestamps and durations are equal.
        # Subtract the union, not the sum, of all contained descendant scopes.
        children = [interval(child) for child in scopes
                    if child.order < parent.order
                    and child.start >= parent.start and child.end <= parent.end]
        self_ms = max(0, duration - union_ms(children))
        entry = scope_totals[parent.name]
        entry["count"] += 1
        entry["inclusive_ms"] += duration
        entry["inferred_self_ms"] += self_ms
        entry["max_ms"] = max(entry["max_ms"], duration)
    rows = [{"name": name, **values} for name, values in scope_totals.items()]
    rows.sort(key=lambda row: (-row["inclusive_ms"], row["name"]))
    summary = {
        "trace": str(path.resolve()),
        "complete": bool(starts and finish),
        "endpoint": endpoint,
        "main_enter_ms": starts[0].start if starts else None,
        "first_active_frame_ms": finish.start if finish and endpoint == "first_active_frame" else None,
        "server_ready_ms": finish.start if finish and endpoint == "server_ready" else None,
        "startup_ms": finish.start - start if starts and finish else None,
        "ca_active_ms": active.start if active else None,
        "main_to_ca_active_ms": active.start - start if starts and active else None,
        "ca_active_to_first_frame_ms": finish.start - active.start if active and finish else None,
        "aggregation_window_ms": {"start": start, "end": end},
        "event_count": len(events),
        "scope_event_count": len(scopes),
        "console": {
            "count": len(logs),
            "total_call_ms": sum(max(0, b - a) for a, b in map(interval, logs)),
            "union_ms": union_ms([interval(event) for event in logs]),
        },
        "scopes": rows,
        "markers": [{"name": event.name, "timestamp_ms": event.start,
                     "since_main_ms": event.start - start} for event in marks],
        "warnings": warnings,
        "notes": [
            "Scope durations are inclusive wall time. Do not add parent and child totals.",
            "inferred_self_ms excludes contained instrumented scopes only; it is not sampled CPU time.",
            "Self-time inference assumes single-threaded, properly nested scopes; equal intervals use TSV emission order.",
            "Console call times overlap scopes and must not be added to scope totals.",
            f"Aggregation stops at {endpoint}; later shutdown/gameplay events are excluded.",
        ],
    }
    return summary, events


def chrome_trace(events: list[Event]) -> dict:
    output = [
        {"ph": "M", "pid": 1, "tid": 1, "name": "process_name", "args": {"name": "Qio"}},
        {"ph": "M", "pid": 1, "tid": 1, "name": "thread_name", "args": {"name": "Instrumented scopes"}},
        {"ph": "M", "pid": 1, "tid": 2, "name": "thread_name", "args": {"name": "Console calls (same execution thread)"}},
    ]
    for event in sorted(events, key=lambda event: (event.start, -event.duration, -event.order)):
        item = {"name": event.name, "cat": event.kind, "pid": 1,
                "tid": 2 if event.kind == "log" else 1, "ts": event.start * 1000,
                "args": {"tsv_line": event.order}}
        if event.kind == "mark":
            item.update(ph="i", s="g")
        else:
            item.update(ph="X", dur=event.duration * 1000)
        output.append(item)
    return {"traceEvents": output, "displayTimeUnit": "ms"}


def across_runs(runs: list[dict]) -> dict:
    metrics = {}
    for key in ("startup_ms", "main_to_ca_active_ms", "ca_active_to_first_frame_ms"):
        metrics[key] = distribution([run[key] for run in runs if run[key] is not None])
    metrics["console_count"] = distribution([run["console"]["count"] for run in runs])
    metrics["console_total_call_ms"] = distribution([run["console"]["total_call_ms"] for run in runs])
    names = {scope["name"] for run in runs for scope in run["scopes"]}
    scope_maps = [{scope["name"]: scope for scope in run["scopes"]} for run in runs]
    scopes = []
    for name in sorted(names):
        entries = [mapping[name] for mapping in scope_maps if name in mapping]
        scopes.append({"name": name, "runs_present": len(entries),
                       "count": distribution([entry["count"] for entry in entries]),
                       "inclusive_ms": distribution([entry["inclusive_ms"] for entry in entries]),
                       "inferred_self_ms": distribution([entry["inferred_self_ms"] for entry in entries])})
    scopes.sort(key=lambda row: (-row["inclusive_ms"]["median"], row["name"]))
    return {"run_count": len(runs), "complete_run_count": sum(run["complete"] for run in runs),
            "metrics": metrics, "scopes": scopes,
            "notes": ["Scope distributions include only runs where that label is present.",
                      "Compare equivalent launch configurations and cache conditions separately."]}


def write_json(path: Path, data: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def discover(inputs: list[str]) -> list[Path]:
    paths = []
    for value in inputs:
        path = Path(value)
        if path.is_file():
            paths.append(path.resolve())
        elif path.is_dir():
            direct = path / "trace.tsv"
            paths.extend([direct.resolve()] if direct.is_file() else
                         sorted(found.resolve() for found in path.rglob("trace.tsv")))
        else:
            raise ValueError(f"Input does not exist: {path}")
    paths = list(dict.fromkeys(paths))
    if not paths:
        raise ValueError("No trace.tsv files found")
    return paths


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("inputs", nargs="+", help="Trace TSV files, run directories, or session directories")
    parser.add_argument("--chrome", action="store_true", help="Also export Chrome/Perfetto JSON alongside each trace")
    parser.add_argument("--summary", type=Path, help="Combined summary JSON destination")
    parser.add_argument("--top", type=int, default=15, help="Number of scope labels printed per run (default: 15)")
    parser.add_argument("--endpoint", choices=ENDPOINTS,
                        help="Startup endpoint marker (default: server_ready for batches whose "
                             "metadata.json says dedicated, otherwise first_active_frame)")
    args = parser.parse_args(argv)
    try:
        paths = discover(args.inputs)
        runs = []
        for path in paths:
            run, events = analyze(path, endpoint_for(path, args.endpoint))
            runs.append(run)
            write_json(path.with_name("startup-summary.json"), run)
            if args.chrome:
                write_json(path.with_name("startup-trace.json"), chrome_trace(events))
            total = f"{run['startup_ms']} ms" if run["startup_ms"] is not None else "incomplete"
            label = "server ready" if run["endpoint"] == "server_ready" else "first active frame"
            print(f"\n{path.parent.name}: main -> {label}: {total}")
            print(f"  CA_ACTIVE after main: {run['main_to_ca_active_ms']} ms; "
                  f"CA_ACTIVE -> first frame: {run['ca_active_to_first_frame_ms']} ms")
            print(f"  Console: {run['console']['count']} calls, {run['console']['total_call_ms']} ms total call time")
            print("  Top scope labels (inclusive; overlapping parent/child times must not be added):")
            print("    count  inclusive_ms  inferred_self_ms  scope")
            for scope in run["scopes"][:max(0, args.top)]:
                print(f"    {scope['count']:5d}  {scope['inclusive_ms']:12d}  "
                      f"{scope['inferred_self_ms']:16d}  {scope['name']}")
            for warning in run["warnings"]:
                print(f"  Warning: {warning}")
        combined = {"runs": runs, "across_runs": across_runs(runs)}
        destination = args.summary
        if destination is None:
            if len(paths) == 1:
                destination = paths[0].with_name("startup-summary-all.json")
            else:
                destination = Path(os.path.commonpath([str(path.parent) for path in paths])) / "startup-summary-all.json"
        write_json(destination, combined)
        print(f"\nAcross {len(runs)} run(s), median [min, max]:")
        for name, metric in combined["across_runs"]["metrics"].items():
            print(f"  {name}: {metric['median']} [{metric['min']}, {metric['max']}] (n={metric['count']})")
        print(f"Summary: {destination.resolve()}")
        return 0
    except (OSError, ValueError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
