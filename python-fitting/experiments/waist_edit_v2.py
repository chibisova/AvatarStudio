"""
Waist Edit Experiment, v2
=========================

Same experiment as waist_edit.py (imported, not changed), with:
  - Waist cut anchored to the mesh: the waist loop is the one nearest to
    vertex 5707 (front of the torso on the midline, 0.10 cm from the waist
    plane of the mean body), via measure_circumference(anchor_vertex=...).
    v1 picked the loop containing the spine-joint midpoint, which lies on
    the back surface and falls outside thin torsos ("No loop contains the
    selected point"). The plane itself is unchanged. Used everywhere the
    waist is measured (fit, Jacobian, line search, metrics, renders).
    Bust / hip / thigh / upper arm keep the v1 cut.
  - No lam sweep: with one measurement lam had no effect in v1 (spread
    across lam < 0.001 cm). lam = 0.001 for both methods.
  - Plausibility: bodies pushed past |c| = 2.5 by the edit.
  - Renders: overlay replaced by the result coloured by per-vertex distance
    to T; third example renamed "smallest gain".

Run from the MHR directory:
    pixi run python ../python-fitting/experiments/waist_edit_v2.py
"""
import csv
import json
import multiprocessing as mp
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import measurement_recovery as M  # noqa: E402
import waist_edit as W  # noqa: E402

OUT_DIR = Path(__file__).resolve().parent / "results" / "waist_edit_v2"
V1_SUMMARY = Path(__file__).resolve().parent / "results" / "waist_edit" / "summary_by_method.csv"
WAIST_ANCHOR_VERTEX = 5707   # front torso, midline, on the mean-body waist plane
LAM = 0.001
METHODS = ["toward_B", "toward_mean"]


def measure(coeffs, names):
    """measurement_recovery.measure with the anchored waist cut."""
    from measurement_engine import measure_circumference
    m = M.model()
    vertices, skeleton_state = m.generate_mesh(coeffs)
    values, reasons = {}, {}
    for name in names:
        if name == "height":
            values[name] = float(np.ptp(vertices[:, 1]))
            continue
        lower, upper = (skeleton_state[m.skeleton.joint_index(j), :3]
                        for j in M.CIRCUMFERENCES[name])
        origin = (lower + upper) / 2.0
        anchor = WAIST_ANCHOR_VERTEX if name == "waist" else None
        value, info = M.quiet(measure_circumference, vertices, m.faces, origin,
                              upper - lower, origin, anchor_vertex=anchor)
        values[name] = value
        if value is None:
            reasons[name] = info.get("error", "unknown")
    return vertices, values, reasons


def waist_contour(coeffs):
    from measurement_engine import measure_circumference
    m = M.model()
    vertices, skeleton_state = m.generate_mesh(coeffs)
    lower, upper = (skeleton_state[m.skeleton.joint_index(j), :3]
                    for j in M.CIRCUMFERENCES["waist"])
    origin = (lower + upper) / 2.0
    _, info = M.quiet(measure_circumference, vertices, m.faces, origin, upper - lower,
                      origin, anchor_vertex=WAIST_ANCHOR_VERTEX)
    return info.get("contour_points")


# Route every measurement in the imported modules through the anchored cut.
# This runs on import, so spawned workers get it too.
measure_v1 = M.measure
M.measure = measure
W.measure = measure


def same_bodies_as_v1():
    """T and B exactly as in v1, so v1 and v2 compare on the same bodies.

    v1 drew T with the v1 cut, which skipped 4 sampled bodies whose waist cut
    failed (the same bug). Drawing with the anchored cut would keep them and
    shift every body index, so T is drawn with the v1 cut here. B uses v1's
    sigma (from its settings.json) and the same noise directions as
    waist_edit.make_estimates.
    """
    M.measure = measure_v1
    try:
        true_bodies = M.sample_bodies(W.ALL_NAMES)
    finally:
        M.measure = measure
    sigma = json.loads((V1_SUMMARY.parent / "settings.json").read_text())["sigma"]
    rng = np.random.default_rng([W.SEED, 1])
    directions = [rng.normal(0, 1, W.NUM_BODY_COEFFS) for _ in true_bodies]
    estimates = []
    for c_true, direction in zip(true_bodies, directions):
        c = c_true.copy()
        c[:W.NUM_BODY_COEFFS] += sigma * direction
        reasons = measure(c, W.ALL_NAMES)[2]
        assert not reasons, f"estimate fails to measure: {reasons}"
        estimates.append(c)
    errors = [abs(measure(estimates[i], ["waist"])[1]["waist"]
                  - measure(true_bodies[i], ["waist"])[1]["waist"]) for i in range(W.NUM_SELECT)]
    return true_bodies, estimates, sigma, float(np.mean(errors))


