"""Draw the pre* experiment figures from one case-level summary.csv."""

import argparse
import csv
import math
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.lines import Line2D
from matplotlib.ticker import FuncFormatter, MaxNLocator, PercentFormatter
import numpy as np


INK = "#172e43"
GREY = "#536678"
BLUE, ORANGE = "#176b9a", "#bd5120"
COLORS = (BLUE, ORANGE, "#00816b", "#8652a2", "#58647b")
EXPERIMENTS = {
    "A": ("A  Push paths", COLORS[0], "o"),
    "B": ("B  Replace depth", COLORS[1], "s"),
    "C": ("C  Registers", COLORS[2], "^"),
    "D": ("D  Guards", COLORS[3], "D"),
    "existing": ("Existing", COLORS[4], "X"),
}
SPEED = "Saturation speedup  S  (×)"
DENSITY = "Candidates per BDD round  D = N / R"
PARITY = "S > 1 favors BDD. The dashed line marks equal times."
PHASES = ("explicit_saturation_ms", "bdd_saturation_ms")

matplotlib.rcParams.update({
    "font.size": 10, "text.color": INK, "axes.labelcolor": INK, "axes.labelpad": 7,
    "axes.edgecolor": "#9caaba", "axes.linewidth": .7, "axes.titleweight": "bold",
    "axes.spines.top": False, "axes.spines.right": False, "axes.axisbelow": True,
    "axes.titlesize": 11, "axes.titlepad": 9, "axes.grid": True,
    "grid.color": "#dae3e9", "grid.linewidth": .65,
    "xtick.color": GREY, "ytick.color": GREY, "xtick.labelsize": 9, "ytick.labelsize": 9,
    "legend.frameon": False, "legend.fontsize": 9, "legend.columnspacing": 1.6,
    "pdf.fonttype": 42, "ps.fonttype": 42, "savefig.dpi": 300,
})


def values(rows, key):
    return np.array([float(row[key]) if row[key] not in ("", "N/A") else np.nan
                     for row in rows], dtype=float)


def subset(rows, key, value):
    return [row for row in rows if row[key] == value]


def key_line(label, color, marker=None, line="-"):
    return Line2D([], [], label=label, color=color, marker=marker, ms=6, ls=line, lw=1.5)


def experiment_key(rows):
    return [key_line(label, color, marker, "none")
            for name, (label, color, marker) in EXPERIMENTS.items()
            if subset(rows, "experiment", name)]


def canvas(title, subtitle, handles, rows=1, cols=1, size=(9.2, 5.8), **kwargs):
    """Reserve fixed physical margins so headings stay outside the data panels."""
    w, h = size
    fig, axes = plt.subplots(rows, cols, figsize=size, squeeze=False, **kwargs)
    fig.subplots_adjust(left=.94/w, right=1-.34/w, top=1-1.39/h, bottom=.98/h,
                        wspace=.18, hspace=.32)
    fig.text(.42/w, 1-.13/h, title, fontsize=16, weight="bold", va="top")
    fig.text(.42/w, 1-.47/h, subtitle, fontsize=10, color=GREY, va="top")
    if handles:
        fig.legend(handles=handles, loc="upper center", bbox_to_anchor=(.5, 1-.72/h),
                   ncol=len(handles), borderaxespad=0, handletextpad=.45, handlelength=1.7)
    return fig, axes


def save(fig, folder, stem, note):
    fig.text(.42/fig.get_figwidth(), .11/fig.get_figheight(), note, fontsize=8.5,
             color=GREY, va="bottom")
    for ext in ("pdf", "png"):
        fig.savefig(folder / f"{stem}.{ext}", facecolor="white")
    plt.close(fig)


def log_axis(ax, axis, data):
    """Preserve zero with a linear first interval, including D=0 and empty queues."""
    data = np.asarray(data)
    data = data[np.isfinite(data)]
    if not data.size or not np.any(data > 0):
        return
    if data.min() <= 0:
        threshold = min(1., data[data > 0].min())
        getattr(ax, f"set_{axis}scale")("symlog", linthresh=threshold)
        ticks = [0, *10.**np.arange(math.ceil(math.log10(threshold)), math.log10(data.max())+.01)]
        getattr(ax, f"set_{axis}ticks")(ticks)
        getattr(ax, axis+"axis").set_major_formatter(FuncFormatter(lambda x, _: f"{x:g}"))
    else:
        getattr(ax, f"set_{axis}scale")("log")


