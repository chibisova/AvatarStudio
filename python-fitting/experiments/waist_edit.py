"""
Waist Edit Experiment
=====================

QUESTION
    A user corrects ONE measurement (waist) of an image-based body estimate B.
    Can the body hit the new value while changing as little as possible
    elsewhere? Start from B, not from the mean body.

SETUP
    T: 50 true bodies, same sampling as measurement_recovery.py
       (45 coefficients ~ N(0, 1), clipped to +-2.5, seed 42).
    B: T plus Gaussian error (one sigma) on the 20 body coefficients;
       sigma is chosen on bodies 0-24 so mean |waist(B) - waist(T)| ~ 10 cm.
    Edit: minimize (waist(c) - target)^2 + lam * ||c_body - c_ref||^2 with
       Gauss-Newton (J^T J + lam I) dc = J^T r - lam (c - c_ref), start c = c_B.
       Only the 20 body coefficients move.
    Methods: none (B itself), toward_B (c_ref = c_B), toward_mean (c_ref = 0).
    Scenario 1 (correction): target = waist(T). Scenario 2 (arbitrary edit):
       target = waist(B) + delta, delta in {0, -10, -5, +5, +10} cm
       (delta = 0 is the sanity check).
    lam is chosen per method on bodies 0-24 (scenario 1, vertex error to T);
    bodies 25-49 are reported.

    Reuses measure / measure_vector / estimate_jacobian and the failure policy
    of measurement_recovery.py: a failed Jacobian reuses the last one (or halves
    the finite-difference delta on the first iteration), a failed line-search
    candidate halves the step. Failures are logged to failures.csv.

Units: centimetres (MHR vertex units). Coefficients are unitless.

Run from the MHR directory:
    pixi run python ../python-fitting/experiments/waist_edit.py
"""
import json
import multiprocessing as mp
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from measurement_recovery import (  # noqa: E402
    NUM_BODY_COEFFS, NUM_SELECT, SEED, describe, estimate_jacobian, failure_lines,
    measure, measure_vector, model, quiet, sample_bodies, write_csv,
)

OUT_DIR = Path(__file__).resolve().parent / "results" / "waist_edit"
LAMBDAS = [0.0001, 0.001, 0.01, 0.1, 1.0]
DELTAS = [0.0, -10.0, -5.0, 5.0, 10.0]
TARGET_WAIST_ERROR_CM = 10.0
SIDE_NAMES = ["bust", "hip", "thigh", "upper_arm", "height"]
TRUTH_NAMES = ["waist", "bust", "hip", "thigh", "upper_arm"]
ALL_NAMES = ["waist"] + SIDE_NAMES
WAIST_BAND_CM = 10.0
HIT_TOLERANCE_CM = 0.1
NUM_RESAMPLES = 5000
BOOTSTRAP_SEED = 0
METHODS = {"toward_B": "ridge toward B (c_ref = c_B)",
           "toward_mean": "ridge toward mean (c_ref = 0)"}


# ------------------------------------------------------------------
# Edit fit
# ------------------------------------------------------------------

