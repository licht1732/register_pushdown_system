"""Validate raw pre* comparisons, aggregate one row per input and fit models."""
import argparse
import csv
import hashlib
import json
import math
import statistics as st
from collections import defaultdict
from pathlib import Path

import statistics_models

NA = "N/A"


def ratio(num, den):
    return num / den if num != NA and den not in (0, NA) else NA


def read_csv(file):
    with file.open(encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f))


def write_csv(file, rows):
    with file.open("x", encoding="utf-8", newline="") as f:
        columns = list(dict.fromkeys(k for row in rows for k in row))
        writer = csv.DictWriter(f, columns)
        writer.writeheader()
        writer.writerows(rows)


def require(test, name):
    if not test:
        raise ValueError(f"inconsistent {name}")


def read_timing(path, repetitions):
    report = path.read_text(encoding="utf-8")
    require("MATCH (from, Phi::key(), to)" in report, "comparison")
    block = report.split("[Individual Measurements]\n")[1].split("\n\n")[0]
    rows = list(csv.DictReader(block.splitlines()))
    require([int(r["run"]) for r in rows] == list(range(1, repetitions + 1)), "repetitions")
    for row in rows:
        for side in ("explicit", "bdd"):
            values = {key[len(side)+1:]: float(value) for key, value in row.items()
                      if key.startswith(side + "_")}
            require(all(math.isfinite(v) and v >= -1e-9 for v in values.values()), side)
            require(values.get("push_ms", 0) <= values["saturation_ms"], "push time")
            phases = sum(v for k, v in values.items() if k not in ("push_ms", "total_ms"))
            require(abs(values["total_ms"] - phases) < 3e-9, "total time")
    summary = {}
    for metric in rows[0]:
        if metric == "run":
            continue
        data = [float(row[metric]) for row in rows]
        q1, _, q3 = st.quantiles(data, n=4, method="inclusive") if len(data) > 1 else data * 3
        summary[metric] = st.median(data)
        for key, value in zip(("min", "max", "q1", "q3", "iqr"),
                              (min(data), max(data), q1, q3, q3 - q1)):
            summary[f"{metric}_{key}"] = value
    for phase, name in (("saturation", "S"), ("total", "S_total")):
        summary[name] = ratio(summary[f"explicit_{phase}_ms"], summary[f"bdd_{phase}_ms"])
    return rows, summary


def transitions(path):
    # Parser::saveRA writes canonical ascending cycles. Discard local guard IDs.
    text = path.read_text(encoding="utf-8")
    edges, phis = text.split("Delta:\n", 1)[1].split("Phi:", 1)
    guards = {}
    for line in phis.splitlines():
        if not line.strip() or line.endswith(":"):
            continue
        key, *rest = map(int, line.split())
        guards[key] = tuple(rest)
    for line in edges.split("Accept:", 1)[0].splitlines():
        if line.strip():
            src, key, dest = map(int, line.split())
            yield src, guards[key], dest


def signature(edges):
    return hashlib.sha256(repr(sorted(edges)).encode()).hexdigest()


def details(path):
    values = {r["metric"]: r["value"] for r in read_csv(path / "details.csv")}
    d = {k: (NA if v == NA else float(v) if "." in v else int(v)) for k, v in values.items()}
    n, r, u, m = (d[k] for k in ("N", "R", "U", "M"))
    sizes = [int(t["pending_before_pop"]) for t in read_csv(path / "worklist.csv")]
    require(len(sizes) == d["checked"] == d["matched"] + d["unmatched"], "worklist")
    require(d["Winitial"] == (sizes[0] if sizes else 0) and max(sizes, default=0) == d["Wmax"],
            "pending sizes")
    require(abs(st.mean(sizes) - d["Wavg"]) < 1e-8 if sizes else d["Wavg"] == NA, "Wavg")
    require(d["compose_calls"] == d["cache_misses"]
            and d["composition_requests"] == d["cache_hits"] + d["cache_misses"], "cache")
    rounds = read_csv(path / "rounds.csv")
    require(len(rounds) == r, "BDD rounds")
    delta = total = d["bdd_initial"]
    for t in rounds:
        require(delta == int(t["delta_transitions"]) and delta > 0, "delta")
        delta = int(t["added_transitions"])
        total += delta
        require(int(t["total_transitions"]) == total and int(t["nodes"]) >= 1, "BDD counts")
    require(total == m and delta == 0 and
            (not rounds or int(rounds[-1]["nodes"]) == d["final_nodes"]), "fixed point")
    explicit = list(transitions(path / "explicit.ra.txt"))
    bdd = set(transitions(path / "bdd.ra.txt"))
    occurrences = list(transitions(path / "explicit-with-duplicates.ra.txt"))
    before = d["input_transitions"]
    require(len(occurrences) == before + n and d["duplicates"] == n - u, "candidate count")
    require(len(explicit) == m == before + u and len(bdd) == m and
            set(explicit) == bdd == set(occurrences) and d["match"] == 1, "RA")
    require(len({t[1] for t in bdd}) == d["final_guards"], "guards")
    d.update(final_signature=signature(bdd), added_signature=signature(bdd-set(explicit[:before])),
             D=ratio(n, r), D_unique=ratio(u, r), duplicate_rate=ratio(n-u, n))
    kinds = [name for name in ("pop", "replace", "push") if d[name]]
    d["rule_structure"] = kinds[0] if len(kinds) == 1 else "mixed" if kinds else "none"
    if d["short_phase"]:
        batches = read_csv(path / "batches.csv")
        for side in ("explicit", "bdd"):
            b = [v for v in batches if v["implementation"] == side]
            require(len(b) == 7, "batches")
            d[side + "_batch_sat_ms"] = st.median(float(v["mean_saturation_ms"]) for v in b)
            d[side + "_batch_wall_per_call_ms"] = st.median(
                float(v["wall_ms"]) / int(v["calls"]) for v in b)
        d["batch_S"] = ratio(d["explicit_batch_sat_ms"], d["bdd_batch_sat_ms"])
    return d


