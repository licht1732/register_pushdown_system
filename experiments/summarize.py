"""Report observed median ratios and within-input variability, preserving run pairs."""
import argparse
from collections import defaultdict
from pathlib import Path

import numpy as np
from scipy.stats import spearmanr

from analyze_results import NA, read_csv, write_csv


def intervals(samples, rng, draws):
    # Resample matched measurement pairs within each execution order. The
    # benchmark's unit is still an input, never one of the repeated timings.
    n = len(samples)
    result = {}
    positions = np.arange(n)
    idx = np.hstack([rng.choice(part, size=(draws, len(part)), replace=True)
                     for part in (positions[::2], positions[1::2]) if len(part)])
    for name, phase in [("S", "saturation"), ("S_total", "total")]:
        def medians(side):
            data = np.array([float(r[f"{side}_{phase}_ms"]) for r in samples])
            return np.median(data[idx], axis=1)
        denominator = medians("bdd")
        if np.all(denominator > 0) and n > 2:
            lo, hi = np.quantile(medians("explicit") / denominator, [.025, .975])
        else:
            lo, hi = NA, NA
        result[name + "_low"] = lo
        result[name + "_high"] = hi
    return result


def summarize(path, seed, draws):
    by_case = defaultdict(list)
    for r in read_csv(path / "measurements.csv"):
        by_case[r["case"]].append(r)
    rows = read_csv(path / "summary.csv")
    ok = [r for r in rows if r["status"] == "ok"]
    rng = np.random.default_rng(seed)
    ci = []
    for r in ok:
        result = intervals(by_case[r["case"]], rng, draws)
        r.update(result)
        ci.append(dict(case=r["case"], S=r["S"], S_total=r["S_total"],
                       seed=seed, draws=draws, **result))
    write_csv(path / "intervals.csv", ci)
    names = {r["case"] for r in ok}
    unique = [r for r in ok if r.get("duplicate_of") not in names]
    text = ["# 実測結果一覧", "",
            f"測定完了 {len(ok)} / {len(rows)} 件。各入力の飽和時間の中央値を逐次版÷BDD版で比較した。",
            "全体では既存と同じ生成入力を重複集計しない。系列別にはそれぞれの実測を使う。",
            f"両実装のペアを順序別に保った再標本化を各入力で {draws} 回行った。"
            "「下限>1」は倍率の95%パーセンタイル区間の下限も1を超えた件数。"
            "同一測定内の揺れを表す目安で、独立再実験や多重比較調整を含まない。", "",
            "|対象|件数|S>1|下限>1|総時間で>1|下限>1|S中央値|DとのPearson|Spearman|",
            "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]

    def stat(label, group):
        def wins(key):
            return sum(r[key] != NA and float(r[key]) > 1 for r in group)
        valid = [(float(r["D"]), float(r["S"])) for r in group if NA not in (r["S"], r["D"])]
        med = [float(r["S"]) for r in group if r["S"] != NA]
        cor = "N/A|N/A"
        if valid:
            x, y = zip(*valid)
            if len(set(x)) > 1 and len(set(y)) > 1:
                cor = f"{np.corrcoef(x, y)[0, 1]:.4f}|{spearmanr(x,y).statistic:.4f}"
        speed = f"{np.median(med):.4f}" if med else NA
        text.append(f"|{label}|{len(group)}|{wins('S')}|{wins('S_low')}|"
                    f"{wins('S_total')}|{wins('S_total_low')}|{speed}|{cor}|")

    for label, group in [("全測定", ok), ("重複整理後", unique),
                         ("既存", [r for r in ok if r["experiment"] == "existing"])]:
        stat(label, group)
        stat(label+"（卒論実験2除外）", [r for r in group if r["case"] != "thesis_experiment2"])
    for key in ("experiment", "series"):
        for name in sorted({r[key] for r in ok if r[key] != "existing"}):
            stat(f"{key} {name}", [r for r in ok if r[key] == name])
    text += ["", "## 入力別の結果", "",
             "時間は各実装の飽和計算の中央値（ms）。区間は飽和倍率 S の95%区間。",
             "", "|ケース|k|N|R|U|M|D|逐次|BDD|S|区間|総時間倍率|",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|---:|"]
    for r in rows:
        name = r["case"]
        if r["status"] != "ok":
            text.append(f"|{name}|{r['status']}|")
            continue

        def fmt(k, digits=3):
            return format(float(r[k]), f".{digits}f") if r[k] != NA else NA

        text.append(f"|{name}|{r['k']}|{r['N']}|{r['R']}|{r['U']}|{r['M']}|{fmt('D')}|"
                    f"{fmt('explicit_saturation_ms',6)}|{fmt('bdd_saturation_ms',6)}|"
                    f"{fmt('S')}|{fmt('S_low')}–{fmt('S_high')}|{fmt('S_total')}|")
    with (path / "overview.md").open("x", encoding="utf-8") as output:
        output.write("\n".join(text) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    parser.add_argument("--seed", type=int, default=20261116)
    parser.add_argument("--draws", type=int, default=4000)
    args = parser.parse_args()
    summarize(args.results, args.seed, args.draws)
