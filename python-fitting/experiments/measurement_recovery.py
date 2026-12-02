"""
Measurement Recovery Experiments
================================

QUESTION
    How well do a few tape measurements recover the full MHR body shape?

SETUP
    Same body as export_mhr_identity.py: LOD 1, first 45 identity
    parameters, all pose / expression parameters at 0 (default).
    Units: MHR vertices are in centimetres, so every error is in cm.

EXPERIMENTS
    lambda : fit bust/waist/hip; compare mean body, no regularization and
             ridge, (J^T J + lam*I) dc = J^T r - lam*c, lam chosen on a
             selection split. Held out: height, thigh, upper arm.
    count  : fit the first K of [bust, waist, hip, thigh, upper arm, neck]
             for K = 3..6. Held out: calf, forearm.
    Fits update the 20 body coefficients, like test_mhr_fitting.py.

FAILURES
    A circumference cut can fail (open or branching intersection graph).
    Failures never stop the run: a failed Jacobian reuses the last Jacobian
    (or halves the finite-difference delta on the first iteration), a failed
    line-search candidate halves the step. Every failure is logged with its
    reason to *_failures.csv.

Run from the MHR directory:
    pixi run python ../python-fitting/experiments/measurement_recovery.py \
        --experiment lambda|count [--noise-cm 1]
"""
import argparse
import contextlib
import csv
import io
import multiprocessing as mp
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "measurements"))

RESULTS_DIR = HERE / "results"
SEED = 42
NUM_BODIES = 50
NUM_SELECT = 25                       # first 25 choose lam, last 25 report
LAMBDAS = [0.01, 0.1, 1.0, 10.0, 100.0]
NUM_BODY_COEFFS = 20

# Sampling range: MHR's README says identity coefficients are zero-mean,
# unit-variance with a typical range of -3..+3. We draw c ~ N(0, 1) and clip
# to [-2.5, 2.5] so extreme tails do not create self-intersecting meshes.
SAMPLE_STD = 1.0
SAMPLE_CLIP = 2.5

# Circumference planes: through the midpoint of two joints, normal along
# the segment. bust/waist/hip match test_mhr_fitting.MEASUREMENTS.
CIRCUMFERENCES = {
    "bust": ("c_spine2", "c_spine3"),
    "waist": ("c_spine1", "c_spine2"),
    "hip": ("c_spine0", "c_spine1"),
    "thigh": ("l_upleg", "l_lowleg"),
    "upper_arm": ("l_uparm", "l_lowarm"),
    "neck": ("c_neck", "c_head"),
    "calf": ("l_lowleg", "l_foot"),
    "forearm": ("l_lowarm", "l_wrist"),
}

LAMBDA_FIT = ["bust", "waist", "hip"]
LAMBDA_HELDOUT = ["height", "thigh", "upper_arm"]
COUNT_ORDER = ["bust", "waist", "hip", "thigh", "upper_arm", "neck"]
COUNT_SIZES = [3, 4, 5, 6]
COUNT_HELDOUT = ["calf", "forearm"]

_model = None


def model():
    """Import the existing fitting module lazily (it loads MHR on import)."""
    global _model
    if _model is None:
        import torch
        torch.set_num_threads(1)
        with contextlib.redirect_stdout(io.StringIO()):
            import test_mhr_fitting
        for name, joints in test_mhr_fitting.MEASUREMENTS.items():
            assert CIRCUMFERENCES[name] == joints, name
        _model = test_mhr_fitting
    return _model


def quiet(fn, *args, **kwargs):
    with contextlib.redirect_stdout(io.StringIO()):
        return fn(*args, **kwargs)


def measure(coeffs, names):
    """Return (vertices, {name: cm or None}, {name: failure reason})."""
    from measurement_engine import measure_circumference
    m = model()
    vertices, skeleton_state = m.generate_mesh(coeffs)
    values, reasons = {}, {}
    for name in names:
        if name == "height":
            values[name] = float(np.ptp(vertices[:, 1]))     # Y is up
            continue
        lower, upper = (skeleton_state[m.skeleton.joint_index(j), :3]
                        for j in CIRCUMFERENCES[name])
        origin = (lower + upper) / 2.0
        value, info = quiet(measure_circumference, vertices, m.faces,
                            origin, upper - lower, origin)
        values[name] = value
        if value is None:
            reasons[name] = info.get("error", "unknown")
    return vertices, values, reasons


def describe(reasons):
    return "; ".join(f"{name}: {why}" for name, why in reasons.items())


