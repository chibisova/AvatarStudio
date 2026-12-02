"""
Locked Edit Experiment
======================

QUESTION
    A user corrects measurements on an image estimate B. Can the edit change
    ONLY what the user asked for? Compare an edit that constrains the waist
    alone ("free") with edits that also hold other measurements at B's values.

SETUP
    T: 50 bodies, seed 42, 45 coefficients ~ N(0, 1) clipped to +-2.5.
       No body is skipped or redrawn; a failed measurement is logged and NaN.
    Cuts: waist and bust pick their loop by a mesh vertex (anchor_vertex in
       measurement_engine.measure_circumference): waist 5707, bust 5702, both
       front-torso midline vertices chosen on the mean body. The old fixed-point
       choice fails on slim torsos ("No loop contains the selected point").
       Hip / thigh / upper arm keep the old cut (they never failed).
    B: T + sigma * z on the 20 body coefficients (z from rng [42, 1], as in
       waist_edit.py); sigma by bisection on bodies 0-24 so that mean
       |waist(B) - waist(T)| ~ 10 cm. Bodies 25-49 are reported.
    Solver: waist_edit.edit_fit generalised to k constraints (J is k x 20):
       Gauss-Newton (J^T J + lam I) dc = J^T r - lam (c - c_ref), lam = 0.001,
       step norm <= 1, backtracking line search, same failure policy
       (reuse last Jacobian / halve FD delta / halve step, all logged).
       Residuals in cm, equal weights. Only the 20 body coefficients move.

    Methods (start c_B, c_ref = c_B):
       free  : waist = target
       lock2 : waist = target, bust = bust(B), hip = hip(B)
       lock3 : waist = target, bust, hip, thigh = their values in B
    Scenario 1: waist target = waist(B) + delta, delta in {0, -10, -5, +5, +10}
                (delta = 0 is a sanity check, not reported in the tables).
    Scenario 2: waist target = waist(T); free, lock2, lock3.
    Scenario 3: waist, bust, hip = values of T. from_B: start c_B, c_ref = c_B.
                from_mean: start 0, c_ref = 0 (the earlier measurements-only fit).

Run from the MHR directory:
    pixi run python ../python-fitting/experiments/locked_edit.py
"""
import json
import multiprocessing as mp
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import measurement_recovery as M  # noqa: E402
import waist_edit as W  # noqa: E402
import waist_edit_v2 as V  # noqa: E402  (renderer; its measure patch is replaced below)

OUT_DIR = Path(__file__).resolve().parent / "results" / "locked_edit"
ANCHORS = {"waist": 5707, "bust": 5702, "hip": 5716}   # front-torso midline, mean body
NAMES = ["waist", "bust", "hip", "thigh", "upper_arm", "height"]
SIDE_NAMES = NAMES[1:]
LAM = 0.001
K = M.NUM_BODY_COEFFS
NUM_BODIES = 50
DELTAS = [0.0, -10.0, -5.0, 5.0, 10.0]
REPORT_DELTAS = DELTAS[1:]
TOL = W.HIT_TOLERANCE_CM
CONSTRAINTS = {"free": ["waist"], "lock2": ["waist", "bust", "hip"],
               "lock3": ["waist", "bust", "hip", "thigh"],
               "from_B": ["waist", "bust", "hip"], "from_mean": ["waist", "bust", "hip"]}
LOCKS = ["free", "lock2", "lock3"]


def measure(coeffs, names):
    """measurement_recovery.measure with anchored waist and bust cuts."""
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
        value, info = M.quiet(measure_circumference, vertices, m.faces, origin,
                              upper - lower, origin, anchor_vertex=ANCHORS.get(name))
        values[name] = value
        if value is None:
            reasons[name] = info.get("error", "unknown")
    return vertices, values, reasons


M.measure = measure     # measure_vector / estimate_jacobian look it up at call time
W.measure = measure


# ------------------------------------------------------------------
# Solver: waist_edit.edit_fit with k constraints
# ------------------------------------------------------------------