def parity(ax):
    ax.axhline(1, color=INK, ls=(0, (4, 3)), lw=1.15, zorder=1)


def dots(ax, rows, x, y):
    for group, (_, color, marker) in EXPERIMENTS.items():
        members = subset(rows, "experiment", group)
        ax.scatter(values(members, x), values(members, y), marker=marker, c=color,
                   s=27 if group != "existing" else 47, edgecolors="white",
                   linewidths=.35, alpha=.68 if group == "A" else .87, zorder=3)


def sample_note(rows, x, y):
    valid = np.isfinite(values(rows, x)) & np.isfinite(values(rows, y))
    return f"Distinct inputs shown: {valid.sum()}.  Undefined pairs: {(~valid).sum()}."


def scatter_plots(rows, folder):
    plots = [
        ("01_density", "Candidates per round and saturation speedup", "D", DENSITY, "S"),
        ("04_proportionality", "Does speedup grow in proportion to D?", "D", DENSITY, "a"),
        ("05_final_size", "Final RA size and saturation speedup", "M", "Final RA transitions  M", "S"),
        ("06_duplicates", "Duplicate candidates and saturation speedup",
         "duplicate_rate", "Duplicate share  (N − U) / N", "S"),
        ("07_worklist", "Maximum queue size and saturation speedup",
         "Wmax", "Maximum worklist size  (items)", "S"),
        ("08_rounds", "Fixed-point iterations and saturation speedup",
         "R", "BDD saturation rounds  R", "S"),
    ]
    for stem, title, x, xlabel, y in plots:
        subtitle = PARITY if y == "S" else "A constant coefficient would form a horizontal band."
        fig, axes = canvas(title, subtitle, experiment_key(rows))
        ax = axes[0, 0]
        dots(ax, rows, x, y)
        xv, yv = values(rows, x), values(rows, y)
        if x == "duplicate_rate":
            ax.set_xlim(-.03, 1.03)
            ax.xaxis.set_major_formatter(PercentFormatter(1))
        else:
            log_axis(ax, "x", xv)
        log_axis(ax, "y", yv)
        if y == "S":
            parity(ax)
        ax.set(xlabel=xlabel, ylabel=SPEED if y == "S" else "S / D  (rounds per candidate)")
        note = sample_note(rows, x, y)
        if x == "D" and y == "S":
            valid = (xv > 0) & (yv > 0)
            if len(set(xv[valid])) > 1:
                b, log_a = np.polyfit(np.log(xv[valid]), np.log(yv[valid]), 1)
                grid = np.geomspace(xv[valid].min(), xv[valid].max(), 150)
                ax.plot(grid, np.exp(log_a)*grid**b, color=INK, lw=1.6, zorder=2)
                note += f"  Solid line shows log–log OLS for D, S > 0 (n = {valid.sum()})."
        if y == "a":
            note += "  S / D is undefined at D = 0."
        save(fig, folder, stem, note)


def facets(rows, folder, group):
    register = group == "k"
    labels = sorted({r[group] for r in rows}, key=int if register else str)
    cols = min(4 if register else 2, len(labels))
    nrows = math.ceil(len(labels)/cols)
    stem = "02_density_registers" if register else "03_density_rules"
    name = "register count" if register else "rule structure"
    fig, axes = canvas(f"Candidates per round and speedup by {name}", PARITY,
                       experiment_key(rows), nrows, cols, (11.6, 2.55*nrows+2.4),
                       sharex=True, sharey=True)
    for ax, label in zip(axes.flat, labels):
        group_rows = subset(rows, group, label)
        dots(ax, group_rows, "D", "S")
        parity(ax)
        head = f"k = {label}" if register else label.title()
        ax.set_title(f"{head}   ·   n = {len(group_rows)}")
        ax.tick_params(labelbottom=True)
    for ax in list(axes.flat)[len(labels):]:
        ax.set_axis_off()
    log_axis(axes[0, 0], "x", values(rows, "D"))
    log_axis(axes[0, 0], "y", values(rows, "S"))
    fig.supylabel(SPEED, x=.021, fontsize=10)
    fig.supxlabel(DENSITY, y=.46/fig.get_figheight(), fontsize=10)
    save(fig, folder, stem, sample_note(rows, "D", "S") + "  All panels share the same scales.")