def edit_fit(c_start, c_ref, target, lam, max_iterations=20, max_step_norm=1.0,
             delta=0.01):
    """Gauss-Newton on the waist with a ridge pull toward c_ref (body coeffs only)."""
    k = NUM_BODY_COEFFS
    c = c_start.copy()
    failures = []

    def log(iteration, stage, reason, action):
        failures.append({"iteration": iteration, "stage": stage,
                         "reason": reason, "action": action})

    def objective(coeffs, waist):
        return (waist[0] - target) ** 2 + lam * np.sum((coeffs[:k] - c_ref[:k]) ** 2)

    current, reason = measure_vector(c, ["waist"])
    if current is None:
        log(0, "start", reason, "stop fit")
        return c, failures
    cost = objective(c, current)
    last_jacobian = None

    for iteration in range(max_iterations):
        jacobian, reason = estimate_jacobian(c, ["waist"], current, delta)
        if jacobian is None:
            if last_jacobian is not None:
                log(iteration, "jacobian", reason, "reuse last jacobian")
                jacobian = last_jacobian
            else:
                small_delta = delta
                while jacobian is None and small_delta > delta / 8:
                    log(iteration, "jacobian", reason,
                        f"halve finite-difference delta to {small_delta / 2:g}")
                    small_delta /= 2
                    jacobian, reason = estimate_jacobian(c, ["waist"], current, small_delta)
                if jacobian is None:
                    log(iteration, "jacobian", reason, "stop fit")
                    break
        last_jacobian = jacobian

        residual = np.array([target]) - current
        step = np.linalg.solve(jacobian.T @ jacobian + lam * np.eye(k),
                               jacobian.T @ residual - lam * (c[:k] - c_ref[:k]))
        step *= min(1.0, max_step_norm / max(np.linalg.norm(step), 1e-12))
        if np.linalg.norm(step) < 1e-6:
            break

        scale, accepted = 1.0, False
        while scale >= 1 / 64:
            candidate = c.copy()
            candidate[:k] += scale * step
            values, reason = measure_vector(candidate, ["waist"])
            if values is None:
                log(iteration, "line_search", reason, f"halve step (scale {scale:g})")
            elif objective(candidate, values) < cost:
                c, current, cost = candidate, values, objective(candidate, values)
                accepted = True
                break
            scale *= 0.5

        if not accepted or np.linalg.norm(scale * step) < 1e-4:
            break
    return c, failures


def waist_height(coeffs):
    m = model()
    _, skeleton_state = m.generate_mesh(coeffs)
    lower, upper = (skeleton_state[m.skeleton.joint_index(j), :3]
                    for j in ("c_spine1", "c_spine2"))
    return float((lower + upper)[1] / 2.0)


def evaluate(job):
    """Run one edit; return (row, failure rows, result coefficients)."""
    body, scenario, delta, method, lam, c_true, c_init = job
    v_init, m_init, _ = measure(c_init, ALL_NAMES)
    v_true, m_true, _ = measure(c_true, ALL_NAMES)
    target = m_true["waist"] if scenario == 1 else m_init["waist"] + delta

    if method == "none":
        c_result, failures = c_init.copy(), []
    else:
        c_ref = c_init if method == "toward_B" else np.zeros(45)
        c_result, failures = edit_fit(c_init, c_ref, target, lam)
    v_result, m_result, reasons = measure(c_result, ALL_NAMES)
    if reasons:
        failures.append({"iteration": -1, "stage": "final_measure",
                         "reason": describe(reasons), "action": "metric = NaN"})

    def diff(a, b, name):
        return abs(a[name] - b[name]) if a[name] is not None and b[name] is not None else np.nan

    displacement = np.linalg.norm(v_result - v_init, axis=1)
    band = np.abs(v_init[:, 1] - waist_height(c_init)) <= WAIST_BAND_CM
    outside = displacement[~band].mean()

    key = {"body": body, "split": "select" if body < NUM_SELECT else "report",
           "scenario": scenario, "delta_cm": delta, "method": method, "lam": lam}
    row = dict(key)
    row["target_cm"] = target
    row["waist_init_cm"] = m_init["waist"]
    row["waist_result_cm"] = m_result["waist"]
    row["edit_err_cm"] = diff({"w": m_result["waist"]}, {"w": target}, "w")
    for name in SIDE_NAMES:
        row[f"side_{name}_cm"] = diff(m_result, m_init, name)
    row["side_mean_cm"] = np.nanmean([row[f"side_{n}_cm"] for n in SIDE_NAMES])
    row["locality"] = displacement[band].mean() / outside if outside > 0 else np.nan
    row["edit_size"] = np.linalg.norm(c_result[:NUM_BODY_COEFFS] - c_init[:NUM_BODY_COEFFS])
    row["any_coef_over_2p5"] = bool(np.any(np.abs(c_result) > 2.5))
    row["vertex_err_T_before_cm"] = np.linalg.norm(v_init - v_true, axis=1).mean()
    row["vertex_err_T_after_cm"] = np.linalg.norm(v_result - v_true, axis=1).mean()
    for name in TRUTH_NAMES:
        row[f"{name}_err_T_before_cm"] = diff(m_init, m_true, name)
        row[f"{name}_err_T_after_cm"] = diff(m_result, m_true, name)
    row["num_failures"] = len(failures)
    row["fit_stopped_by_failure"] = any(f["action"] == "stop fit" for f in failures)
    return row, [{**key, **f} for f in failures], c_result