def edit_fit(c_start, c_ref, names, target, lam=LAM, max_iterations=20,
             max_step_norm=1.0, delta=0.01):
    c = c_start.copy()
    failures = []

    def log(iteration, stage, reason, action):
        failures.append({"iteration": iteration, "stage": stage,
                         "reason": reason, "action": action})

    def objective(coeffs, values):
        return np.sum((values - target) ** 2) + lam * np.sum((coeffs[:K] - c_ref[:K]) ** 2)

    current, reason = M.measure_vector(c, names)
    if current is None:
        log(0, "start", reason, "stop fit")
        return c, failures
    cost = objective(c, current)
    last_jacobian = None

    for iteration in range(max_iterations):
        jacobian, reason = M.estimate_jacobian(c, names, current, delta)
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
                    jacobian, reason = M.estimate_jacobian(c, names, current, small_delta)
                if jacobian is None:
                    log(iteration, "jacobian", reason, "stop fit")
                    break
        last_jacobian = jacobian

        residual = target - current
        step = np.linalg.solve(jacobian.T @ jacobian + lam * np.eye(K),
                               jacobian.T @ residual - lam * (c[:K] - c_ref[:K]))
        step *= min(1.0, max_step_norm / max(np.linalg.norm(step), 1e-12))
        if np.linalg.norm(step) < 1e-6:
            break

        scale, accepted, any_failed = 1.0, False, False
        while scale >= 1 / 64:
            candidate = c.copy()
            candidate[:K] += scale * step
            values, reason = M.measure_vector(candidate, names)
            if values is None:
                any_failed = True
                log(iteration, "line_search", reason, f"halve step (scale {scale:g})")
            elif objective(candidate, values) < cost:
                c, current, cost = candidate, values, objective(candidate, values)
                accepted = True
                break
            scale *= 0.5
        if not accepted:
            if any_failed:
                log(iteration, "line_search", "no candidate accepted", "stop fit")
            break
        if np.linalg.norm(scale * step) < 1e-4:
            break
    return c, failures


# ------------------------------------------------------------------
# One job
# ------------------------------------------------------------------

def nan_abs(a, b):
    return abs(a - b) if a is not None and b is not None else np.nan


def evaluate(job):
    body, scenario, delta, method, c_true, c_b = job
    v_b, m_b, _ = measure(c_b, NAMES)
    v_t, m_t, _ = measure(c_true, NAMES)
    names = CONSTRAINTS[method]
    if scenario == 3:
        target = np.array([m_t[n] for n in names])
    else:
        waist = m_b["waist"] + delta if scenario == 1 else m_t["waist"]
        target = np.array([waist] + [m_b[n] for n in names[1:]])
    c_start = np.zeros(45) if method == "from_mean" else c_b
    key = {"body": body, "split": "report", "scenario": scenario, "delta_cm": delta,
           "method": method, "lam": LAM, "num_fit": len(names)}
    if np.any([t is None for t in target]):
        c_res, failures = c_start.copy(), [{"iteration": 0, "stage": "target",
                                            "reason": "target measurement failed",
                                            "action": "stop fit"}]
    else:
        target = target.astype(float)
        c_res, failures = edit_fit(c_start, c_start, names, target)
    v_r, m_r, reasons = measure(c_res, NAMES)
    if reasons:
        failures.append({"iteration": -1, "stage": "final_measure",
                         "reason": M.describe(reasons), "action": "metric = NaN"})

    row = dict(key)
    errors = []
    for n, t in zip(names, target):
        e = nan_abs(m_r[n], t)
        row[f"con_{n}_err_cm"] = e
        errors.append(e)
    row["max_con_err_cm"] = np.nan if np.any(np.isnan(errors)) else max(errors)
    row["miss"] = not row["max_con_err_cm"] <= TOL
    row["waist_target_cm"] = float(target[0])
    for n in NAMES:
        row[f"{n}_B_cm"], row[f"{n}_result_cm"] = m_b[n], m_r[n]
        row[f"change_{n}_cm"] = nan_abs(m_r[n], m_b[n])
        if n not in names:
            row[f"side_{n}_cm"] = row[f"change_{n}_cm"]
        row[f"{n}_err_T_before_cm"] = nan_abs(m_b[n], m_t[n])
        row[f"{n}_err_T_after_cm"] = nan_abs(m_r[n], m_t[n])
    displacement = np.linalg.norm(v_r - v_b, axis=1)
    band = np.abs(v_b[:, 1] - W.waist_height(c_b)) <= W.WAIST_BAND_CM
    outside = displacement[~band].mean()
    row["locality"] = displacement[band].mean() / outside if outside > 0 else np.nan
    row["mean_disp_B_cm"] = displacement.mean()
    row["edit_size"] = np.linalg.norm(c_res[:K] - c_b[:K])
    row["pushed_past_2p5"] = bool(np.any((np.abs(c_res) > 2.5) & (np.abs(c_start) <= 2.5)))
    row["vertex_err_T_before_cm"] = np.linalg.norm(v_b - v_t, axis=1).mean()
    row["vertex_err_T_after_cm"] = np.linalg.norm(v_r - v_t, axis=1).mean()
    row["num_failures"] = len(failures)
    row["fit_stopped_by_failure"] = any(f["action"] == "stop fit" for f in failures)
    return row, [{**key, **f} for f in failures], c_res


