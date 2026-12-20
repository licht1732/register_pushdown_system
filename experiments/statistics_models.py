"""Case-level fits and leave-one-design-out prediction for the pre* experiments.

All errors and centered R² use the original response scale, including the
log-log power fit. Each input contributes one median ratio. A cv_group, e.g.
all layouts for one (m, N), is always removed as a unit. The same refits give
approximate 95% delete-group jackknife intervals on coefficients.
"""

import argparse
import csv
from collections import defaultdict
from contextlib import ExitStack
from pathlib import Path

import numpy as np
from scipy.stats import rankdata, t


PREDICTORS = ("D", "D_unique", "N", "R", "M", "Wmax", "Wavg", "duplicate_rate",
              "final_nodes", "peak_nodes", "final_guards")
TIMING_PREDICTORS = ("final_guards", "N", "duplicate_rate", "M", "final_nodes", "peak_nodes")
NA = np.nan
KEYS = "subset group value"
ERRORS = "fitted_n r2 rmse cv_n cv_rmse cv_mae common_n common_rmse common_mae"
HEADERS = {
    "statistics": f"{KEYS} x y n groups pearson spearman slope intercept "
                  f"slope_ci_low slope_ci_high intercept_ci_low intercept_ci_high {ERRORS}",
    "models": f"{KEYS} model n groups a b a_ci_low a_ci_high b_ci_low b_ci_high {ERRORS}",
    "coefficients_by_k": f"{KEYS} k n groups a a_ci_low a_ci_high",
    "proportionality": f"{KEYS} n median q1 q3 minimum maximum cv cost_ratio_n cost_ratio_cv",
    "residuals": f"{KEYS} x y model case cv_group x_value observed fitted residual cv_fitted cv_residual",
}


def groups(rows):
    """Keep linked controls in their own series and count them once in pooled fits."""
    names = {row["case"] for row in rows}
    buckets = defaultdict(list)
    for row in rows:
        k, series = row["k"], row["series"]
        buckets["experiment", row["experiment"]].append(row)
        buckets["series", series].append(row)
        buckets["k_series", f"{k}|{series}"].append(row)
        if row.get("duplicate_of") in names:
            continue
        structure = row["rule_structure"]
        buckets["all", "all"].append(row)
        buckets["k", k].append(row)
        buckets["structure", structure].append(row)
        buckets["k_structure", f"{k}|{structure}"].append(row)
    for key, members in sorted(buckets.items()):
        yield ("all", *key), members
        reduced = [r for r in members if r["case"] != "thesis_experiment2"]
        if 0 < len(reduced) < len(members):
            yield ("without_thesis2", *key), reduced


def numbers(rows, name):
    return np.array([float(r[name]) if r[name] not in ("", "N/A") else NA for r in rows])


def correlation(x, y):
    if len(x) < 2 or not np.ptp(x) or not np.ptp(y):
        return NA
    return np.corrcoef(x, y)[0, 1]


def slope_intercept(x, y, origin):
    if origin:
        norm = x @ x
        return (x @ y / norm, 0.) if norm else (NA, NA)
    if len(x) < 2 or not np.ptp(x):
        return NA, NA
    dx = x - x.mean()
    slope = dx @ (y - y.mean()) / (dx @ dx)
    return slope, y.mean() - slope * x.mean()


def fit(x, y, cluster, model):
    """Return coefficients, intervals, fitted values and out-of-fold predictions."""
    power = model == "power"
    if power:
        x, y = np.log(x), np.log(y)
    origin = model == "proportional"
    left_out = np.unique(cluster)
    n = len(left_out)
    intervals = np.full((2, 2), NA)
    cv = np.full(len(x), NA)
    params = slope_intercept(x, y, origin)
    fitted = params[0] * x + params[1]
    if np.isfinite(params[0]) and n >= 2:
        refits = []
        for label in left_out:
            test = cluster == label
            a, b = slope_intercept(x[~test], y[~test], origin)
            refits.append((a, b))
            cv[test] = a * x[test] + b
        if n >= 3 and np.all(np.isfinite(refits)):
            # sqrt((G-1)/G * sum((theta_g - mean(theta_g))²))
            se = np.sqrt(n - 1) * np.std(refits, axis=0)
            half = t.ppf(.975, n - 1) * se
            intervals = np.column_stack((params - half, params + half))
            if origin:
                intervals[1] = NA
    if power:
        # log S = b log D + log a. Report a and its interval on the original scale.
        with np.errstate(over="ignore"):
            params = np.exp(params[1]), params[0]
            intervals = np.array([np.exp(intervals[1]), intervals[0]])
            fitted, cv = np.exp(fitted), np.exp(cv)
    return (*params, *intervals.ravel()), fitted, cv


def errors(y, fitted, cv, common):
    def score(pred, mask):
        error = y[mask] - pred[mask]
        if not len(error):
            return 0, NA, NA
        return len(error), np.sqrt(np.mean(error**2)), np.mean(np.abs(error))

    mask = np.isfinite(fitted)
    n, rmse, _ = score(fitted, mask)
    r2 = 1 - rmse**2 / np.var(y[mask]) if n and np.ptp(y[mask]) else NA
    return n, r2, rmse, *score(cv, np.isfinite(cv)), *score(cv, common)


