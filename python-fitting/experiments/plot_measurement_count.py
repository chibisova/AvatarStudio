"""
Report figure for the measurement-count experiment.

Reads measurement_count.csv (noise 0 cm) and measurement_count_noise1cm.csv
(noise 1 cm) from results/, runs no fits, and writes:
    measurement_count_figure.png / .pdf
    measurement_count_figure_table.csv / .md
    measurement_count_figure_caption.md          (captions for both figures)
    measurement_count_differences.png / .pdf     (Figure 2: paired differences)
    measurement_count_differences_table.csv / .md

Metric per (noise, method, K):
    mean(vertex_err_cm of method) / mean(vertex_err_cm of mean body) * 100
on the 25 report bodies, matched by body id. 95% interval: paired bootstrap
over bodies (5000 resamples, seed 0); each resample recomputes both means.

Run from the MHR directory:
    pixi run python ../python-fitting/experiments/plot_measurement_count.py
"""
import csv
from pathlib import Path

import numpy as np

RESULTS_DIR = Path(__file__).resolve().parent / "results"
INPUTS = {0.0: "measurement_count.csv", 1.0: "measurement_count_noise1cm.csv"}
OUTPUT = "measurement_count_figure"
OUTPUT2 = "measurement_count_differences"

K_LABELS = {
    3: "3\nbust, waist, hip",
    4: "4\n+thigh",
    5: "5\n+upper arm",
    6: "6\n+neck",
}
METHODS = {  # name: (legend label, marker, x shift)
    "noreg": ("No regularization", "s", -0.04),
    "ridge": ("Ridge (lam chosen per K)", "o", +0.04),
}
NUM_RESAMPLES = 5000
BOOTSTRAP_SEED = 0


def load_report_rows(path):
    with open(path) as f:
        rows = [r for r in csv.DictReader(f) if r["split"] == "report"]
    stopped = [r for r in rows if r["fit_stopped_by_failure"] != "False"]
    if stopped:
        for r in stopped:
            print(r)
        raise SystemExit(f"{path.name}: fits stopped by a failure (rows above)")
    for r in rows:
        r["vertex_err_cm"] = float(r["vertex_err_cm"])
    assert not np.isnan([r["vertex_err_cm"] for r in rows]).any(), f"NaN in {path.name}"
    return rows


def errors_by_body(rows, method, k=None):
    """Return ({body: vertex error}, lam) for one method (and K)."""
    group = [r for r in rows if r["method"] == method
             and (k is None or int(r["num_fit"]) == k)]
    lams = {float(r["lam"]) for r in group}
    assert len(lams) == 1, f"{method} K={k}: expected one lam, got {lams}"
    errors = {int(r["body"]): r["vertex_err_cm"] for r in group}
    assert len(errors) == len(group), f"{method} K={k}: duplicate body ids"
    return errors, lams.pop()


def load_noise(noise):
    """Per-body errors for one noise level, aligned by body id.

    Returns (base, errors, lams, resamples): base = mean-body errors,
    errors[(method, K)] = array, lams[(method, K)] = lam, resamples = one
    bootstrap draw of body indices shared by every term.
    """
    rows = load_report_rows(RESULTS_DIR / INPUTS[noise])
    baseline, _ = errors_by_body(rows, "mean")
    bodies = sorted(baseline)
    errors, lams = {}, {}
    for method in METHODS:
        for k in K_LABELS:
            by_body, lams[method, k] = errors_by_body(rows, method, k)
            assert sorted(by_body) == bodies, f"{method} K={k}: body ids differ"
            errors[method, k] = np.array([by_body[b] for b in bodies])
    resamples = np.random.default_rng(BOOTSTRAP_SEED).integers(
        0, len(bodies), size=(NUM_RESAMPLES, len(bodies)))
    return np.array([baseline[b] for b in bodies]), errors, lams, resamples


def compute_table():
    table = []
    for noise in INPUTS:
        base, errors, lams, resamples = load_noise(noise)
        for method in METHODS:
            for k in K_LABELS:
                err, lam = errors[method, k], lams[method, k]
                boot = 100 * err[resamples].mean(axis=1) / base[resamples].mean(axis=1)
                low, high = np.percentile(boot, [2.5, 97.5])
                table.append({
                    "noise_cm": noise, "K": k, "method": method, "lam": lam,
                    "value_pct": 100 * err.mean() / base.mean(),
                    "ci_low_pct": low, "ci_high_pct": high, "num_bodies": len(base),
                })
    return table


# Figure 2: paired differences on the same bodies.
ADDED = {4: "+thigh", 5: "+upper arm", 6: "+neck"}   # K: measurement added to K-1