def measure_vector(coeffs, names):
    """Return (array of measurements or None, failure reason)."""
    _, values, reasons = measure(coeffs, names)
    if reasons:
        return None, describe(reasons)
    return np.array([values[n] for n in names]), ""


def estimate_jacobian(coeffs, names, base, delta):
    """Forward differences over the body coefficients; (None, reason) on failure."""
    jacobian = np.zeros((len(names), NUM_BODY_COEFFS))
    for j in range(NUM_BODY_COEFFS):
        perturbed = coeffs.copy()
        perturbed[j] += delta
        values, reason = measure_vector(perturbed, names)
        if values is None:
            return None, f"coefficient {j}: {reason}"
        jacobian[:, j] = (values - base) / delta
    return jacobian, ""


def fit(target, names, lam, max_iterations=20, max_step_norm=1.0, delta=0.01):
    """Gauss-Newton on the body coefficients; lam = 0 means no regularization.

    Returns (coeffs, failures) where failures is a list of dicts.
    """
    k = NUM_BODY_COEFFS
    c = np.zeros(45)
    failures = []

    def log(iteration, stage, reason, action):
        failures.append({"iteration": iteration, "stage": stage,
                         "reason": reason, "action": action})

    def objective(coeffs, values):
        return np.sum((target - values) ** 2) + lam * np.sum(coeffs[:k] ** 2)

    current, reason = measure_vector(c, names)
    if current is None:
        log(0, "start", reason, "stop fit")
        return c, failures
    cost = objective(c, current)
    last_jacobian = None

    for iteration in range(max_iterations):
        jacobian, reason = estimate_jacobian(c, names, current, delta)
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
                    jacobian, reason = estimate_jacobian(c, names, current, small_delta)
                if jacobian is None:
                    log(iteration, "jacobian", reason, "stop fit")
                    break
        last_jacobian = jacobian

        residual = target - current
        if lam == 0:
            step = np.linalg.lstsq(jacobian, residual, rcond=None)[0]
        else:
            step = np.linalg.solve(jacobian.T @ jacobian + lam * np.eye(k),
                                   jacobian.T @ residual - lam * c[:k])
        step *= min(1.0, max_step_norm / max(np.linalg.norm(step), 1e-12))

        scale, accepted = 1.0, False
        while scale >= 1 / 64:
            candidate = c.copy()
            candidate[:k] += scale * step
            values, reason = measure_vector(candidate, names)
            if values is None:
                log(iteration, "line_search", reason, f"halve step (scale {scale:g})")
            elif objective(candidate, values) < cost:
                c, current, cost = candidate, values, objective(candidate, values)
                accepted = True
                break
            scale *= 0.5

        if not accepted or np.linalg.norm(scale * step) < 1e-3:
            break
    return c, failures


def evaluate(job):
    """Fit one body with one method; return (result row, failure rows)."""
    body_id, true_coeffs, method, lam, noise_cm, fit_names, all_names = job
    true_vertices, true_values, _ = measure(true_coeffs, all_names)
    target = np.array([true_values[n] for n in fit_names])
    # Same noise per body for every method (and the same first values for
    # every K); all errors below use the noise-free truth.
    target += np.random.default_rng([SEED, body_id]).normal(0, noise_cm, len(fit_names))

    if method == "mean":
        fit_coeffs, failures = np.zeros(45), []
    else:
        fit_coeffs, failures = fit(target, fit_names, lam)
    fit_vertices, fit_values, final_reasons = measure(fit_coeffs, all_names)
    if final_reasons:
        failures.append({"iteration": -1, "stage": "final_measure",
                         "reason": describe(final_reasons), "action": "error = NaN"})

    key = {"body": body_id, "split": "select" if body_id < NUM_SELECT else "report",
           "method": method, "lam": lam, "num_fit": len(fit_names), "noise_cm": noise_cm}
    row = dict(key)
    row["vertex_err_cm"] = np.linalg.norm(fit_vertices - true_vertices, axis=1).mean()
    row["coef_l2_all45"] = np.linalg.norm(fit_coeffs - true_coeffs)
    row["coef_l2_body20"] = np.linalg.norm(fit_coeffs[:20] - true_coeffs[:20])
    row["num_failures"] = len(failures)
    row["fit_stopped_by_failure"] = any(f["action"] == "stop fit" for f in failures)
    for name in all_names:
        ok = fit_values[name] is not None
        row[f"{name}_err_cm"] = abs(fit_values[name] - true_values[name]) if ok else np.nan
    return row, [{**key, **f} for f in failures]


