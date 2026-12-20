"""Generate reproducible pre* experiments A–D in the existing thesis file format."""

import argparse
import csv
import math
import random
from collections import Counter
from pathlib import Path


DEFAULT_DIR = Path(__file__).resolve().parent / "generated_cases"
ENDPOINTS = 8


def guard(k, top, free=0):
    """One-based cycles. All inputs are distinct, x_top equals the stack top.

    The last 'free' outputs are fresh, distinct singletons. Each other output
    belongs to the same class as its corresponding input.
    """
    if not 1 <= top <= k - free:
        raise ValueError("stack top must be a preserved register")
    successors = list(range(2 * k + 2))
    for i in range(1, k - free + 1):
        successors[i], successors[k + i] = k + i, i
    successors[k + top], successors[2 * k + 1] = 2 * k + 1, top
    return successors[1:]


def line(values):
    return " ".join(map(str, values))


def encode(k, controls, edges, guards, *, states=None, accepting=None):
    sections = [f"number of registers:\n{k}"]
    if states is not None:
        sections.append("Q:\n" + line(states))
    sections.append("P:\n" + line(controls))
    if accepting is not None:
        sections.append("F:\n" + line(accepting))
    sections.append("Delta:\n" + "\n".join(map(line, edges)))
    sections.append("Phi:\n" + "\n".join(line([i, *g]) for i, g in enumerate(guards, 1)))
    return "\n\n".join(sections) + "\n"


def push_layouts(seed, middle, levels, count):
    """Grow each mask monotonically from one successful path per endpoint.

    Distinct masks are required at every non-full level. The complete mask
    has only one possible placement and is emitted just once.
    """
    rng = random.Random(f"{seed}:push:{middle}")
    size = middle * ENDPOINTS
    seen = {n: set() for n in levels if n < size}
    for layout in range(1, count + 1):
        while True:
            required = [rng.randrange(middle) * ENDPOINTS + j for j in range(ENDPOINTS)]
            others = [i for i in range(size) if i not in required]
            rng.shuffle(others)
            order = required + others
            masks = {n: frozenset(order[:n]) for n in levels}
            if all(masks[n] not in used for n, used in seen.items()):
                break
        for n, used in seen.items():
            used.add(masks[n])
        for n, mask in masks.items():
            if n < size or layout == 1:
                yield n, layout, mask


def push(k, middle, mask):
    controls = range(2)
    endpoints = range(2 + middle, 2 + middle + ENDPOINTS)
    first = guard(k, 1)
    rpds = encode(k, controls, [(0, 1, 1, 1, 2)], [first])
    edges = [(1, 1, 2 + i) for i in range(middle)]
    for i in range(middle):
        for j, end in enumerate(endpoints):
            phi = 2 if i * ENDPOINTS + j in mask else 1
            edges.append((2 + i, phi, end))
    ra = encode(k, controls, edges, [first, guard(k, 2)],
                states=range(endpoints.stop), accepting=endpoints)
    return rpds, ra


def replace(k, n, depth):
    """Equal-width layers lead to the sole source n of the input RA."""
    width = n // depth
    controls = range(n + 1)
    rules = [(i, 1, min(i + width, n), 1, 0) for i in range(n)]
    guards = [guard(k, 1)]
    rpds = encode(k, controls, rules, guards)
    ra = encode(k, controls, [(n, 1, n + 1)], guards,
                states=range(n + 2), accepting=[n + 1])
    return rpds, ra


def guard_family(k, free, update):
    """Same graph as k5_guard_free*. Optionally refresh x_k in replace."""
    controls = range(3)
    rpds = encode(k, controls, [(0, 1, 2, 1, 2), (1, 2, 0, 2, 0)],
                  [guard(k, 2, free), guard(k, 2, int(update))])
    ra = encode(k, controls, [(2, 1, 3), (3, 2, 4)],
                [guard(k, 1, free), guard(k, 2)], states=range(5), accepting=[4])
    return rpds, ra