def cost_plots(rows, folder):
    for stem, y, title, label in [
            ("09_candidate_cost", "C_explicit", "Explicit saturation time per candidate",
             "Median explicit saturation / N  (µs per candidate)"),
            ("10_round_cost", "C_bdd", "BDD saturation time per round",
             "Median BDD saturation / R  (µs per round)")]:
        fig, axes = canvas(title, "Each point divides a case median by its count. Bars mark group medians.",
                           experiment_key(rows))
        ax = axes[0, 0]
        ks = sorted({int(r["k"]) for r in rows})
        for i, (group, (_, color, marker)) in enumerate(EXPERIMENTS.items()):
            members = subset(rows, "experiment", group)
            for k in ks:
                data = 1000 * values(subset(members, "k", str(k)), y)
                data = data[np.isfinite(data)]
                if data.size:
                    x = k + (i-2)*.15
                    ax.scatter(np.full_like(data, x), data, s=20, c=color, marker=marker,
                               alpha=.54, linewidths=.25, edgecolors="white")
                    ax.hlines(np.median(data), x-.062, x+.062, color=INK, lw=2, zorder=4)
        log_axis(ax, "y", 1000*values(rows, y))
        ax.set(xlabel="Registers  k", ylabel=label, xticks=ks, xlim=(min(ks)-.5, max(ks)+.5))
        save(fig, folder, stem, sample_note(rows, "k", y) + "  Groups are offset within each k.")


def paired_plots(rows, folder):
    fig, axes = canvas("BDD size and saturation time",
                       "The final graph represents the transition set. Peak allocation covers the entire CUDD manager.",
                       experiment_key(rows), cols=2, size=(10.5, 5.9), sharey=True)
    for ax, col, label in zip(axes[0], ("final_nodes", "peak_nodes"),
                              ("Final transition graph  (nodes)", "Peak allocated nodes")):
        dots(ax, rows, col, PHASES[1])
        log_axis(ax, "x", values(rows, col))
        ax.set_xlabel(label)
    log_axis(axes[0, 0], "y", values(rows, PHASES[1]))
    axes[0, 0].set_ylabel("Median BDD saturation time  (ms)")
    save(fig, folder, "11_bdd_nodes", f"{len(rows)} distinct inputs. Point overlap is possible.")

    fig, axes = canvas("Explicit and BDD elapsed time",
                       "Below the diagonal BDD is faster. Above the diagonal explicit is faster.",
                       experiment_key(rows), cols=2, size=(10.5, 6.7))
    for ax, key in zip(axes[0], ("saturation", "total")):
        x, y = f"explicit_{key}_ms", f"bdd_{key}_ms"
        dots(ax, rows, x, y)
        both = np.concatenate((values(rows, x), values(rows, y)))
        for axis in ("x", "y"):
            log_axis(ax, axis, both)
        ax.plot([both.min(), both.max()], [both.min(), both.max()], color=INK, lw=1.2, ls="--")
        ax.set_aspect("equal", adjustable="box")
        ax.set(xlabel="Explicit median  (ms)", title=key.capitalize())
    axes[0, 0].set_ylabel("BDD median  (ms)")
    save(fig, folder, "12_timing", f"{len(rows)} distinct inputs. Total time includes initialization, restoration if needed and cleanup.")


def trace(ax, rows, x, y, color, marker="o", line="-"):
    """Join inputs with the same design; never treat repeated timings as inputs."""
    ordered = sorted(rows, key=lambda row: float(row[x]))
    ax.plot(values(ordered, x), values(ordered, y), color=color, marker=marker, ls=line,
            lw=1.2, ms=4.4, mec="white", mew=.35)