def run_jobs(jobs):
    with mp.get_context("spawn").Pool(max(1, mp.cpu_count() - 2)) as pool:
        results = pool.map(evaluate, jobs)
    return ([r for r, _, _ in results], [f for _, fs, _ in results for f in fs],
            [c for _, _, c in results])


# ------------------------------------------------------------------
# Image estimate B
# ------------------------------------------------------------------

def make_estimates(true_bodies):
    """B = T + sigma * z on the body coefficients; sigma chosen on bodies 0-24."""
    rng = np.random.default_rng([SEED, 1])
    directions = [rng.normal(0, 1, NUM_BODY_COEFFS) for _ in true_bodies]
    true_waists = [measure(c, ["waist"])[1]["waist"] for c in true_bodies]

    def estimate(i, sigma):
        c = true_bodies[i].copy()
        c[:NUM_BODY_COEFFS] += sigma * directions[i]
        return c

    def mean_waist_error(sigma):
        errors = []
        for i in range(NUM_SELECT):
            waist = measure(estimate(i, sigma), ["waist"])[1]["waist"]
            errors.append(abs(waist - true_waists[i]) if waist is not None else np.nan)
        return float(np.nanmean(errors))

    low, high = 0.0, 3.0
    for _ in range(14):                     # bisection: error grows with sigma
        sigma = (low + high) / 2
        if mean_waist_error(sigma) < TARGET_WAIST_ERROR_CM:
            low = sigma
        else:
            high = sigma
    sigma = (low + high) / 2
    achieved = mean_waist_error(sigma)

    redraws = 0
    estimates = []
    for i in range(len(true_bodies)):
        while True:
            c = estimate(i, sigma)
            reasons = measure(c, ALL_NAMES)[2]
            if not reasons:
                break
            print(f"Redraw estimate error for body {i}: {describe(reasons)}")
            directions[i] = rng.normal(0, 1, NUM_BODY_COEFFS)
            redraws += 1
        estimates.append(c)
    return estimates, sigma, achieved, redraws


# ------------------------------------------------------------------
# Statistics
# ------------------------------------------------------------------

def paired(rows_a, rows_b, key_a, key_b, resamples):
    """Paired difference mean(a - b) over bodies matched by id."""
    from scipy.stats import wilcoxon
    a = {r["body"]: r[key_a] for r in rows_a}
    b = {r["body"]: r[key_b] for r in rows_b}
    assert sorted(a) == sorted(b), "body ids differ"
    d = np.array([a[i] - b[i] for i in sorted(a)], dtype=float)
    valid = ~np.isnan(d)
    boot = np.nanmean(d[resamples], axis=1)
    low, high = np.nanpercentile(boot, [2.5, 97.5])
    try:
        p = wilcoxon(d[valid]).pvalue
    except ValueError:                      # all differences zero
        p = np.nan
    return {"mean_diff": np.nanmean(d), "ci_low": low, "ci_high": high,
            "wilcoxon_p": p, "num_bodies": int(valid.sum())}


def pick(rows, **conditions):
    return [r for r in rows if all(r[k] == v for k, v in conditions.items())]


def mean_of(rows, key):
    return float(np.nanmean([r[key] for r in rows]))


def median_of(rows, key):
    return float(np.nanmedian([r[key] for r in rows]))


# ------------------------------------------------------------------
# Rendering (matplotlib only, orthographic, painter's algorithm)
# ------------------------------------------------------------------

VIEWS = {  # name: (horizontal axis, vertical axis, depth axis toward camera)
    "front": (0, 1, 2),
    "side": (2, 1, 0),
}