def guard_counts(free, update):
    # Each push result is a partial matching of two sets of f registers.
    # With x_k refreshed in replace, each unmatched output may match the
    # original x_k, or none may match it. All distinct matchings still occur.
    pushes = replacements = 0
    for matched in range(free + 1):
        ways = math.comb(free, matched) ** 2 * math.factorial(matched)
        pushes += ways
        replacements += ways * (1 + free - matched if update else 1)
    return pushes + replacements, 2 * pushes


def generate(root, seed, registers):
    root.mkdir(parents=True, exist_ok=False)
    rows = []

    def save(series, k, level, files, candidates, added, initial, rounds,
             *, layout=1, match_group="", duplicate_of=""):
        name = f"{series}_k{k}_v{level}_p{layout}"
        directory = root / name
        directory.mkdir()
        for filename, data in zip(("rpds.txt", "ra.txt"), files):
            (directory / filename).write_bytes(data.encode("ascii"))
        rows.append(dict(case=name, experiment=series[0], series=series, k=k,
                         level=level, layout=layout, expected_N=candidates,
                         expected_U=added, expected_M=initial + added,
                         match_group=match_group, expected_R=rounds, seed=seed,
                         duplicate_of=duplicate_of))

    if 2 in registers:
        for middle in (4, 8, 16, 32, 64):
            levels = [n * middle // 4 for n in range(8, 33, 2)]
            for n, layout, mask in push_layouts(seed, middle, levels, 5):
                duplicate = ""
                if middle == 4 and n == 32:
                    duplicate = "k2_push_all"
                elif middle == 4 and mask == set(range(24, 32)):
                    duplicate = "k2_push_quarter"
                save(f"A_m{middle}", 2, n, push(2, middle, mask), n, ENDPOINTS,
                     middle * (ENDPOINTS + 1), 2, layout=layout, duplicate_of=duplicate)

    if 1 in registers:
        for n in (16, 32, 64, 128, 256):
            for exponent in range(n.bit_length()):
                depth = 2 ** exponent
                duplicate = {(16, 1): "k1_replace_fanin", (16, 16): "k1_replace_chain"}
                save(f"B_n{n}", 1, depth, replace(1, n, depth), n, n, 1, depth + 1,
                     duplicate_of=duplicate.get((n, depth), ""))

    # Separate scales prevent exact input overlap between A/B and C.
    for n, _, mask in push_layouts(seed, 6, range(8, 49, 4), 1):
        for k in registers:
            if k >= 2:
                save("C_push", k, n, push(k, 6, mask), n, ENDPOINTS,
                     6 * (ENDPOINTS + 1), 2, match_group=f"push_{n}")
    for depth in (1, 2, 3, 4, 6, 8, 12, 24):
        for k in registers:
            save("C_replace", k, depth, replace(k, 24, depth), 24, 24, 1, depth + 1,
                 match_group=f"replace_{depth}")

    for k in registers:
        if k < 3:
            continue
        for free in range(k - 1):
            for update in (False, True):
                if update and not free:
                    continue
                candidates, added = guard_counts(free, update)
                duplicate = f"k5_guard_free{free}" if k == 5 and not update else ""
                save("D_update" if update else "D", k, free, guard_family(k, free, update),
                     candidates, added, 2, 3, duplicate_of=duplicate)

    with (root / "manifest.csv").open("x", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_DIR,
                        help="new directory for generated inputs and manifest.csv")
    parser.add_argument("--seed", type=int, default=20261116)
    parser.add_argument("--registers", type=int, nargs="+", choices=range(1, 7),
                        default=list(range(1, 7)), help="generate only cases at these k values")
    args = parser.parse_args()
    if args.output_dir.exists():
        parser.error("choose a new --output-dir to preserve existing inputs")
    rows = generate(args.output_dir, args.seed, sorted(set(args.registers)))
    print(f"{len(rows)} cases in {args.output_dir}")
    print(dict(Counter(row["experiment"] for row in rows)))


if __name__ == "__main__":
    main()