def sample_bodies(required_names):
    """Draw bodies with the fixed seed; skip any whose measurements fail."""
    rng = np.random.default_rng(SEED)
    bodies = []
    while len(bodies) < NUM_BODIES:
        coeffs = np.clip(rng.normal(0, SAMPLE_STD, 45), -SAMPLE_CLIP, SAMPLE_CLIP)
        _, _, reasons = measure(coeffs, required_names)
        if reasons:
            print(f"Skipped a sampled body: {describe(reasons)}")
        else:
            bodies.append(coeffs)
    return bodies


def run_jobs(jobs):
    with mp.get_context("spawn").Pool(max(1, mp.cpu_count() - 2)) as pool:
        results = pool.map(evaluate, jobs)
    return [r for r, _ in results], [f for _, fs in results for f in fs]


def select(rows, **conditions):
    return [r for r in rows if all(r[k] == v for k, v in conditions.items())]


def mean_of(rows, key):
    return float(np.nanmean([r[key] for r in rows]))


def write_csv(path, rows):
    fields = list(dict.fromkeys(k for r in rows for k in r)) or ["body"]
    with open(path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)


def failure_lines(failures):
    if not failures:
        return "No measurement failures."
    lines = [f"- {stage}: {sum(f['stage'] == stage for f in failures)} events"
             for stage in sorted({f["stage"] for f in failures})]
    stopped = len({(f["body"], f["method"], f["lam"], f["num_fit"])
                   for f in failures if f["action"] == "stop fit"})
    reasons = sorted({f["reason"].split(": ")[-1] for f in failures})
    lines.append(f"- fits stopped by a failure: {stopped}")
    lines.append("- reasons seen: " + "; ".join(reasons))
    return "\n".join(lines)


LIMITS = """## Limits

Main limit: this test is synthetic. Ground-truth bodies come from MHR's own
shape space and measurements are mesh cuts (plus synthetic Gaussian noise if
enabled). It shows how much shape a few circumferences determine *inside the
model*; it does not prove accuracy on real people, whose bodies are not MHR
samples and whose tape measurements are taken at different landmarks.

Second limit: with pose/scale parameters at default, identity coefficients
barely change height or limb length, so absolute vertex errors are small for
every method. Compare methods relative to the mean body. Fits only move the 20
body coefficients; head and hand coefficients stay 0.
"""


def header_text(noise):
    noise_text = (f"Fit targets = true measurements + N(0, {noise:g} cm) noise (tape error), "
                  f"seeded per body. All errors compare against the noise-free truth."
                  if noise > 0 else "Fit targets are the exact, noise-free measurements.")
    return f"""{noise_text}

Bodies: {NUM_BODIES} random identities (seed {SEED}), c ~ N(0, {SAMPLE_STD:g}) clipped to
+-{SAMPLE_CLIP:g}, all 45 identity coefficients. LOD 1, pose and expression at 0.
Split: bodies 0-{NUM_SELECT - 1} choose lam, bodies {NUM_SELECT}-{NUM_BODIES - 1} report.
All errors in cm (MHR vertex units). "vertex err" = mean per-vertex Euclidean
distance over the full mesh. Measurement columns = mean absolute error.
Coefficient errors are unitless L2 norms."""


def new_axes(title, xlabel):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(7, 4))
    ax.set_title(title)
    ax.set_xlabel(xlabel)
    ax.set_ylabel("Mean per-vertex error (cm)")
    ax.grid(True, alpha=0.25)
    ax.spines[["top", "right"]].set_visible(False)
    return fig, ax