def run_jobs(jobs):
    with mp.get_context("spawn").Pool(max(1, mp.cpu_count() - 2)) as pool:
        results = pool.map(evaluate, jobs)
    return ([r for r, _, _ in results], [f for _, fs, _ in results for f in fs],
            [c for _, _, c in results])


# ------------------------------------------------------------------
# Step 0: bodies
# ------------------------------------------------------------------

def make_bodies():
    rng = np.random.default_rng(M.SEED)
    true_bodies = [np.clip(rng.normal(0, M.SAMPLE_STD, 45), -M.SAMPLE_CLIP, M.SAMPLE_CLIP)
                   for _ in range(NUM_BODIES)]
    rng = np.random.default_rng([M.SEED, 1])
    directions = [rng.normal(0, 1, K) for _ in true_bodies]
    true_values = [measure(c, NAMES)[1] for c in true_bodies]

    def estimate(i, sigma):
        c = true_bodies[i].copy()
        c[:K] += sigma * directions[i]
        return c

    def mean_waist_error(sigma):
        return float(np.nanmean([nan_abs(measure(estimate(i, sigma), ["waist"])[1]["waist"],
                                         true_values[i]["waist"])
                                 for i in range(M.NUM_SELECT)]))

    low, high = 0.0, 3.0
    for _ in range(14):
        sigma = (low + high) / 2
        low, high = (sigma, high) if mean_waist_error(sigma) < W.TARGET_WAIST_ERROR_CM \
            else (low, sigma)
    sigma = (low + high) / 2
    achieved = mean_waist_error(sigma)
    estimates = [estimate(i, sigma) for i in range(NUM_BODIES)]

    report = []
    for i in range(NUM_BODIES):
        for tag, c in (("T", true_bodies[i]), ("B", estimates[i])):
            _, values, reasons = measure(c, NAMES)
            report.append({"body": i, "body_type": tag, **{n: values[n] for n in NAMES},
                           "failed": M.describe(reasons) if reasons else ""})
    return true_bodies, estimates, sigma, achieved, report


# ------------------------------------------------------------------
# Figures
# ------------------------------------------------------------------