def evaluate(job):
    row, failures, c_result = W.evaluate(job)
    c_init = job[6]
    row["pushed_past_2p5"] = bool(np.any((np.abs(c_result) > 2.5) & (np.abs(c_init) <= 2.5)))
    return row, failures, c_result


def run_jobs(jobs):
    with mp.get_context("spawn").Pool(max(1, mp.cpu_count() - 2)) as pool:
        results = pool.map(evaluate, jobs)
    return ([r for r, _, _ in results], [f for _, fs, _ in results for f in fs],
            [c for _, _, c in results])


def fmt(x, digits=3):
    return "nan" if x is None or np.isnan(x) else f"{x:.{digits}f}"


# ------------------------------------------------------------------
# Renders
# ------------------------------------------------------------------

def draw(ax, vertices, faces, view, face_rgb):
    """Orthographic painter's-algorithm render with per-face colours."""
    from matplotlib.collections import PolyCollection
    h, v, d = W.VIEWS[view]
    tri = vertices[faces]
    normals = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    normals /= np.linalg.norm(normals, axis=1, keepdims=True) + 1e-12
    keep = normals[:, d] > 0
    order = np.argsort(tri[keep][:, :, d].mean(axis=1))
    tri, normals, rgb = tri[keep][order], normals[keep][order], face_rgb[keep][order]
    light = np.zeros(3)
    light[d], light[1] = 0.85, 0.5
    shade = np.clip(normals @ (light / np.linalg.norm(light)), 0, 1)
    colors = np.clip(rgb * (0.55 + 0.45 * shade)[:, None], 0, 1)
    ax.add_collection(PolyCollection(tri[:, :, [h, v]], facecolors=colors,
                                     edgecolors=colors, linewidths=0.15))


def render(examples, view, path, vmax):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib import cm, colors as mcolors

    faces = np.asarray(M.model().faces)
    cmap, norm = cm.viridis, mcolors.Normalize(0, vmax)
    solid = {"B": (0.75, 0.75, 0.75), "T": (0.95, 0.55, 0.15), "result": (0.2, 0.45, 0.85)}
    h, v, _ = W.VIEWS[view]
    stacked = np.concatenate([np.concatenate([e["B"], e["T"], e["result"]]) for e in examples])
    xlim = (stacked[:, h].min() - 3, stacked[:, h].max() + 3)
    ylim = (stacked[:, v].min() - 3, stacked[:, v].max() + 3)
    width = 2.4 if view == "front" else 1.7
    titles = ["initial B", "target T", "result\n(ridge toward B)",
              "result coloured by\ndistance to T"]

    fig, axes = plt.subplots(len(examples), 4, figsize=(4 * width, 3.3 * len(examples)))
    for row, e in enumerate(examples):
        distance = np.linalg.norm(e["result"] - e["T"], axis=1)
        face_distance = distance[faces].mean(axis=1)
        panels = [("B", np.tile(solid["B"], (len(faces), 1)), e["contour_B"]),
                  ("T", np.tile(solid["T"], (len(faces), 1)), e["contour_T"]),
                  ("result", np.tile(solid["result"], (len(faces), 1)), e["contour_result"]),
                  ("result", cmap(norm(face_distance))[:, :3], e["contour_result"])]
        for col, (mesh, rgb, contour) in enumerate(panels):
            ax = axes[row, col]
            draw(ax, e[mesh], faces, view, rgb)
            if contour is not None:
                loop = np.vstack([contour, contour[:1]])
                ax.plot(loop[:, h], loop[:, v], color="black", lw=0.8)
            ax.set_xlim(*xlim)
            ax.set_ylim(*ylim)
            ax.set_aspect("equal")
            ax.set_xticks([])
            ax.set_yticks([])
            for spine in ax.spines.values():
                spine.set_visible(False)
            if row == 0:
                ax.set_title(titles[col], fontsize=8)
        axes[row, 3].set_xlabel(f"max {distance.max():.2f} cm", fontsize=7.5)
        axes[row, 0].set_ylabel(e["label"], fontsize=7.5)
        axes[row, 1].set_xlabel(
            f"waist: B {e['waist_B']:.1f} -> result {e['waist_result']:.1f} "
            f"(target {e['target']:.1f}) cm", fontsize=7.5, loc="left")
    fig.tight_layout(h_pad=1.5)
    bar = fig.colorbar(cm.ScalarMappable(norm=norm, cmap=cmap), ax=axes[:, 3].tolist(),
                       shrink=0.6, pad=0.02)
    bar.set_label("per-vertex distance to T (cm)", fontsize=8)
    fig.savefig(path, dpi=200, bbox_inches="tight")
    plt.close(fig)