def run_lambda_experiment(noise, suffix):
    all_names = LAMBDA_FIT + LAMBDA_HELDOUT
    bodies = sample_bodies(all_names)
    select_ids, report_ids = range(NUM_SELECT), range(NUM_SELECT, NUM_BODIES)

    def job(i, method, lam):
        return (i, bodies[i], method, lam, noise, LAMBDA_FIT, all_names)

    rows, failures = run_jobs(
        [job(i, "mean", 0.0) for i in select_ids]
        + [job(i, "noreg", 0.0) for i in select_ids]
        + [job(i, "ridge", lam) for lam in LAMBDAS for i in select_ids])
    lam_errors = [mean_of(select(rows, method="ridge", lam=lam), "vertex_err_cm")
                  for lam in LAMBDAS]
    best_lam = LAMBDAS[int(np.argmin(lam_errors))]
    print("Selection vertex error per lam:", dict(zip(LAMBDAS, np.round(lam_errors, 3))))

    report_rows, report_failures = run_jobs(
        [job(i, "mean", 0.0) for i in report_ids]
        + [job(i, "noreg", 0.0) for i in report_ids]
        + [job(i, "ridge", best_lam) for i in report_ids])

    write_csv(RESULTS_DIR / f"measurement_recovery{suffix}.csv", rows + report_rows)
    write_csv(RESULTS_DIR / f"measurement_recovery{suffix}_failures.csv",
              failures + report_failures)

    methods = [("mean", 0.0, "mean body"), ("noreg", 0.0, "no regularization"),
               ("ridge", best_lam, f"ridge (lam={best_lam:g})")]
    mean_err = mean_of(select(report_rows, method="mean"), "vertex_err_cm")
    lines = ["| method | vertex err | % of mean-body | bust | waist | hip | height | thigh "
             "| upper arm | coef L2 (45) | coef L2 (body 20) |", "|" + "---|" * 11]
    for method, lam, label in methods:
        group = select(report_rows, method=method, lam=lam)
        err = mean_of(group, "vertex_err_cm")
        lines.append(f"| {label} | {err:.3f} | {100 * err / mean_err:.0f}% | "
                     + " | ".join(f"{mean_of(group, f'{n}_err_cm'):.2f}" for n in all_names)
                     + f" | {mean_of(group, 'coef_l2_all45'):.2f}"
                     f" | {mean_of(group, 'coef_l2_body20'):.2f} |")
    lam_lines = "\n".join(f"| {lam:g} | {err:.3f} |" for lam, err in zip(LAMBDAS, lam_errors))

    summary = f"""# Measurement recovery: bust, waist, hip -> full MHR body

{header_text(noise)}
bust/waist/hip are fitted; height/thigh/upper arm are held out.

## Report split ({len(report_ids)} bodies), mean over bodies

{chr(10).join(lines)}

## Lam selection (selection split, mean vertex error in cm)

| lam | vertex err |
|---|---|
{lam_lines}

Chosen lam = {best_lam:g}. Plot: `vertex_error_vs_lambda{suffix}.png`.

## Measurement failures (all fits, both splits; details in `measurement_recovery{suffix}_failures.csv`)

{failure_lines(failures + report_failures)}

{LIMITS}"""
    (RESULTS_DIR / f"measurement_recovery{suffix}_summary.md").write_text(summary)
    print(summary)

    fig, ax = new_axes(f"Full-mesh error vs lambda (selection split, noise {noise:g} cm)",
                       "lambda")
    ax.plot(LAMBDAS, lam_errors, marker="o", lw=2, color="#2a6fdb", label="ridge")
    ax.axhline(mean_of(select(rows, method="mean"), "vertex_err_cm"), ls="--", lw=1.5,
               color="#666666", label="mean body")
    ax.axhline(mean_of(select(rows, method="noreg"), "vertex_err_cm"), ls=":", lw=1.5,
               color="#c2410c", label="no regularization")
    ax.set_xscale("log")
    ax.set_xticks(LAMBDAS, [f"{lam:g}" for lam in LAMBDAS])
    ax.legend(frameon=False)
    fig.tight_layout()
    fig.savefig(RESULTS_DIR / f"vertex_error_vs_lambda{suffix}.png", dpi=150)


