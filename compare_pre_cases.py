"""Run the pre* fixtures sequentially and collect timing.txt comparisons."""

import argparse
import subprocess
from datetime import datetime
from pathlib import Path


PROJECT = Path(__file__).resolve().parent
RELAXED = {"delta_pre_late_second", "thesis_experiment1"}
POST_ONLY = {
    "delta_post_late_first", "delta_post_late_second",
    "post_paper_example", "post_pop", "post_replace",
}


def pre_cases():
    for directory in sorted((PROJECT / "testdata").iterdir()):
        if not directory.is_dir() or directory.name in POST_ONLY:
            continue
        if directory.name in {"compositions", "k3_partition_enumeration"}:
            continue
        for name in ("rpds.txt", "ra.txt"):
            if not (directory / name).is_file():
                raise FileNotFoundError(directory / name)
        yield directory


def compare(executable, case, repetitions, output):
    command = [executable, case / "rpds.txt", case / "ra.txt", str(repetitions),
               "--output-dir", output]
    if case.name in RELAXED:
        command.append("--allow-incoming-initial")
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
    report = (output / "timing.txt").read_text(encoding="utf-8")
    comparison = report.split("[Performance Comparison]\n", 1)[1]
    return dict(line.split("=", 1) for line in comparison.splitlines() if line)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=PROJECT / "build-local")
    parser.add_argument("--repetitions", type=int, default=9)
    parser.add_argument("--output-dir", type=Path, help="new directory for this batch")
    args = parser.parse_args()
    if args.repetitions < 1:
        parser.error("--repetitions must be positive")
    executable = args.build_dir / "rpds_pre_compare"
    if not executable.is_file():
        parser.error(f"comparison executable not found: {executable}")
    cases = list(pre_cases())
    root = args.output_dir or (
        PROJECT / "test-output" / "pre_compare_phases" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    )
    # Refuse to mix reports with those from an earlier run.
    root.mkdir(parents=True, exist_ok=False)
    print(f"Output: {root}", flush=True)
    lines = [
        f"pre* comparison | {len(cases)} inputs | {args.repetitions} measured pairs per input",
        "Times are medians in ms. Speedup = explicit median / BDD median (>1 favors BDD).",
        "Each case directory contains ra/timing.txt and the result RAs.",
        "",
        f"{'case':<26} {'validation':<8}  {'explicit_sat':>14} {'bdd_sat':>14} {'sat_speedup':>14}"
        f"  {'explicit_total':>14} {'bdd_total':>14} {'total_speedup':>14}",
    ]
    for case in cases:
        result = compare(executable, case, args.repetitions, root / case.name / "ra")
        mode = "relaxed" if case.name in RELAXED else "strict"
        row = f"{case.name:<26} {mode:<8}"
        for phase in ("saturation", "total"):
            row += (f"  {result[f'explicit_{phase}_median_ms']:>14}"
                    f" {result[f'bdd_{phase}_median_ms']:>14} {result[f'{phase}_speedup']:>14}")
        lines.append(row)
        print(row, flush=True)
    (root / "summary.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