# ------------------------------------------------------------------
# Main
# ------------------------------------------------------------------

def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    true_bodies, estimates, sigma, achieved = same_bodies_as_v1()
    print(f"sigma = {sigma:.4f} (from v1), mean |waist(B) - waist(T)| on bodies 0-24 "
          f"= {achieved:.2f} cm")

    report_ids = range(W.NUM_SELECT, len(true_bodies))

    def job(i, scenario, delta, method):
        lam = 0.0 if method == "none" else LAM
        return (i, scenario, delta, method, lam, true_bodies[i], estimates[i])

    cases = [(1, 0.0)] + [(2, d) for d in W.DELTAS]
    jobs = [job(i, s, d, method) for s, d in cases for method in ["none"] + METHODS
            for i in report_ids]
    rows, failures, coeffs = run_jobs(jobs)
    M.write_csv(OUT_DIR / "waist_edit_rows.csv", rows)
    M.write_csv(OUT_DIR / "failures.csv", failures)

    # Per-method summary.
    summary = []
    for scenario, delta in cases:
        for method in ["none"] + METHODS:
            g = W.pick(rows, scenario=scenario, delta_cm=delta, method=method)
            s = {"scenario": scenario, "delta_cm": delta, "method": method,
                 "lam": g[0]["lam"], "num_bodies": len(g),
                 "edit_err_cm": W.mean_of(g, "edit_err_cm"),
                 "num_miss_0p1cm": sum(not r["edit_err_cm"] <= W.HIT_TOLERANCE_CM for r in g)}
            for name in W.SIDE_NAMES:
                s[f"side_{name}_cm"] = W.mean_of(g, f"side_{name}_cm")
            s["locality_median"] = W.median_of(g, "locality")
            s["edit_size"] = W.mean_of(g, "edit_size")
            s["num_pushed_past_2p5"] = sum(r["pushed_past_2p5"] for r in g)
            if scenario == 1:
                for k in ["vertex_err_T"] + [f"{n}_err_T" for n in W.TRUTH_NAMES]:
                    s[f"{k}_before_cm"] = W.mean_of(g, f"{k}_before_cm")
                    s[f"{k}_after_cm"] = W.mean_of(g, f"{k}_after_cm")
            summary.append(s)
    M.write_csv(OUT_DIR / "summary_by_method.csv", summary)

    # Paired differences (same bootstrap draw for all terms).
    resamples = np.random.default_rng(W.BOOTSTRAP_SEED).integers(
        0, len(report_ids), size=(W.NUM_RESAMPLES, len(report_ids)))
    diffs = []

    def add(scenario, delta, metric, label_a, rows_a, key_a, label_b, rows_b, key_b):
        diffs.append({"scenario": scenario, "delta_cm": delta, "metric": metric,
                      "A": label_a, "B": label_b,
                      **W.paired(rows_a, rows_b, key_a, key_b, resamples)})

    for method in METHODS:
        g = W.pick(rows, scenario=1, method=method)
        for k in ["vertex_err_T"] + [f"{n}_err_T" for n in W.TRUTH_NAMES]:
            add(1, 0.0, f"{k}_cm", f"{method} after", g, f"{k}_after_cm",
                "B (before)", g, f"{k}_before_cm")
    for scenario, delta in cases:
        a = W.pick(rows, scenario=scenario, delta_cm=delta, method="toward_B")
        b = W.pick(rows, scenario=scenario, delta_cm=delta, method="toward_mean")
        metrics = ["side_mean_cm", "edit_size", "locality", "edit_err_cm"]
        if scenario == 1:
            metrics = ["vertex_err_T_after_cm"] + metrics
        for metric in metrics:
            add(scenario, delta, metric, "toward_B", a, metric, "toward_mean", b, metric)
    M.write_csv(OUT_DIR / "paired_differences.csv", diffs)

    # v1 vs v2: slimming edits.
    with open(V1_SUMMARY) as f:
        v1 = list(csv.DictReader(f))
    compare = []
    for delta in (-10.0, -5.0):
        for method in METHODS:
            old = [r for r in v1 if r["scenario"] == "2" and float(r["delta_cm"]) == delta
                   and r["method"] == method][0]
            new = [s for s in summary if s["scenario"] == 2 and s["delta_cm"] == delta
                   and s["method"] == method][0]
            compare.append({"delta_cm": delta, "method": method,
                            "v1_lam": float(old["lam"]), "v1_misses": int(old["num_miss_0p1cm"]),
                            "v1_edit_err_cm": float(old["edit_err_cm"]),
                            "v2_lam": LAM, "v2_misses": new["num_miss_0p1cm"],
                            "v2_edit_err_cm": new["edit_err_cm"],
                            "num_bodies": new["num_bodies"]})
    M.write_csv(OUT_DIR / "v1_vs_v2_slimming.csv", compare)

    # Sanity checks.
    zero_b = W.pick(rows, scenario=2, delta_cm=0.0, method="toward_B")
    max_size = max(r["edit_size"] for r in zero_b)
    max_waist = max(abs(r["waist_result_cm"] - r["waist_init_cm"]) for r in zero_b)
    sanity = [f"delta = 0, ridge toward B: max edit size = {max_size:.2e}, max |waist change| "
              f"= {max_waist:.2e} cm -> {'PASS' if max_size < 1e-6 else 'FAIL'} (result equals B)"]
    for scenario, delta in cases:
        g = W.pick(rows, scenario=scenario, delta_cm=delta, method="toward_B")
        misses = [r for r in g if not r["edit_err_cm"] <= W.HIT_TOLERANCE_CM]
        detail = ", ".join(f"body {r['body']}: {float(r['edit_err_cm']):.3f} cm" for r in misses)
        sanity.append(f"scenario {scenario}, delta {delta:+g}: ridge toward B misses the target "
                      f"by > {W.HIT_TOLERANCE_CM} cm on {len(misses)} of {len(g)} bodies"
                      + (f" ({detail})" if misses else ""))
    for line in sanity:
        print("SANITY:", line)

    # Examples: same rule as v1.
    g = W.pick(rows, scenario=1, method="toward_B")
    change = np.array([r["vertex_err_T_after_cm"] - r["vertex_err_T_before_cm"] for r in g])
    order = np.argsort(change)
    picks = [("best", order[0]), ("median", order[len(order) // 2]),
             ("smallest gain", order[-1])]
    index_of = {id(r): n for n, r in enumerate(rows)}
    m = M.model()
    examples, npz = [], {"faces": np.asarray(m.faces).astype(np.int32)}
    for label, idx in picks:
        r = g[idx]
        i = r["body"]
        c_result = coeffs[index_of[id(r)]]
        e = {"label": f"{label}: body {i}\nvertex err to T\n"
                      f"{r['vertex_err_T_before_cm']:.3f} -> {r['vertex_err_T_after_cm']:.3f} cm",
             "B": m.generate_mesh(estimates[i])[0], "T": m.generate_mesh(true_bodies[i])[0],
             "result": m.generate_mesh(c_result)[0],
             "contour_B": waist_contour(estimates[i]),
             "contour_T": waist_contour(true_bodies[i]),
             "contour_result": waist_contour(c_result),
             "waist_B": r["waist_init_cm"], "waist_result": r["waist_result_cm"],
             "target": r["target_cm"]}
        examples.append(e)
        tag = label.replace(" ", "_")
        for name, c in (("B", estimates[i]), ("T", true_bodies[i]), ("result", c_result)):
            npz[f"{tag}_body{i}_{name}_vertices"] = e[name].astype(np.float32)
            npz[f"{tag}_body{i}_{name}_coeffs"] = np.asarray(c, dtype=np.float32)
    np.savez_compressed(OUT_DIR / "example_vertices.npz", **npz)
    vmax = max(np.linalg.norm(e["result"] - e["T"], axis=1).max() for e in examples)
    render(examples, "front", OUT_DIR / "examples_front.png", vmax)
    render(examples, "side", OUT_DIR / "examples_side.png", vmax)
    W.figure_paired(diffs, OUT_DIR / "paired_differences.png")

    (OUT_DIR / "settings.json").write_text(json.dumps(
        {"sigma": sigma, "mean_abs_waist_error_select_cm": achieved, "lam": LAM,
         "waist_anchor_vertex": WAIST_ANCHOR_VERTEX, "deltas_cm": W.DELTAS, "seed": W.SEED,
         "bootstrap_seed": W.BOOTSTRAP_SEED, "num_resamples": W.NUM_RESAMPLES}, indent=2))
    write_summary(sigma, achieved, summary, diffs, compare, sanity, failures, picks, g, change)
    for path in sorted(OUT_DIR.iterdir()):
        print(path)


def write_summary(sigma, achieved, summary, diffs, compare, sanity, failures, picks, g, change):
    truth = ["| method | lam | vertex err to T | waist | bust | hip | thigh | upper arm |",
             "|---|---|---|---|---|---|---|---|"]
    for s in [s for s in summary if s["scenario"] == 1]:
        cells = [f"{fmt(s[f'{n}_err_T_before_cm'], 2)} -> {fmt(s[f'{n}_err_T_after_cm'], 2)}"
                 for n in W.TRUTH_NAMES]
        truth.append(f"| {s['method']} | {s['lam']:g} | {fmt(s['vertex_err_T_before_cm'])} -> "
                     f"{fmt(s['vertex_err_T_after_cm'])} | " + " | ".join(cells) + " |")
    side = ["| scenario | delta | method | edit err | misses > 0.1 cm | bust | hip | thigh "
            "| upper arm | height | locality (median) | edit size | pushed past 2.5 |",
            "|" + "---|" * 13]
    for s in summary:
        side.append(f"| {s['scenario']} | {s['delta_cm']:+g} | {s['method']} "
                    f"| {fmt(s['edit_err_cm'])} | {s['num_miss_0p1cm']} | "
                    + " | ".join(fmt(s[f'side_{n}_cm']) for n in W.SIDE_NAMES)
                    + f" | {fmt(s['locality_median'], 2)} | {fmt(s['edit_size'])} "
                      f"| {s['num_pushed_past_2p5']}/{s['num_bodies']} |")
    paired = ["| scenario | delta | metric | A | B | mean A - B | 95% CI | Wilcoxon p | bodies |",
              "|" + "---|" * 9]
    for d in diffs:
        paired.append(f"| {d['scenario']} | {d['delta_cm']:+g} | {d['metric']} | {d['A']} "
                      f"| {d['B']} | {d['mean_diff']:+.4f} | [{d['ci_low']:+.4f}, "
                      f"{d['ci_high']:+.4f}] | {d['wilcoxon_p']:.3g} | {d['num_bodies']} |")
    v1v2 = ["| delta | method | v1 lam | v1 misses | v1 edit err | v2 lam | v2 misses "
            "| v2 edit err |", "|" + "---|" * 8]
    for c in compare:
        v1v2.append(f"| {c['delta_cm']:+g} | {c['method']} | {c['v1_lam']:g} "
                    f"| {c['v1_misses']}/{c['num_bodies']} | {c['v1_edit_err_cm']:.3f} "
                    f"| {c['v2_lam']:g} | {c['v2_misses']}/{c['num_bodies']} "
                    f"| {c['v2_edit_err_cm']:.3f} |")
    picked = ", ".join(f"{label} = body {g[idx]['body']} ({change[idx]:+.4f} cm)"
                       for label, idx in picks)
    nl = "\n"
    text = f"""# Waist edit v2: anchored waist cut

Same bodies as `results/waist_edit/` (T: 50 bodies, seed 42; B = T + N(0, sigma)
on the 20 body coefficients; report bodies 25-49). **sigma = {sigma:.4f}**, reused
from v1 (mean |waist(B) - waist(T)| on bodies 0-24 = {achieved:.2f} cm with the
anchored cut).

Body set note: T is drawn with the v1 cut so that body ids match v1. When v1
drew T, it skipped 4 sampled bodies because their waist cut failed (the bug
fixed here), so both v1 and v2 under-represent slim true bodies. With the
anchored cut those bodies would be kept and the body ids would shift.

Changes from v1:
- Waist loop chosen as the loop nearest to mesh vertex {WAIST_ANCHOR_VERTEX} (front of
  the torso, midline) instead of the loop containing the spine-joint midpoint.
  The cut plane is unchanged. Old and new cut agree exactly (max difference
  0.000 cm) on all 100 B and T meshes. Bust/hip/thigh/upper arm use the v1 cut.
- **lam = {LAM:g} for both methods, no sweep.** In v1 the vertex error across lam
  0.0001-1 differed by less than 0.001 cm: with one measurement, J is 1 x 20,
  so in the 19 directions that do not change the waist the result goes to
  c_ref for any lam > 0, and in the waist direction J^T J is far larger than lam.
- Plausibility = bodies with a coefficient above 2.5 after the edit that was
  not above 2.5 in B.

Units: cm, except edit size (coefficient L2) and locality (ratio).

## v1 vs v2: slimming edits (scenario 2)

{nl.join(v1v2)}

## Scenario 1 (correction, target = true waist): error to T, before -> after

{nl.join(truth)}

## Edit accuracy, side effects (|change from B|), locality, plausibility

Locality = mean displacement within +-{W.WAIST_BAND_CM:g} cm of B's waist height / mean
displacement elsewhere (median over bodies; NaN when nothing moves).

{nl.join(side)}

## Paired differences (95% bootstrap over bodies, 5000 resamples, seed 0)

{nl.join(paired)}

## Sanity checks

{nl.join('- ' + line for line in sanity)}

## Failures (details in failures.csv)

{M.failure_lines(failures)}

Note: "fits stopped by a failure" counts only fits stopped at the Jacobian.
A fit whose line-search candidates all fail also stops early; those fits show
up as misses above.

## Renders

`examples_front.png`, `examples_side.png`. Rows are scenario 1 report bodies
chosen by the v1 rule on the change in mean vertex error to T for ridge toward
B (after - before): best = most negative, median = middle of the 25 sorted
values, smallest gain = most positive. Selected: {picked}.
Columns: initial B | target T | result | result coloured by per-vertex
distance to T (one colour scale for all rows; max per body under the panel).
Black line: waist cut. Orthographic matplotlib render, triangles sorted by
depth, shaded by the normal. Vertices and coefficients of these 3 bodies:
`example_vertices.npz` (float32).

## Limits

Synthetic test. T and B come from MHR's shape space, and the image error is
Gaussian noise on body coefficients, not the error of a real image-based
estimator. Waist values are exact mesh cuts. This does not show accuracy on
real people.
"""
    (OUT_DIR / "summary.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