def draw_mesh(ax, vertices, faces, view, color, alpha=1.0):
    from matplotlib.collections import PolyCollection
    h, v, d = VIEWS[view]
    tri = vertices[faces]
    normals = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    normals /= np.linalg.norm(normals, axis=1, keepdims=True) + 1e-12
    visible = normals[:, d] > 0                         # back-face culling
    tri, normals = tri[visible], normals[visible]
    order = np.argsort(tri[:, :, d].mean(axis=1))        # far to near
    tri, normals = tri[order], normals[order]
    light = np.zeros(3)
    light[d], light[1] = 0.85, 0.5
    light /= np.linalg.norm(light)
    shade = 0.35 + 0.65 * np.clip(normals @ light, 0, 1)
    colors = np.clip(np.array(color)[None, :] * shade[:, None], 0, 1)
    ax.add_collection(PolyCollection(tri[:, :, [h, v]], facecolors=colors,
                                     edgecolors="none", alpha=alpha))


def waist_contour(coeffs):
    from measurement_engine import measure_circumference
    m = model()
    vertices, skeleton_state = m.generate_mesh(coeffs)
    lower, upper = (skeleton_state[m.skeleton.joint_index(j), :3]
                    for j in ("c_spine1", "c_spine2"))
    origin = (lower + upper) / 2.0
    _, info = quiet(measure_circumference, vertices, m.faces, origin, upper - lower, origin)
    return info.get("contour_points")


