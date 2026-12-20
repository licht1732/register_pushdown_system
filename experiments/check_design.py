"""Check the generated graph constraints independently of measured timings."""
import argparse
import csv
import hashlib
import json
from collections import defaultdict
from pathlib import Path

from generate_cases import DEFAULT_DIR


def sections(path):
    result = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        line = line.split("#")[0].strip()
        if line.endswith(":"):
            rows = result[line[:-1]] = []
        elif line:
            rows.append(tuple(map(int, line.split())))
    return result


def require(condition, case):
    if not condition:
        raise ValueError(f"input check failed: {case}")


def check(generated, order):
    reference = {}
    layouts = defaultdict(set)
    identities = {}
    rows = []
    for entry in order:
        name, exp = entry["case"], entry["experiment"]
        path = (DEFAULT_DIR.parent.parent / "testdata" if exp == "existing" else generated) / name
        for part in ("rpds", "ra"):
            actual = hashlib.sha256((path / (part + ".txt")).read_bytes()).hexdigest()
            require(actual == entry[part + "_sha256"], name)
        rules, ra = (sections(path / file) for file in ("rpds.txt", "ra.txt"))
        identities[name] = rules, ra
        if exp == "existing":
            continue
        k, level = int(entry["k"]), int(entry["level"])
        require(all(t["number of registers"] == [(k,)] for t in (rules, ra)), name)
        require(rules["P"] == ra["P"], name)
        graph = (rules["P"], rules["Delta"], ra["Q"], ra["F"], ra["Delta"])
        # Compare all rule endpoints, stack selectors and RA guard positions across k.
        if exp == "C":
            require(reference.setdefault(entry["match_group"], graph) == graph, name)
            for table in (rules, ra):
                for index, *cycle in table["Phi"]:
                    for x in range(1, k + 1):
                        require(cycle[x-1] == k+x, name)
                        require(cycle[k+x-1] == (2*k+1 if x == index else x), name)
                    require(cycle[-1] == index, name)
        if exp == "A" or entry["series"] == "C_push":
            ends = set(ra["F"][0])
            first = {v for u, _, v in ra["Delta"] if u == 1}
            paths = {(u, v): g for u, g, v in ra["Delta"] if u in first}
            hits = frozenset((u, v) for (u, v), g in paths.items() if g == 2)
            require(len(ends) == 8 and len(paths) == len(first)*8, name)
            require(len(hits) == level and {v for u, v in hits} == ends, name)
            if exp == "A":
                masks = layouts[entry["series"], level, len(paths)]
                require(hits not in masks, name)
                masks.add(hits)
        elif exp == "B" or entry["series"] == "C_replace":
            root = ra["Delta"][0][0]
            nxt = {u: v for u, _, v, _, _ in rules["Delta"]}
            distances = defaultdict(int)
            require(set(nxt) == set(rules["P"][0]) - {root}, name)
            for u in nxt:
                seen = set()
                while u != root:
                    require(u not in seen, name)
                    seen.add(u)
                    u = nxt[u]
                distances[len(seen)] += 1
            require(max(distances) == level and len(distances) == level
                    and set(distances.values()) == {len(nxt)//level}, name)
        elif exp == "D":
            require(reference.setdefault("D", graph) == graph, name)
        rows.append(dict(case=name, experiment=exp, duplicate_of=entry.get("duplicate_of", ""),
                         design="ok"))
    for (_, level, full), masks in layouts.items():
        require(len(masks) == (1 if level == full else 5), "A layout count")
    for row in rows:
        if row["duplicate_of"]:
            require(identities[row["case"]] == identities[row["duplicate_of"]], row["case"])
    return rows


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("results", type=Path)
    cli.add_argument("--generated", type=Path, default=DEFAULT_DIR)
    args = cli.parse_args()
    rows = check(args.generated, json.loads((args.results / "order.json").read_text()))
    with (args.results / "design.csv").open("x", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["case", "experiment", "duplicate_of", "design"])
        writer.writeheader()
        writer.writerows(rows)
    print(f"{len(rows)} generated designs checked")