def run_count_experiment(noise, suffix):
    all_names = COUNT_ORDER + COUNT_HELDOUT
    bodies = sample_bodies(all_names)
    select_ids, report_ids = range(NUM_SELECT), range(NUM_SELECT, NUM_BODIES)

    def job(i, method, lam, k):
        return (i, bodies[i], method, lam, noise, COUNT_ORDER[:k], all_names)

    # 1. Choose lam separately for every K on the selection split.
    rows, failures = run_jobs(
        [job(i, "mean", 0.0, 3) for i in select_ids]
        + [job(i, "noreg", 0.0, k) for k in COUNT_SIZES for i in select_ids]
        + [job(i, "ridge", lam, k) for k in COUNT_SIZES for lam in LAMBDAS
           for i in select_ids])
    best_lam, select_lines = {}, []
    for k in COUNT_SIZES:
        errors = [mean_of(select(rows, method="ridge", lam=lam, num_fit=k), "vertex_err_cm")
                  for lam in LAMBDAS]
        best_lam[k] = LAMBDAS[int(np.argmin(errors))]
        select_lines.append(f"| {k} | " + " | ".join(f"{e:.3f}" for e in errors)
                            + f" | {best_lam[k]:g} |")

    # 2. Report split.
    report_rows, report_failures = run_jobs(
        [job(i, "mean", 0.0, 3) for i in report_ids]
        + [job(i, method, lam, k) for k in COUNT_SIZES
           for method, lam in [("noreg", 0.0), ("ridge", best_lam[k])]
           for i in report_ids])

    write_csv(RESULTS_DIR / f"measurement_count{suffix}.csv", rows + report_rows)
    write_csv(RESULTS_DIR / f"measurement_count{suffix}_failures.csv",
              failures + report_failures)

    mean_rows = select(report_rows, method="mean")
    mean_err = mean_of(mean_rows, "vertex_err_cm")
    lines = ["| K | measurements fitted | method | vertex err | % of mean-body "
             "| fitted MAE | calf (held out) | forearm (held out) | coef L2 (body 20) |",
             "|" + "---|" * 9,
             f"| 0 | none | mean body | {mean_err:.3f} | 100% | - "
             f"| {mean_of(mean_rows, 'calf_err_cm'):.2f} "
             f"| {mean_of(mean_rows, 'forearm_err_cm'):.2f} "
             f"| {mean_of(mean_rows, 'coef_l2_body20'):.2f} |"]
    plot_errors = {"noreg": [], "ridge": []}
    for k in COUNT_SIZES:
        for method, lam, label in [("noreg", 0.0, "no reg"),
                                   ("ridge", best_lam[k], f"ridge lam={best_lam[k]:g}")]:
            group = select(report_rows, method=method, lam=lam, num_fit=k)
            err = mean_of(group, "vertex_err_cm")
            plot_errors[method].append(err)
            fitted_mae = np.mean([mean_of(group, f"{n}_err_cm") for n in COUNT_ORDER[:k]])
            lines.append(f"| {k} | {', '.join(COUNT_ORDER[:k])} | {label} | {err:.3f} "
                         f"| {100 * err / mean_err:.0f}% | {fitted_mae:.2f} "
                         f"| {mean_of(group, 'calf_err_cm'):.2f} "
                         f"| {mean_of(group, 'forearm_err_cm'):.2f} "
                         f"| {mean_of(group, 'coef_l2_body20'):.2f} |")

    summary = f"""# How many tape measurements? Vertex error vs number of measurements

{header_text(noise)}
Measurements are added in this order: {', '.join(COUNT_ORDER)}.
calf and forearm are never fitted (held out). lam is chosen per K on the
selection split.

## Report split ({len(report_ids)} bodies), mean over bodies

{chr(10).join(lines)}

Plot: `vertex_error_vs_count{suffix}.png`.

## Lam selection per K (selection split, mean vertex error in cm)

| K | {' | '.join(f'lam={lam:g}' for lam in LAMBDAS)} | chosen |
|{'---|' * (len(LAMBDAS) + 2)}
{chr(10).join(select_lines)}

## Measurement failures (all fits, both splits; details in `measurement_count{suffix}_failures.csv`)

{failure_lines(failures + report_failures)}

{LIMITS}"""
    (RESULTS_DIR / f"measurement_count{suffix}_summary.md").write_text(summary)
    print(summary)

    fig, ax = new_axes(f"Full-mesh error vs number of measurements "
                       f"(report split, noise {noise:g} cm)", "number of measurements fitted")
    ax.plot(COUNT_SIZES, plot_errors["ridge"], marker="o", lw=2, color="#2a6fdb",
            label="ridge (lam chosen per K)")
    ax.plot(COUNT_SIZES, plot_errors["noreg"], marker="s", lw=2, color="#c2410c",
            label="no regularization")
    ax.axhline(mean_err, ls="--", lw=1.5, color="#666666", label="mean body")
    ax.set_xticks(COUNT_SIZES)
    ax.set_ylim(bottom=0)
    ax.legend(frameon=False)
    fig.tight_layout()
    fig.savefig(RESULTS_DIR / f"vertex_error_vs_count{suffix}.png", dpi=150)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--experiment", choices=["lambda", "count"], default="lambda")
    parser.add_argument("--noise-cm", type=float, default=0.0,
                        help="std of Gaussian noise added to the fitted measurements (cm)")
    args = parser.parse_args()
    suffix = f"_noise{args.noise_cm:g}cm" if args.noise_cm > 0 else ""
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    if args.experiment == "lambda":
        run_lambda_experiment(args.noise_cm, suffix)
    else:
        run_count_experiment(args.noise_cm, suffix)


if __name__ == "__main__":
    main()