def render_examples(examples, view, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    faces = np.asarray(model().faces)
    orange, blue, grey = (0.95, 0.55, 0.15), (0.2, 0.45, 0.85), (0.75, 0.75, 0.75)
    h, v, _ = VIEWS[view]
    all_vertices = np.concatenate([np.concatenate([e["B"], e["T"], e["result"]])
                                   for e in examples])
    xlim = (all_vertices[:, h].min() - 3, all_vertices[:, h].max() + 3)
    ylim = (all_vertices[:, v].min() - 3, all_vertices[:, v].max() + 3)
    width = 2.4 if view == "front" else 1.4

    fig, axes = plt.subplots(len(examples), 4, figsize=(4 * width, 3.0 * len(examples)))
    titles = ["initial B", "target T", "result (ridge toward B)",
              "overlay (T orange, result blue)"]
    for row, e in enumerate(examples):
        panels = [[(e["B"], grey, 1.0)], [(e["T"], orange, 1.0)], [(e["result"], blue, 1.0)],
                  [(e["T"], orange, 0.5), (e["result"], blue, 0.5)]]
        contours = [e["contour_B"], e["contour_T"], e["contour_result"], e["contour_result"]]
        for col, (meshes, contour) in enumerate(zip(panels, contours)):
            ax = axes[row, col]
            for vertices, color, alpha in meshes:
                draw_mesh(ax, vertices, faces, view, color, alpha)
            if contour is not None:
                loop = np.vstack([contour, contour[:1]])
                ax.plot(loop[:, h], loop[:, v], color="black", lw=0.8)
            ax.set_xlim(*xlim)
            ax.set_ylim(*ylim)
            ax.set_aspect("equal")
            ax.axis("off")
            if row == 0:
                ax.set_title(titles[col], fontsize=8)
        axes[row, 0].text(-0.05, 0.5, e["label"], transform=axes[row, 0].transAxes,
                          rotation=90, ha="right", va="center", fontsize=8)
    fig.tight_layout(h_pad=2.5)
    for row, e in enumerate(examples):
        bottom = axes[row, 0].get_position().y0
        fig.text(0.5, bottom - 0.012,
                 f"waist: B {e['waist_B']:.1f} -> result {e['waist_result']:.1f} "
                 f"(target {e['target']:.1f}) cm", ha="center", va="top", fontsize=8)
    fig.savefig(path, dpi=200)
    plt.close(fig)


# ------------------------------------------------------------------
# Main
# ------------------------------------------------------------------

def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    true_bodies = sample_bodies(ALL_NAMES)
    estimates, sigma, achieved, redraws = make_estimates(true_bodies)
    print(f"sigma = {sigma:.4f} (mean |waist(B) - waist(T)| on bodies 0-24 = "
          f"{achieved:.2f} cm, estimate redraws = {redraws})")

    def job(i, scenario, delta, method, lam):
        return (i, scenario, delta, method, lam, true_bodies[i], estimates[i])

    select_ids = range(NUM_SELECT)
    report_ids = range(NUM_SELECT, len(true_bodies))

    # 1. Choose lam per method on bodies 0-24, scenario 1.
    select_rows, select_failures, _ = run_jobs(
        [job(i, 1, 0.0, method, lam) for method in METHODS for lam in LAMBDAS
         for i in select_ids])
    best_lam, lam_lines = {}, []
    for method in METHODS:
        errors = [mean_of(pick(select_rows, method=method, lam=lam), "vertex_err_T_after_cm")
                  for lam in LAMBDAS]
        best_lam[method] = LAMBDAS[int(np.argmin(errors))]
        lam_lines.append(f"| {method} | " + " | ".join(f"{e:.4f}" for e in errors)
                         + f" | {best_lam[method]:g} |")
    print("Chosen lam:", best_lam)

    # 2. Report on bodies 25-49: scenario 1 and scenario 2 (all deltas).
    report_jobs = [job(i, 1, 0.0, "none", 0.0) for i in report_ids]
    report_jobs += [job(i, 1, 0.0, m, best_lam[m]) for m in METHODS for i in report_ids]
    report_jobs += [job(i, 2, d, "none", 0.0) for d in DELTAS for i in report_ids]
    report_jobs += [job(i, 2, d, m, best_lam[m]) for d in DELTAS for m in METHODS
                    for i in report_ids]
    rows, failures, coeffs = run_jobs(report_jobs)

    write_csv(OUT_DIR / "waist_edit_rows.csv", select_rows + rows)
    write_csv(OUT_DIR / "failures.csv", select_failures + failures)

    # Per-method summary.
    cases = [(1, 0.0)] + [(2, d) for d in DELTAS]
    summary_rows = []
    for scenario, delta in cases:
        for method in ["none"] + list(METHODS):
            group = pick(rows, scenario=scenario, delta_cm=delta, method=method)
            s = {"scenario": scenario, "delta_cm": delta, "method": method,
                 "lam": group[0]["lam"], "num_bodies": len(group),
                 "edit_err_cm": mean_of(group, "edit_err_cm"),
                 "num_miss_0p1cm": sum(not r["edit_err_cm"] <= HIT_TOLERANCE_CM for r in group)}
            for name in SIDE_NAMES:
                s[f"side_{name}_cm"] = mean_of(group, f"side_{name}_cm")
            s["locality_median"] = median_of(group, "locality")
            s["edit_size"] = mean_of(group, "edit_size")
            s["num_any_coef_over_2p5"] = sum(r["any_coef_over_2p5"] for r in group)
            if scenario == 1:
                for k in ["vertex_err_T"] + [f"{n}_err_T" for n in TRUTH_NAMES]:
                    s[f"{k}_before_cm"] = mean_of(group, f"{k}_before_cm")
                    s[f"{k}_after_cm"] = mean_of(group, f"{k}_after_cm")
            summary_rows.append(s)
    write_csv(OUT_DIR / "summary_by_method.csv", summary_rows)

    # Paired differences (one bootstrap draw of the report bodies for all terms).
    resamples = np.random.default_rng(BOOTSTRAP_SEED).integers(
        0, len(report_ids), size=(NUM_RESAMPLES, len(report_ids)))
    diffs = []

    def add(scenario, delta, metric, label_a, rows_a, key_a, label_b, rows_b, key_b):
        diffs.append({"scenario": scenario, "delta_cm": delta, "metric": metric,
                      "A": label_a, "B": label_b,
                      **paired(rows_a, rows_b, key_a, key_b, resamples)})

    for method in METHODS:
        group = pick(rows, scenario=1, method=method)
        for k in ["vertex_err_T"] + [f"{n}_err_T" for n in TRUTH_NAMES]:
            add(1, 0.0, f"{k}_cm", f"{method} after", group, f"{k}_after_cm",
                "B (before)", group, f"{k}_before_cm")
    for scenario, delta in cases:
        a = pick(rows, scenario=scenario, delta_cm=delta, method="toward_B")
        b = pick(rows, scenario=scenario, delta_cm=delta, method="toward_mean")
        metrics = ["side_mean_cm", "edit_size", "locality", "edit_err_cm"]
        if scenario == 1:
            metrics = ["vertex_err_T_after_cm"] + metrics
        for metric in metrics:
            add(scenario, delta, metric, "toward_B", a, metric, "toward_mean", b, metric)
    write_csv(OUT_DIR / "paired_differences.csv", diffs)

    # Sanity checks.
    zero_B = pick(rows, scenario=2, delta_cm=0.0, method="toward_B")
    zero_size = [r["edit_size"] for r in zero_B]
    sanity = [f"delta = 0, ridge toward B: max edit size = {max(zero_size):.2e}, "
              f"max |waist change| = "
              f"{max(abs(r['waist_result_cm'] - r['waist_init_cm']) for r in zero_B):.2e} cm "
              f"-> {'PASS' if max(zero_size) < 1e-6 else 'FAIL'} (result equals B)"]
    for scenario, delta in cases:
        group = pick(rows, scenario=scenario, delta_cm=delta, method="toward_B")
        misses = [r for r in group if not r["edit_err_cm"] <= HIT_TOLERANCE_CM]
        sanity.append(f"scenario {scenario}, delta {delta:+g}: ridge toward B misses the "
                      f"target by > {HIT_TOLERANCE_CM} cm on {len(misses)} of {len(group)} "
                      f"bodies" + (f" (bodies {[r['body'] for r in misses]}, errors "
                                   f"{[round(r['edit_err_cm'], 3) for r in misses]} cm)"
                                   if misses else ""))
    for line in sanity:
        print("SANITY:", line)

    # Example bodies: best, median, worst change in vertex error to T (toward_B).
    group = pick(rows, scenario=1, method="toward_B")
    change = np.array([r["vertex_err_T_after_cm"] - r["vertex_err_T_before_cm"] for r in group])
    order = np.argsort(change)
    picks = [("best", order[0]), ("median", order[len(order) // 2]), ("worst", order[-1])]
    index_of = {id(r): n for n, r in enumerate(rows)}
    m = model()
    examples, npz = [], {}
    for label, idx in picks:
        r = group[idx]
        i = r["body"]
        c_result = coeffs[index_of[id(r)]]
        e = {"label": f"{label}: body {i}\nvertex err to T "
                      f"{r['vertex_err_T_before_cm']:.3f} -> {r['vertex_err_T_after_cm']:.3f} cm",
             "B": m.generate_mesh(estimates[i])[0], "T": m.generate_mesh(true_bodies[i])[0],
             "result": m.generate_mesh(c_result)[0],
             "contour_B": waist_contour(estimates[i]), "contour_T": waist_contour(true_bodies[i]),
             "contour_result": waist_contour(c_result),
             "waist_B": r["waist_init_cm"], "waist_result": r["waist_result_cm"],
             "target": r["target_cm"]}
        examples.append(e)
        for name in ("B", "T", "result"):
            npz[f"{label}_body{i}_{name}"] = e[name].astype(np.float32)
    npz["faces"] = np.asarray(m.faces).astype(np.int32)
    np.savez_compressed(OUT_DIR / "example_vertices.npz", **npz)
    render_examples(examples, "front", OUT_DIR / "examples_front.png")
    render_examples(examples, "side", OUT_DIR / "examples_side.png")

    figure_paired(diffs, OUT_DIR / "paired_differences.png")
    write_markdown(sigma, achieved, redraws, best_lam, lam_lines, summary_rows, diffs,
                   sanity, select_failures + failures, picks, group, change)
    (OUT_DIR / "settings.json").write_text(json.dumps(
        {"sigma": sigma, "mean_abs_waist_error_select_cm": achieved,
         "estimate_redraws": redraws, "chosen_lam": best_lam, "lambdas": LAMBDAS,
         "deltas_cm": DELTAS, "seed": SEED, "bootstrap_seed": BOOTSTRAP_SEED,
         "num_resamples": NUM_RESAMPLES, "waist_band_cm": WAIST_BAND_CM}, indent=2))
    for path in sorted(OUT_DIR.iterdir()):
        print(path)


def figure_paired(diffs, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    panels = [
        ("Scenario 1: after - before (cm)\nnegative = closer to T",
         [d for d in diffs if d["scenario"] == 1 and d["B"] == "B (before)"],
         lambda d: f"{d['A'].replace(' after', '')}: {d['metric'].replace('_err_T_cm', '')}"),
        ("Toward B - toward mean:\nmean side effect (cm), negative = fewer",
         [d for d in diffs if d["metric"] == "side_mean_cm"], case_label),
        ("Toward B - toward mean:\nedit size ||c - c_B||, negative = smaller",
         [d for d in diffs if d["metric"] == "edit_size"], case_label),
    ]
    fig, axes = plt.subplots(1, 3, figsize=(11, 4.6))
    for ax, (title, items, labeller) in zip(axes, panels):
        y = np.arange(len(items))[::-1]
        for yi, d in zip(y, items):
            excludes = d["ci_high"] < 0 or d["ci_low"] > 0
            ax.errorbar(d["mean_diff"], yi, xerr=[[d["mean_diff"] - d["ci_low"]],
                                                  [d["ci_high"] - d["mean_diff"]]],
                        fmt="o", color="#2a6fdb", capsize=3, elinewidth=1,
                        markerfacecolor="#2a6fdb" if excludes else "white")
        ax.axvline(0, ls="--", lw=1, color="#666666")
        ax.set_yticks(y, [labeller(d) for d in items], fontsize=7)
        ax.set_title(title, fontsize=8.5)
        ax.grid(True, axis="x", alpha=0.25)
        ax.spines[["top", "right"]].set_visible(False)
    fig.text(0.5, 0.01, "Paired differences on 25 report bodies; 95% bootstrap intervals "
             "over bodies. Filled: interval excludes 0; open: includes 0.",
             ha="center", fontsize=8)
    fig.tight_layout(rect=(0, 0.04, 1, 1))
    fig.savefig(path, dpi=200)
    plt.close(fig)


def case_label(d):
    return "scenario 1 (correction)" if d["scenario"] == 1 else f"edit delta {d['delta_cm']:+g} cm"


def write_markdown(sigma, achieved, redraws, best_lam, lam_lines, summary_rows, diffs,
                   sanity, failures, picks, group, change):
    def fmt(x, digits=3):
        return "nan" if x is None or (isinstance(x, float) and np.isnan(x)) else f"{x:.{digits}f}"

    s1 = [s for s in summary_rows if s["scenario"] == 1]
    truth_lines = ["| method | lam | vertex err to T before -> after | waist | bust | hip "
                   "| thigh | upper arm |", "|---|---|---|---|---|---|---|---|"]
    for s in s1:
        cells = [f"{fmt(s[f'{n}_err_T_before_cm'], 2)} -> {fmt(s[f'{n}_err_T_after_cm'], 2)}"
                 for n in TRUTH_NAMES]
        truth_lines.append(f"| {s['method']} | {s['lam']:g} | "
                           f"{fmt(s['vertex_err_T_before_cm'])} -> {fmt(s['vertex_err_T_after_cm'])} | "
                           + " | ".join(cells) + " |")

    side_lines = ["| scenario | delta (cm) | method | lam | edit err | misses > 0.1 cm "
                  "| bust | hip | thigh | upper arm | height | locality (median) "
                  "| edit size | bodies any abs(c) > 2.5 |", "|" + "---|" * 14]
    for s in summary_rows:
        side_lines.append(
            f"| {s['scenario']} | {s['delta_cm']:+g} | {s['method']} | {s['lam']:g} "
            f"| {fmt(s['edit_err_cm'])} | {s['num_miss_0p1cm']} | "
            + " | ".join(fmt(s[f"side_{n}_cm"]) for n in SIDE_NAMES)
            + f" | {fmt(s['locality_median'], 2)} | {fmt(s['edit_size'])} "
              f"| {s['num_any_coef_over_2p5']}/{s['num_bodies']} |")

    diff_lines = ["| scenario | delta (cm) | metric | A | B | mean A - B | 95% CI | Wilcoxon p "
                  "| bodies |", "|" + "---|" * 9]
    for d in diffs:
        diff_lines.append(f"| {d['scenario']} | {d['delta_cm']:+g} | {d['metric']} | {d['A']} "
                          f"| {d['B']} | {d['mean_diff']:+.4f} "
                          f"| [{d['ci_low']:+.4f}, {d['ci_high']:+.4f}] "
                          f"| {d['wilcoxon_p']:.3g} | {d['num_bodies']} |")

    example_text = ", ".join(f"{label} = body {group[idx]['body']} "
                             f"({change[idx]:+.4f} cm)" for label, idx in picks)

    text = f"""# Waist edit: correct one measurement of an image-based estimate

T = 50 true bodies (45 coefficients ~ N(0, 1), clipped to +-2.5, seed 42).
B = T + N(0, sigma) on the 20 body coefficients; **sigma = {sigma:.4f}**, chosen on
bodies 0-24 so that mean |waist(B) - waist(T)| = {achieved:.2f} cm
(estimate redraws after a failed cut: {redraws}).
Edit: minimize (waist(c) - target)^2 + lam ||c_body - c_ref||^2, start at c_B,
only the 20 body coefficients move. lam chosen per method on bodies 0-24
(scenario 1, mean vertex error to T); report = bodies 25-49.
Units: cm, except edit size (coefficient L2) and locality (ratio).

**Chosen lam:** {', '.join(f'{m} = {v:g}' for m, v in best_lam.items())}

## Lam selection (bodies 0-24, scenario 1, mean vertex error to T in cm)

| method | {' | '.join(f'lam={lam:g}' for lam in LAMBDAS)} | chosen |
|{'---|' * (len(LAMBDAS) + 2)}
{chr(10).join(lam_lines)}

## Scenario 1 (correction, target = true waist): error to T, mean over 25 report bodies

{chr(10).join(truth_lines)}

## Edit accuracy, side effects (|change from B|), locality, plausibility (report bodies)

Locality = mean displacement of vertices within +-{WAIST_BAND_CM:g} cm of B's waist
height / mean displacement of all other vertices (median over bodies; NaN when
nothing moves).

{chr(10).join(side_lines)}

## Paired differences (report bodies; 95% bootstrap over bodies, 5000 resamples, seed 0)

{chr(10).join(diff_lines)}

## Sanity checks

{chr(10).join('- ' + line for line in sanity)}

## Failures (details in failures.csv)

{failure_lines(failures)}

## Renders

`examples_front.png`, `examples_side.png`: rows are scenario 1 report bodies
chosen by rule, using the change in mean vertex error to T for ridge toward B
(after - before): best = most negative, median = middle of the 25 sorted
values, worst = most positive. Selected: {example_text}.
Columns: initial B | target T | result | overlay (T orange, result blue,
alpha 0.5). Black line: waist cut of the mesh shown (result cut in the
overlay). Orthographic matplotlib render, triangles sorted by depth, shaded by
normal. Vertices of these 3 bodies: `example_vertices.npz` (float32).

## Limits

Synthetic test. T and B both come from MHR's shape space, and the image
error is modelled as Gaussian noise on body coefficients, which real
image-based estimators do not produce. Waist values are exact mesh cuts. This
does not show accuracy on real people.
"""
    (OUT_DIR / "summary.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