def design_group(row):
    exp = row["experiment"]
    if exp == "A":
        return f'{row["series"]}_{row["level"]}'
    if exp == "C":
        return row["match_group"]
    if exp == "D":
        return f'D_{row["k"]}_{row["level"]}'
    return row["case"]


def controls(rows):
    groups = defaultdict(list)
    for row in rows:
        if row["status"] != "ok" or row["experiment"] == "existing":
            continue
        exp = row["experiment"]
        key = dict(A=row["series"], B=row["series"], C=row["match_group"],
                   D=f'D_{row["k"]}')[exp]
        groups[exp, key].append(row)
        if exp == "D" and int(row["level"]) > 0:
            groups["D_pair", row["cv_group"]].append(row)
    result = []
    for (exp, group), members in sorted(groups.items()):
        fields = "rpds_states rules pop replace push ra_states input_transitions".split()
        fields += dict(A="k R U M added_signature rpds_sha256",
                       B="k N U M final_signature ra_sha256",
                       C="N U M R", D="k R", D_pair="k R U M final_signature")[exp].split()
        failed = [key for key in fields if len({r[key] for r in members}) != 1]
        result.append(dict(experiment=exp, group=group, count=len(members),
                           fields=" ".join(fields), varied=" ".join(failed),
                           status="varied" if failed else "ok" if len(members) > 1 else "single"))
    return result


def aggregate(source, output):
    config = json.loads((source / "environment.json").read_text())
    order = json.loads((source / "order.json").read_text())
    linked = {r["duplicate_of"]: design_group(r) for r in order if r.get("duplicate_of")}
    measurements, summary = [], []
    for i, row in enumerate(order, 1):
        case = row["case"]
        root = source / "raw" / case
        checkpoint = root / "status.json"
        if not checkpoint.exists():
            raise ValueError(f"{case} not finished, resume the experiment first")
        status = json.loads(checkpoint.read_text())
        item = dict(case=case, order=i, status=status["status"], **{k: v for k, v in row.items()
                    if k != "case"}, cv_group=linked.get(case, design_group(row)))
        summary.append(item)
        if item["status"] != "ok":
            continue
        path = root / status["attempt"]
        try:
            samples, medians = read_timing(path / "timing.txt", config["repetitions"])
            data = details(path)
            if row.get("k"):
                require(int(row["k"]) == data["k"], "register count")
        except Exception as error:
            raise ValueError(f"{case}: {error}") from error
        measurements.extend(dict(case=case, order=i, **s) for s in samples)
        item.update(data, **medians)
        item.update(a=ratio(item["S"], item["D"]),
                    C_explicit=ratio(item["explicit_saturation_ms"], item["N"]),
                    C_bdd=ratio(item["bdd_saturation_ms"], item["R"]))
        item["unexpected"] = " ".join(k for k in ("N", "R", "U", "M")
                                      if row.get("expected_" + k) and
                                      int(row["expected_" + k]) != item[k])
    summary.sort(key=lambda r: (r["experiment"], r["series"], int(r.get("k", 0)),
                                int(r.get("level", 0)), int(r.get("layout", 0)), r["case"]))
    write_csv(output / "measurements.csv", measurements)
    write_csv(output / "summary.csv", summary)
    write_csv(output / "controls.csv", controls(summary))
    print(f"{len(measurements)} pairs, {len(summary)} cases, "
          f"{sum(bool(r.get('unexpected')) for r in summary)} unexpected counts")
    statistics_models.analyze(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output-dir", type=Path, help="new directory for independent reanalysis")
    args = parser.parse_args()
    target = args.output_dir or args.source
    if args.output_dir:
        target.mkdir(parents=True, exist_ok=False)
    for name in ["measurements", "summary", "controls", *statistics_models.HEADERS]:
        if (target / (name + ".csv")).exists():
            parser.error("results already exist; select a new --output-dir")
    aggregate(args.source, target)


if __name__ == "__main__":
    main()