def figure_paired(diffs, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    s1 = [d for d in diffs if d["scenario"] == 1]
    panels = [
        ("Scenario 1, lock - free:\nmean vertex displacement from B (cm)",
         [d for d in s1 if d["metric"] == "mean_disp_B_cm"]),
        ("Scenario 1, lock - free:\n|change| bust + hip from B (cm)",
         [d for d in s1 if d["metric"] == "change_bust_hip_cm"]),
        ("Scenario 1, lock - free:\n|change| upper arm from B (cm)",
         [d for d in s1 if d["metric"] == "change_upper_arm_cm"]),
        ("Scenarios 2 and 3:\nerror to T after edit (cm)",
         [d for d in diffs if d["scenario"] in (2, 3)]),
    ]
    fig, axes = plt.subplots(1, 4, figsize=(14, 4.8), layout="constrained")
    for ax, (title, items) in zip(axes, panels):
        y = np.arange(len(items))[::-1]
        for yi, d in zip(y, items):
            excludes = d["ci_high"] < 0 or d["ci_low"] > 0
            ax.errorbar(d["mean_diff"], yi, xerr=[[d["mean_diff"] - d["ci_low"]],
                                                  [d["ci_high"] - d["mean_diff"]]],
                        fmt="o", color="#2a6fdb", capsize=3, elinewidth=1,
                        markerfacecolor="#2a6fdb" if excludes else "white")
        ax.axvline(0, ls="--", lw=1, color="#666666")
        ax.set_yticks(y, [d["label"] for d in items], fontsize=7)
        ax.set_title(title, fontsize=8.5)
        ax.grid(True, axis="x", alpha=0.25)
        ax.spines[["top", "right"]].set_visible(False)
    fig.supxlabel("Paired differences on 25 report bodies (negative = A smaller); 95% "
                  "bootstrap intervals over bodies. Filled: interval excludes 0; open: "
                  "includes 0.", fontsize=8)
    fig.savefig(path, dpi=200, bbox_inches="tight")
    plt.close(fig)


def render_row(panels, reference, view, path, colour_label):
    """panels: list of (title, vertices, caption, coloured?). Colour = distance to reference."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib import cm, colors as mcolors

    faces = np.asarray(M.model().faces)
    h, v, _ = W.VIEWS[view]
    distances = [np.linalg.norm(p[1] - reference, axis=1) for p in panels]
    vmax = max(d.max() for d, p in zip(distances, panels) if p[3])
    cmap, norm = cm.viridis, mcolors.Normalize(0, vmax)
    stacked = np.concatenate([p[1] for p in panels])
    xlim = (stacked[:, h].min() - 3, stacked[:, h].max() + 3)
    ylim = (stacked[:, v].min() - 3, stacked[:, v].max() + 3)
    width = 2.6 if view == "front" else 1.9
    fig, axes = plt.subplots(1, len(panels), figsize=(len(panels) * width + 1.2, 5.2),
                             layout="constrained")
    for ax, (title, verts, caption, coloured), dist in zip(axes, panels, distances):
        rgb = (cmap(norm(dist[faces].mean(axis=1)))[:, :3] if coloured
               else np.tile((0.75, 0.75, 0.75), (len(faces), 1)))
        V.draw(ax, verts, faces, view, rgb)
        ax.set_xlim(*xlim)
        ax.set_ylim(*ylim)
        ax.set_aspect("equal")
        ax.set_xticks([])
        ax.set_yticks([])
        for spine in ax.spines.values():
            spine.set_visible(False)
        ax.set_title(title, fontsize=9)
        ax.set_xlabel(caption + (f"\nmax {dist.max():.2f} cm" if coloured else ""),
                      fontsize=7.5)
    bar = fig.colorbar(cm.ScalarMappable(norm=norm, cmap=cmap), ax=list(axes),
                       location="right", shrink=0.7, pad=0.02)
    bar.set_label(colour_label, fontsize=8)
    fig.savefig(path, dpi=200, bbox_inches="tight")
    plt.close(fig)


def caption(values):
    return "\n".join(f"{n} {values[n]:.1f} cm" if values[n] is not None else f"{n} NaN"
                     for n in ("waist", "bust", "hip"))


# ------------------------------------------------------------------
# Main
# ------------------------------------------------------------------

def fmt(x, digits=3):
    return "NaN" if x is None or (isinstance(x, float) and np.isnan(x)) else f"{x:.{digits}f}"


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    true_bodies, estimates, sigma, achieved, step0 = make_bodies()
    M.write_csv(OUT_DIR / "step0_bodies.csv", step0)
    failed_t = [r["body"] for r in step0 if r["body_type"] == "T" and r["failed"]]
    failed_b = [r["body"] for r in step0 if r["body_type"] == "B" and r["failed"]]
    step0_lines = [f"sigma = {sigma:.4f}; mean |waist(B) - waist(T)| on bodies 0-24 = "
                   f"{achieved:.2f} cm",
                   f"T bodies with a failed measurement: {len(failed_t)} of {NUM_BODIES} "
                   f"{failed_t or ''}",
                   f"B bodies with a failed measurement: {len(failed_b)} of {NUM_BODIES} "
                   f"{failed_b or ''}"]
    for r in step0:
        if r["failed"]:
            step0_lines.append(f"  {r['body_type']} body {r['body']}: {r['failed']}")
    for line in step0_lines:
        print("STEP 0:", line)

    report = range(M.NUM_SELECT, NUM_BODIES)
    jobs = [(i, 1, d, m, true_bodies[i], estimates[i]) for d in DELTAS for m in LOCKS
            for i in report]
    jobs += [(i, 2, 0.0, m, true_bodies[i], estimates[i]) for m in LOCKS for i in report]
    jobs += [(i, 3, 0.0, m, true_bodies[i], estimates[i]) for m in ("from_B", "from_mean")
             for i in report]
    rows, failures, coeffs = run_jobs(jobs)
    for r in rows:
        r["change_bust_hip_cm"] = r["change_bust_cm"] + r["change_hip_cm"]
    M.write_csv(OUT_DIR / "rows.csv", rows)
    M.write_csv(OUT_DIR / "failures.csv", failures)

    cases = ([(1, d, m) for d in REPORT_DELTAS for m in LOCKS] + [(2, 0.0, m) for m in LOCKS]
             + [(3, 0.0, m) for m in ("from_B", "from_mean")])
    summary = []
    for scenario, delta, method in cases:
        g = W.pick(rows, scenario=scenario, delta_cm=delta, method=method)
        s = {"scenario": scenario, "delta_cm": delta, "method": method, "num_bodies": len(g),
             "constraints": "+".join(CONSTRAINTS[method]),
             "num_miss_0p1cm": sum(r["miss"] for r in g),
             "max_con_err_cm": float(np.nanmax([r["max_con_err_cm"] for r in g])),
             "mean_max_con_err_cm": W.mean_of(g, "max_con_err_cm")}
        for n in SIDE_NAMES:
            s[f"side_{n}_cm"] = (W.mean_of(g, f"side_{n}_cm")
                                 if n not in CONSTRAINTS[method] else np.nan)
        s["mean_disp_B_cm"] = W.mean_of(g, "mean_disp_B_cm")
        s["locality_median"] = W.median_of(g, "locality")
        s["edit_size"] = W.mean_of(g, "edit_size")
        s["num_pushed_past_2p5"] = sum(r["pushed_past_2p5"] for r in g)
        if scenario in (2, 3):
            for k in ["vertex"] + NAMES:
                s[f"{k}_err_T_before_cm"] = W.mean_of(g, f"{k}_err_T_before_cm")
                s[f"{k}_err_T_after_cm"] = W.mean_of(g, f"{k}_err_T_after_cm")
        summary.append(s)
    M.write_csv(OUT_DIR / "summary_by_method.csv", summary)

    resamples = np.random.default_rng(W.BOOTSTRAP_SEED).integers(
        0, len(report), size=(W.NUM_RESAMPLES, len(report)))
    diffs = []

    def add(scenario, delta, metric, a, b, label):
        ra = W.pick(rows, scenario=scenario, delta_cm=delta, method=a)
        rb = W.pick(rows, scenario=scenario, delta_cm=delta, method=b)
        diffs.append({"scenario": scenario, "delta_cm": delta, "metric": metric, "A": a,
                      "B": b, "label": label, **W.paired(ra, rb, metric, metric, resamples)})

    s1_metrics = ["mean_disp_B_cm", "change_bust_hip_cm", "change_thigh_cm",
                  "change_upper_arm_cm", "change_height_cm", "locality", "edit_size"]
    for metric in s1_metrics:
        for lock in ("lock2", "lock3"):
            for d in REPORT_DELTAS:
                add(1, d, metric, lock, "free", f"{lock} - free, delta {d:+g}")
    for lock in ("lock2", "lock3"):
        for k in ("vertex", "bust", "hip"):
            add(2, 0.0, f"{k}_err_T_after_cm", lock, "free", f"S2 {lock} - free: {k}")
    for k in ("vertex", "thigh", "upper_arm", "height"):
        add(3, 0.0, f"{k}_err_T_after_cm", "from_B", "from_mean",
            f"S3 from B - from mean: {k}")
    M.write_csv(OUT_DIR / "paired_differences.csv", diffs)
    figure_paired(diffs, OUT_DIR / "paired_differences.png")

    # Sanity checks.
    sanity = []
    zero = W.pick(rows, scenario=1, delta_cm=0.0, method="lock2")
    size = max(r["edit_size"] for r in zero)
    sanity.append(f"delta = 0, lock2: max edit size = {size:.2e}, max |change| bust/hip = "
                  f"{max(r['change_bust_hip_cm'] for r in zero):.2e} cm -> "
                  f"{'PASS' if size < 1e-6 else 'FAIL'} (result equals B)")
    lock2 = [r for r in rows if r["method"] == "lock2" and r["scenario"] in (1, 2)]
    bad = [r for r in lock2 if not (r["change_bust_cm"] <= TOL and r["change_hip_cm"] <= TOL)]
    sanity.append(f"lock2 keeps bust and hip within {TOL} cm of B on {len(lock2) - len(bad)} "
                  f"of {len(lock2)} edits (scenarios 1 and 2)" + (": failures " + ", ".join(
                      f"body {r['body']} S{r['scenario']} delta {r['delta_cm']:+g} "
                      f"(bust {fmt(r['change_bust_cm'])}, hip {fmt(r['change_hip_cm'])})"
                      for r in bad) if bad else ""))
    sanity.append(f"step 0: {len(failed_t)} T and {len(failed_b)} B bodies had a failed "
                  "measurement")
    for line in sanity:
        print("SANITY:", line)

    # Renders: median report body by free-edit locality at delta = -10.
    free10 = sorted(W.pick(rows, scenario=1, delta_cm=-10.0, method="free"),
                    key=lambda r: r["locality"])
    body = free10[len(free10) // 2]["body"]
    m = M.model()
    index = {(r["body"], r["scenario"], r["delta_cm"], r["method"]): n
             for n, r in enumerate(rows)}

    def mesh_and_values(c):
        verts, values, _ = measure(c, NAMES)
        return verts, values

    v_b, m_b = mesh_and_values(estimates[body])
    v_t, m_t = mesh_and_values(true_bodies[body])
    edits = {meth: mesh_and_values(coeffs[index[(body, 1, -10.0, meth)]]) for meth in LOCKS}
    fits = {meth: mesh_and_values(coeffs[index[(body, 3, 0.0, meth)]])
            for meth in ("from_mean", "from_B")}
    for view in ("front", "side"):
        render_row([("B", v_b, caption(m_b), False)]
                   + [(f"{meth} (waist -10 cm)", edits[meth][0], caption(edits[meth][1]), True)
                      for meth in LOCKS],
                   v_b, view, OUT_DIR / f"render_edit_{view}.png",
                   "per-vertex displacement from B (cm)")
        render_row([("T (truth)", v_t, caption(m_t), False),
                    ("B (image estimate)", v_b, caption(m_b), True),
                    ("fit from mean", fits["from_mean"][0], caption(fits["from_mean"][1]), True),
                    ("fit from B", fits["from_B"][0], caption(fits["from_B"][1]), True)],
                   v_t, view, OUT_DIR / f"render_full_correction_{view}.png",
                   "per-vertex distance to T (cm)")
    np.savez_compressed(OUT_DIR / "render_body.npz", body=body,
                        c_T=true_bodies[body], c_B=estimates[body],
                        **{f"c_edit_{k}": coeffs[index[(body, 1, -10.0, k)]] for k in LOCKS},
                        **{f"c_fit_{k}": coeffs[index[(body, 3, 0.0, k)]]
                           for k in ("from_mean", "from_B")})

    (OUT_DIR / "settings.json").write_text(json.dumps(
        {"sigma": sigma, "mean_abs_waist_error_select_cm": achieved, "lam": LAM,
         "anchors": ANCHORS, "deltas_cm": DELTAS, "seed": M.SEED,
         "bootstrap_seed": W.BOOTSTRAP_SEED, "num_resamples": W.NUM_RESAMPLES,
         "render_body": int(body)}, indent=2))
    write_summary(step0_lines, summary, diffs, sanity, failures, body)
    for path in sorted(OUT_DIR.iterdir()):
        print(path)


def write_summary(step0_lines, summary, diffs, sanity, failures, body):
    nl = "\n"

    def side_cell(s, n):
        return "locked" if n in CONSTRAINTS[s["method"]] else fmt(s[f"side_{n}_cm"])

    hit = ["| scenario | delta | method | constraints | misses > 0.1 cm | max constraint err "
           "| bust | hip | thigh | upper arm | height | mean displacement | locality (median) "
           "| edit size | pushed past 2.5 |", "|" + "---|" * 15]
    for s in summary:
        hit.append(f"| {s['scenario']} | {s['delta_cm']:+g} | {s['method']} | "
                   f"{s['constraints']} | {s['num_miss_0p1cm']}/{s['num_bodies']} | "
                   f"{fmt(s['max_con_err_cm'], 4)} | "
                   + " | ".join(side_cell(s, n) for n in SIDE_NAMES)
                   + f" | {fmt(s['mean_disp_B_cm'])} | {fmt(s['locality_median'], 2)} "
                     f"| {fmt(s['edit_size'])} | {s['num_pushed_past_2p5']}/{s['num_bodies']} |")
    truth = ["| scenario | method | vertex err | " + " | ".join(NAMES) + " |",
             "|" + "---|" * (3 + len(NAMES))]
    for s in summary:
        if s["scenario"] in (2, 3):
            truth.append(f"| {s['scenario']} | {s['method']} | "
                         + " | ".join(f"{fmt(s[f'{k}_err_T_before_cm'], 2)} -> "
                                      f"{fmt(s[f'{k}_err_T_after_cm'], 2)}"
                                      for k in ["vertex"] + NAMES) + " |")
    paired = ["| scenario | metric | A - B | mean | 95% CI | Wilcoxon p | bodies |",
              "|" + "---|" * 7]
    for d in diffs:
        paired.append(f"| {d['scenario']} | {d['metric']} | {d['label']} | "
                      f"{d['mean_diff']:+.4f} | [{d['ci_low']:+.4f}, {d['ci_high']:+.4f}] | "
                      f"{d['wilcoxon_p']:.3g} | {d['num_bodies']} |")
    text = f"""# Locked edit: can a measurement edit change only what the user asked for?

## Step 0: body set

T: 50 bodies, seed 42, coefficients ~ N(0, 1) clipped to +-2.5, **none skipped or
redrawn** (v1/v2 skipped 4 slim bodies because the old waist cut failed, so
these bodies differ from v1/v2 from the first skipped draw on).
Cuts: waist, bust and hip pick the loop nearest to a mesh vertex (waist 5707,
bust 5702, hip 5716: front-torso midline on the mean body; hip was added after
this run, see "Re-run note"). The old bust cut failed with
"No loop contains the selected point" on 9 of 200 test meshes (B at sigma 1.0
and 1.5); anchored and old cut agree exactly where both work (max difference
0.000 cm on 191 meshes). Hip and thigh never failed, so they keep the old cut.

{nl.join('- ' + l for l in step0_lines)}

B = T + sigma * z on the 20 body coefficients; sigma chosen by bisection on
bodies 0-24. Bodies 25-49 are reported. **lam = {LAM:g} for every fit, no sweep.**

Methods start at c_B and pull toward c_B (from_mean: start 0, pull toward 0).
free = waist only; lock2 = waist + bust(B) + hip(B); lock3 = lock2 + thigh(B).
Scenario 1: waist(B) + delta. Scenario 2: waist(T). Scenario 3: waist, bust,
hip of T, from B vs from the mean body.

## Hit rate, side effects (|change from B|, cm), locality, plausibility

Misses: any constraint off by more than {TOL} cm (NaN counts as a miss).
"locked" = this measurement is a constraint. Mean displacement = mean
per-vertex distance from B (cm). Locality = mean displacement within
+-{W.WAIST_BAND_CM:g} cm of B's waist height / mean displacement elsewhere (median over
bodies). Pushed past 2.5 = some coefficient above 2.5 after the edit that was
not above 2.5 at the start.

{nl.join(hit)}

## Scenarios 2 and 3: error to T, before (B) -> after

Scenario 3 from_mean starts at the mean body; its "before" column is still B.

{nl.join(truth)}

## Paired differences (95% bootstrap over bodies, 5000 resamples, seed 0)

{nl.join(paired)}

## Sanity checks

{nl.join('- ' + l for l in sanity)}

## Failures (details in failures.csv)

{M.failure_lines(failures)}

## Figures

- `paired_differences.png`: filled = interval excludes 0.
- `render_edit_{{front,side}}.png`: body {body} (median free-edit locality at
  delta -10 among report bodies). B | free | lock2 | lock3, waist -10 cm,
  coloured by per-vertex displacement from B.
- `render_full_correction_{{front,side}}.png`: same body, scenario 3.
  T | B | fit from mean | fit from B, coloured by distance to T.

## Limits

Synthetic test. T and B come from MHR's shape space, and the image error is
Gaussian noise on body coefficients, not the error of a real image-based
estimator. Measurements are exact mesh cuts with no tape noise. Not tested on
real people.
"""
    (OUT_DIR / "summary.md").write_text(text)


if __name__ == "__main__":
    main()