def control_grid(rows, folder, exp):
    push = exp == "A"
    sizes = sorted({int(r["series"][3:]) for r in rows})
    legend = [key_line("Explicit time", BLUE, "o"), key_line("BDD time", ORANGE, "s")]
    if push:
        title = "A   Push paths at fixed input size within each column"
        subtitle = "Top: one curve per layout. Bottom: median time across layouts at each candidate count."
        legend = [key_line(f"Layout {i+1}", c, "o") for i, c in enumerate(COLORS)] + legend
        stem, x, xlabel = "13_A_paths", "N", "Generated candidates  N"
    else:
        title = "B   Replace depth at fixed rule count within each column"
        subtitle = "Each point is a different dependency depth. The horizontal axis uses observed BDD rounds."
        stem, x, xlabel = "14_B_depth", "R", "BDD saturation rounds  R"
    fig, axes = canvas(title, subtitle, legend, 2, len(sizes), size=(13.5, 6.7),
                       sharex="col", sharey="row")
    fig.subplots_adjust(hspace=.16)
    for col, size in enumerate(sizes):
        members = subset(rows, "series", ("A_m" if push else "B_n")+str(size))
        top, bottom = axes[:, col]
        levels = np.unique(values(members, x))
        parity(top)
        if push:
            top.set_title(f"{size} intermediates")
            full = [r for r in members if float(r[x]) == size*8]
            for i, color in enumerate(COLORS, 1):
                partial = [r for r in subset(members, "layout", str(i)) if r not in full]
                if partial:
                    trace(top, partial + full, x, "S", color)
            top.scatter(values(full, x), values(full, "S"), marker="s", s=25, color=INK, zorder=5)
            bottom.xaxis.set_major_locator(MaxNLocator(4, integer=True))
        else:
            top.set_title(f"{size} rules")
            trace(top, members, x, "S", INK)
            bottom.set_xscale("log", base=2)
            bottom.set_xticks(levels[::2], [str(int(t)) for t in levels[::2]])
            bottom.minorticks_off()
        for y, color, marker in zip(PHASES, (BLUE, ORANGE), ("o", "s")):
            medians = [np.median(values(members, y)[values(members, x) == level]) for level in levels]
            bottom.plot(levels, medians, color=color, marker=marker, ms=4.4, lw=1.3)
        bottom.tick_params(axis="x", labelsize=8)
        bottom.margins(x=.09)
    for ax, data, label in zip(axes[:, 0], (values(rows, "S"), np.concatenate(
            [values(rows, y) for y in PHASES])), (SPEED, "Saturation time  (ms)")):
        log_axis(ax, "y", data)
        ax.set_ylabel(label)
    fig.supxlabel(xlabel, y=.068, fontsize=10)
    note = "A filled square marks the only all-success layout, shared by every curve." if push else ""
    save(fig, folder, stem, f"{len(rows)} measured inputs. {note}  {PARITY}")


