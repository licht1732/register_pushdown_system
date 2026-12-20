"""Run one pre* comparison at a time, checkpointing each attempt (Linux/WSL)."""
import argparse
import csv
import hashlib
import json
import platform
import random
import resource
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
sys.path.insert(0, str(PROJECT))
from compare_pre_cases import RELAXED, pre_cases


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def plan(generated, seed):
    with (generated / "manifest.csv").open(encoding="utf-8", newline="") as f:
        rows = list(csv.DictReader(f))
    for c in pre_cases():
        rows.append(dict(case=c.name, experiment="existing", series="existing"))
    if len(set(r["case"] for r in rows)) != len(rows):
        raise ValueError("non-unique case name")
    for row in rows:
        base = PROJECT / "testdata" if row["experiment"] == "existing" else generated
        path = base / row["case"]
        row["relaxed"] = int(row["case"] in RELAXED)
        for file in ("rpds", "ra"):
            row[file + "_sha256"] = digest(path / (file + ".txt"))
    random.Random(seed).shuffle(rows)
    return rows


def settings(build, generated, seed, repetitions, timeout, memory):
    cache = (build / "CMakeCache.txt").read_text()
    names = ("CMAKE_BUILD_TYPE:", "CMAKE_CXX_STANDARD:", "CUDD_LIBRARY:", "CUDD_ROOT:",
             "CMAKE_GENERATOR:", "CMAKE_CXX_FLAGS_RELEASE:", "RPDS_WITH_CUDD:")
    cpu = next((x.split(":")[-1].strip() for x in Path("/proc/cpuinfo").read_text().splitlines()
                if x.startswith("model name")), "unknown")
    return dict(seed=seed, repetitions=repetitions, timeout=timeout, memory_mib=memory,
                warmup=1, generated=str(generated), build=str(build),
                executable_sha256=digest(build / "rpds_pre_compare"),
                system=platform.platform(), cpu=cpu, python=platform.python_version(),
                cmake=[line for line in cache.splitlines() if line.startswith(names)],
                versions=[subprocess.check_output([tool, "--version"], text=True).splitlines()[0]
                          for tool in ("c++", "cmake", "ninja")])


def run_one(row, directory, config):
    # Never overwrite an interrupted attempt or an earlier timeout/error.
    base = PROJECT / "testdata" if row["experiment"] == "existing" else Path(config["generated"])
    path = base / row["case"]
    command = [Path(config["build"]) / "rpds_pre_compare", path / "rpds.txt", path / "ra.txt",
               str(config["repetitions"]), "--output-dir", directory, "--diagnostics"]
    if row["relaxed"]:
        command.append("--allow-incoming-initial")

    def limit():
        n = config["memory_mib"] * 1024 * 1024
        resource.setrlimit(resource.RLIMIT_AS, (n, n))

    directory.mkdir(parents=True, exist_ok=False)
    start = time.monotonic()
    with (directory / "stderr.txt").open("x") as log:
        try:
            process = subprocess.run(command, timeout=config["timeout"], preexec_fn=limit,
                                     stdout=subprocess.DEVNULL, stderr=log)
            status = "ok" if process.returncode == 0 else "error"
            code = process.returncode
        except subprocess.TimeoutExpired:
            status, code = "timeout", None
    return dict(status=status, returncode=code, attempt=directory.name,
                elapsed_s=time.monotonic() - start, finished_utc=datetime.now(timezone.utc).isoformat())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generated", type=Path, default=HERE / "generated_cases")
    parser.add_argument("--build-dir", type=Path, default=PROJECT / "build-local")
    parser.add_argument("--seed", type=int, default=20261116)
    parser.add_argument("--repetitions", type=int, default=21)
    parser.add_argument("--timeout", type=float, default=120, help="wall seconds per process")
    parser.add_argument("--memory-mib", type=int, default=2048)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--output-dir", type=Path)
    group.add_argument("--resume", type=Path, help="use saved parameters and skip completed cases")
    args = parser.parse_args()
    if min(args.repetitions, args.timeout, args.memory_mib) <= 0:
        parser.error("time, memory and repetitions must be positive")
    root = args.resume or args.output_dir or HERE / "results" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    if args.resume:
        config = json.loads((root / "environment.json").read_text())
        if digest(Path(config["build"]) / "rpds_pre_compare") != config["executable_sha256"]:
            parser.error("comparison executable changed; use a new directory")
        rows = plan(Path(config["generated"]), config["seed"])
        if rows != json.loads((root / "order.json").read_text()):
            parser.error("inputs or case order changed; use a new directory")
    else:
        config = settings(args.build_dir.resolve(), args.generated.resolve(), args.seed,
                          args.repetitions, args.timeout, args.memory_mib)
        rows = plan(args.generated, args.seed)
        root.mkdir(parents=True, exist_ok=False)
        (root / "environment.json").write_text(json.dumps(config, indent=2) + "\n")
        (root / "order.json").write_text(json.dumps(rows, indent=2) + "\n")
    print(root.resolve(), flush=True)
    for i, row in enumerate(rows, 1):
        case = root / "raw" / row["case"]
        checkpoint = case / "status.json"
        if checkpoint.is_file():
            continue
        attempt = case / f"attempt-{1 + len(list(case.glob('attempt-*')))}"
        record = run_one(row, attempt, config)
        tmp = case / "pending.json"
        tmp.write_text(json.dumps(record, indent=2) + "\n")
        tmp.replace(checkpoint)
        if i % 25 == 0 or i == len(rows) or record["status"] != "ok":
            print(i, "/", len(rows), row["case"], record["status"], flush=True)


if __name__ == "__main__":
    main()