def ratio_stats(rows):
    d, s = numbers(rows, "D"), numbers(rows, "S")
    ce, cb = numbers(rows, "C_explicit"), numbers(rows, "C_bdd")
    with np.errstate(divide="ignore", invalid="ignore"):
        a, cost = s / d, ce / cb
    a, cost = a[np.isfinite(a)], cost[np.isfinite(cost)]

    def variation(v):
        return np.std(v, ddof=1) / v.mean() if len(v) > 1 and v.mean() else NA

    quantiles = np.quantile(a, [.5, .25, .75, 0, 1]) if len(a) else [NA] * 5
    return len(a), *quantiles, variation(a), len(cost), variation(cost)


def analyze_group(write, key, rows):
    write("proportionality", *key, *ratio_stats(rows))
    cases = np.array([r["case"] for r in rows])
    clusters = np.array([r.get("cv_group") or r["case"] for r in rows])
    k = np.array([r["k"] for r in rows])

    def residuals(x_name, y_name, model, valid, x, y, fitted, cv):
        for values in zip(cases[valid], clusters[valid], x, y, fitted, y - fitted, cv, y - cv):
            write("residuals", *key, x_name, y_name, model, *values)

    def speedup_models(x, y, valid, linear):
        """Fit all four models, keeping D=0 except for the log-log model."""
        cluster, registers = clusters[valid], k[valid]
        fits = {"proportional": fit(x, y, cluster, "proportional"), "linear": linear}
        positive = (x > 0) & (y > 0)
        params, pred, held = fit(x[positive], y[positive], cluster[positive], "power")
        fitted, cv = np.full(len(x), NA), np.full(len(x), NA)
        fitted[positive], cv[positive] = pred, held
        fits["power"] = params, fitted, cv
        fitted, cv = np.full(len(x), NA), np.full(len(x), NA)
        for reg in np.unique(registers):
            sub = registers == reg
            params, fitted[sub], cv[sub] = fit(x[sub], y[sub], cluster[sub], "proportional")
            write("coefficients_by_k", *key, reg, sub.sum(), len(np.unique(cluster[sub])),
                  params[0], params[2], params[3])
        fits["by_k"] = (NA,) * 6, fitted, cv
        common = np.logical_and.reduce([np.isfinite(f[2]) for f in fits.values()])
        for name, (params, fitted, cv) in fits.items():
            mask = positive if name == "power" else np.ones(len(y), dtype=bool)
            write("models", *key, name, mask.sum(), len(np.unique(cluster[mask])),
                  *params, *errors(y, fitted, cv, common))
            if name != "linear":  # Linear D vs S is already saved below.
                residuals("D", "S", name, valid, x, y, fitted, cv)

    targets = {"S": PREDICTORS}
    if all(r["experiment"] == "D" for r in rows):
        targets.update(explicit_saturation_ms=TIMING_PREDICTORS, bdd_saturation_ms=TIMING_PREDICTORS)
    for y_name, predictors in targets.items():
        y_all = numbers(rows, y_name)
        results = []
        common = np.ones(len(rows), dtype=bool)
        for x_name in predictors:
            x_all = numbers(rows, x_name)
            valid = np.isfinite(x_all) & np.isfinite(y_all)
            x, y, cluster = x_all[valid], y_all[valid], clusters[valid]
            linear = fit(x, y, cluster, "linear")
            params, fitted, cv = linear
            if x_name == "D" and y_name == "S":
                speedup_models(x, y, valid, linear)
            residuals(x_name, y_name, "linear", valid, x, y, fitted, cv)
            if np.isfinite(cv).any():
                common &= valid
                common[valid] &= np.isfinite(cv)
            results.append((x_name, valid, x, y, cluster, params, fitted, cv))
        # Common comparison set excludes predictors with no estimable folds.
        for x_name, valid, x, y, cluster, params, fitted, cv in results:
            write("statistics", *key, x_name, y_name, len(x), len(np.unique(cluster)),
                  correlation(x, y), correlation(rankdata(x), rankdata(y)), *params,
                  *errors(y, fitted, cv, common[valid] & np.isfinite(cv)))


def analyze(output_dir):
    root = Path(output_dir)
    with (root / "summary.csv").open(encoding="utf-8-sig", newline="") as f:
        rows = [r for r in csv.DictReader(f) if r["status"] == "ok"]
    with ExitStack() as stack:
        writers = {}
        for name, header in HEADERS.items():
            file = stack.enter_context((root / f"{name}.csv").open("x", encoding="utf-8", newline=""))
            writers[name] = csv.writer(file)
            writers[name].writerow(header.split())

        def write(table, *fields):
            writers[table].writerow(v if isinstance(v, str) or np.isfinite(v) else "N/A"
                                    for v in fields)

        for key, members in groups(rows):
            analyze_group(write, key, members)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_dir", type=Path)
    analyze(parser.parse_args().output_dir)