def register_grid(rows, folder):
    names = sorted({r["series"] for r in rows})
    fig, axes = canvas("C   Register count with matched paths or depth",
                       "Each curve keeps the graph and successful paths fixed across register counts.",
                       [], 3, len(names), (10.9, 8.7), sharex="col", sharey="row")
    fig.subplots_adjust(top=.845, right=.925, wspace=.29, hspace=.13)
    quantities = ("S", "C_explicit", "C_bdd")
    for col, name in enumerate(names):
        members = subset(rows, "series", name)
        push = name == "C_push"
        axes[0, col].set_title("Push   ·   color by N" if push else "Replace   ·   color by depth")
        levels = np.unique(values(members, "level"))
        colors = plt.get_cmap("viridis")(np.linspace(.07, .83, len(levels)))
        for level, color in zip(levels, colors):
            group = [r for r in members if int(r["level"]) == level]
            for ax, y in zip(axes[:, col], quantities):
                trace(ax, group, "k", y, color)
        parity(axes[0, col])
        axes[-1, col].set_xticks(np.unique(values(members, "k")))
        # Treat the design levels as categories so nearby depths remain legible.
        box = axes[0, col].get_position()
        base = axes[-1, col].get_position().y0
        bar = fig.add_axes([box.x1+.012, base, .012, box.y1-base])
        mappable = matplotlib.cm.ScalarMappable(
            norm=matplotlib.colors.Normalize(-.5, len(colors)-.5),
            cmap=matplotlib.colors.ListedColormap(colors))
        cb = fig.colorbar(mappable, cax=bar, ticks=np.arange(len(levels)))
        cb.set_ticklabels([str(int(t)) for t in levels])
    for ax, y, ylabel in zip(axes[:, 0], quantities,
            (SPEED, "Explicit  (ms / candidate)", "BDD  (ms / round)")):
        log_axis(ax, "y", values(rows, y))
        ax.set_ylabel(ylabel)
    fig.supxlabel("Registers  k", y=.05, fontsize=10)
    save(fig, folder, "15_C_registers",
         f"{len(rows)} measured inputs. Costs divide saturation medians by N or R.  {PARITY}")


def guard_grid(rows, folder):
    ks = sorted({int(r["k"]) for r in rows})
    legend = [key_line("Replace preserves registers", BLUE, "o"),
              key_line("Replace refreshes last register", ORANGE, "s")]
    fig, axes = canvas("D   Guard freedom at fixed rule structure",
                       "The same push and replace graph is used in each panel. The register count changes by column.",
                       legend, 3, len(ks), (11.4, 8.6), sharey="row", sharex="col")
    fig.subplots_adjust(hspace=.16)
    for col, k in enumerate(ks):
        members = subset(rows, "k", str(k))
        axes[0, col].set_title(f"k = {k}")
        parity(axes[0, col])
        for ax, y in zip(axes[:, col], ("S", *PHASES)):
            for series, color, marker in (("D", BLUE, "o"), ("D_update", ORANGE, "s")):
                trace(ax, subset(members, "series", series), "level", y, color, marker)
        axes[-1, col].set_xticks(np.unique(values(members, "level")))
        axes[-1, col].margins(x=.12)
    for ax, y, label in zip(axes[:, 0], ("S", *PHASES),
            (SPEED, "Explicit saturation  (ms)", "BDD saturation  (ms)")):
        log_axis(ax, "y", values(rows, y))
        ax.set_ylabel(label)
    fig.supxlabel("Registers updated to fresh values  f", fontsize=10, y=.05)
    save(fig, folder, "16_D_guards", f"{len(rows)} measured inputs. Times are per-case medians.  {PARITY}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path, help="directory containing summary.csv")
    parser.add_argument("--output-dir", type=Path, help="defaults to RESULTS/plots")
    args = parser.parse_args()
    with (args.results / "summary.csv").open(encoding="utf-8-sig", newline="") as source:
        rows = [r for r in csv.DictReader(source) if r["status"] == "ok"]
    if not rows:
        parser.error("no successful cases to plot")
    directory = args.output_dir or args.results / "plots"
    directory.mkdir(parents=True, exist_ok=True)
    if any(directory.glob("*.png")) or any(directory.glob("*.pdf")):
        parser.error("choose an empty --output-dir to preserve existing figures")

    # Match statistics_models.groups: retain shared controls inside their series.
    cases = {r["case"] for r in rows}
    pooled = [r for r in rows if r.get("duplicate_of") not in cases]
    scatter_plots(pooled, directory)
    for group in ("k", "rule_structure"):
        facets(pooled, directory, group)
    cost_plots(pooled, directory)
    paired_plots(pooled, directory)
    for exp in ("A", "B", "C", "D"):
        members = subset(rows, "experiment", exp)
        if members:
            if exp in ("A", "B"):
                control_grid(members, directory, exp)
            elif exp == "C":
                register_grid(members, directory)
            else:
                guard_grid(members, directory)
    print(f"{len(list(directory.glob('*.pdf')))} figures in PNG and PDF: {directory}")


if __name__ == "__main__":
    main()