def compute_differences():
    """Paired differences in percentage points of mean-body error."""
    from scipy.stats import wilcoxon
    table = []
    for noise in INPUTS:
        base, errors, lams, resamples = load_noise(noise)
        comparisons = [("added", ADDED[k], ("ridge", k), ("ridge", k - 1)) for k in ADDED]
        comparisons += [("ridge_vs_noreg", f"K={k}", ("ridge", k), ("noreg", k))
                        for k in K_LABELS]
        for panel, label, a, b in comparisons:
            diff = errors[a] - errors[b]
            boot = 100 * diff[resamples].mean(axis=1) / base[resamples].mean(axis=1)
            low, high = np.percentile(boot, [2.5, 97.5])
            table.append({
                "noise_cm": noise, "panel": panel, "label": label,
                "A": f"{a[0]} K={a[1]} lam={lams[a]:g}",
                "B": f"{b[0]} K={b[1]} lam={lams[b]:g}",
                "diff_pts": 100 * diff.mean() / base.mean(),
                "ci_low_pts": low, "ci_high_pts": high,
                "diff_cm": diff.mean(), "wilcoxon_p": wilcoxon(diff).pvalue,
                "num_bodies": len(diff),
            })
    return table


def save_difference_table(table):
    with open(RESULTS_DIR / f"{OUTPUT2}_table.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(table[0]))
        writer.writeheader()
        writer.writerows(table)

    lines = ["| noise (cm) | comparison | A | B | A - B (pts) | 95% CI low | 95% CI high "
             "| A - B (cm) | Wilcoxon p | bodies |", "|" + "---|" * 10]
    for r in table:
        lines.append(f"| {r['noise_cm']:g} | {r['label']} | {r['A']} | {r['B']} "
                     f"| {r['diff_pts']:+.2f} | {r['ci_low_pts']:+.2f} | {r['ci_high_pts']:+.2f} "
                     f"| {r['diff_cm']:+.4f} | {r['wilcoxon_p']:.3g} | {r['num_bodies']} |")
    markdown = "\n".join(lines) + "\n"
    (RESULTS_DIR / f"{OUTPUT2}_table.md").write_text(markdown)
    return markdown


def save_difference_figure(table):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    rows_spec = [("added", "Ridge: change when one\nmeasurement is added\n"
                           "(pts, lower is better)"),
                 ("ridge_vs_noreg", "Ridge minus no\nregularization\n(pts, lower is better)")]
    fig, axes = plt.subplots(2, 2, figsize=(7, 5.2))
    for row, (panel, ylabel) in enumerate(rows_spec):
        points = [r for r in table if r["panel"] == panel]
        low = min(0, min(r["ci_low_pts"] for r in points))
        high = max(0, max(r["ci_high_pts"] for r in points))
        margin = 0.1 * (high - low)
        for col, noise in enumerate(INPUTS):
            ax = axes[row, col]
            group = [r for r in points if r["noise_cm"] == noise]
            x = np.arange(len(group))
            y = np.array([r["diff_pts"] for r in group])
            yerr = [y - [r["ci_low_pts"] for r in group], [r["ci_high_pts"] for r in group] - y]
            ax.errorbar(x, y, yerr=yerr, fmt="none", ecolor="#2a6fdb", elinewidth=1, capsize=3)
            for xi, r in zip(x, group):
                excludes_zero = r["ci_high_pts"] < 0 or r["ci_low_pts"] > 0
                ax.plot(xi, r["diff_pts"], "o", markersize=6, color="#2a6fdb",
                        markerfacecolor="#2a6fdb" if excludes_zero else "white")
            ax.axhline(0, ls="--", lw=1, color="#666666")
            ax.set_xticks(x, [r["label"] for r in group], fontsize=8)
            ax.set_xlim(-0.5, len(group) - 0.5)
            ax.set_ylim(low - margin, high + margin)
            ax.grid(True, axis="y", alpha=0.25)
            ax.spines[["top", "right"]].set_visible(False)
            if row == 0:
                ax.set_title(f"Tape noise {noise:g} cm", fontsize=10)
            if col == 0:
                ax.set_ylabel(ylabel, fontsize=8)
    from matplotlib.lines import Line2D
    fig.legend(handles=[
        Line2D([], [], marker="o", ls="none", color="#2a6fdb", label="95% CI excludes 0"),
        Line2D([], [], marker="o", ls="none", color="#2a6fdb", markerfacecolor="white",
               label="95% CI includes 0")],
        loc="lower center", ncol=2, frameon=False, fontsize=8)
    fig.tight_layout(rect=(0, 0.05, 1, 1))
    for ext in ("png", "pdf"):
        fig.savefig(RESULTS_DIR / f"{OUTPUT2}.{ext}", dpi=200)


def save_table(table):
    with open(RESULTS_DIR / f"{OUTPUT}_table.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(table[0]))
        writer.writeheader()
        writer.writerows(table)

    lines = ["| noise (cm) | K | method | lam | % of mean-body error | 95% CI low "
             "| 95% CI high | bodies |", "|---|---|---|---|---|---|---|---|"]
    for r in table:
        lam = f"{r['lam']:g}" if r["method"] == "ridge" else "-"
        lines.append(f"| {r['noise_cm']:g} | {r['K']} | {r['method']} | {lam} "
                     f"| {r['value_pct']:.1f} | {r['ci_low_pct']:.1f} "
                     f"| {r['ci_high_pct']:.1f} | {r['num_bodies']} |")
    markdown = "\n".join(lines) + "\n"
    (RESULTS_DIR / f"{OUTPUT}_table.md").write_text(markdown)
    return markdown


def save_figure(table):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    low = min(r["ci_low_pct"] for r in table)
    high = max(r["ci_high_pct"] for r in table)
    margin = 0.08 * (high - low)

    fig, axes = plt.subplots(1, 2, figsize=(7, 3.2), sharey=True)
    for ax, noise in zip(axes, INPUTS):
        for method, (label, marker, shift) in METHODS.items():
            rows = [r for r in table if r["noise_cm"] == noise and r["method"] == method]
            x = np.array([r["K"] for r in rows]) + shift
            y = np.array([r["value_pct"] for r in rows])
            yerr = [y - [r["ci_low_pct"] for r in rows], [r["ci_high_pct"] for r in rows] - y]
            ax.errorbar(x, y, yerr=yerr, marker=marker, markersize=5, lw=1.5,
                        capsize=3, elinewidth=1, color="black" if method == "noreg" else "#2a6fdb",
                        markerfacecolor="white" if method == "noreg" else None,
                        label=label)
        ax.set_title(f"Tape noise {noise:g} cm", fontsize=10)
        ax.set_xticks(list(K_LABELS), list(K_LABELS.values()), fontsize=7.5)
        ax.set_xlim(2.7, 6.3)
        ax.set_ylim(low - margin, high + margin)
        ax.grid(True, axis="y", alpha=0.25)
        ax.spines[["top", "right"]].set_visible(False)
        ax.set_xlabel("Number of measurements fitted (K)", fontsize=8.5)
    axes[0].set_ylabel("Full-mesh error (% of mean-body error)", fontsize=8.5)
    axes[1].legend(frameon=False, fontsize=8)
    fig.tight_layout()
    for ext in ("png", "pdf"):
        fig.savefig(RESULTS_DIR / f"{OUTPUT}.{ext}", dpi=200)
    return low - margin


CAPTION = """**Figure.** Full-mesh error of the fitted MHR body as a percentage of the
mean-body error, against the number of tape measurements fitted (K).
Left: exact measurements; right: Gaussian noise (sigma = 1 cm) added to
the fitted measurements. Values are means over the same 25 report bodies,
which are synthetic bodies sampled from the MHR identity shape space
(not real people). Measurements are added in the order shown under each
tick. Ridge lam is chosen per K on 25 other bodies (the selection split).
Error bars are 95% bootstrap intervals over bodies (5000 resamples; the
method and mean-body means are recomputed on the same resample). The
figure shows how much shape the measurements determine inside the model;
it does not measure accuracy on real people.

Note: the Figure 1 bars show the spread between bodies, and they overlap
across K because bodies differ from each other. The y-axis of Figure 1
starts at about {y_min:.0f}%, not 0.

**Figure 2.** Paired differences on the same 25 report bodies, in
percentage points of mean-body error (negative = lower error). Top: change
in ridge error when one measurement is added (K minus K-1). Bottom: ridge
minus no regularization at each K. Each difference is the mean per-body
difference divided by the mean mean-body error. Error bars are 95%
bootstrap intervals over bodies (5000 resamples, one draw shared by all
terms). Filled markers: interval excludes 0; open markers: it does not.
Because both terms use the same bodies, Figure 2 removes the
body-to-body spread that makes the Figure 1 bars overlap. These are
synthetic MHR bodies; the figure does not measure accuracy on real people.
"""


def main():
    table = compute_table()
    print(save_table(table))
    y_min = save_figure(table)
    differences = compute_differences()
    print(save_difference_table(differences))
    save_difference_figure(differences)
    (RESULTS_DIR / f"{OUTPUT}_caption.md").write_text(CAPTION.format(y_min=y_min))
    for name, suffixes in [(OUTPUT, (".png", ".pdf", "_table.csv", "_table.md", "_caption.md")),
                           (OUTPUT2, (".png", ".pdf", "_table.csv", "_table.md"))]:
        for suffix in suffixes:
            print(RESULTS_DIR / f"{name}{suffix}")


if __name__ == "__main__":
    main()
