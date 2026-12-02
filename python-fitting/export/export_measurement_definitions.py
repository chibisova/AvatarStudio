"""
Export Measurement Definitions
==============================

PURPOSE
    Write the circumference definitions used by the experiments to
    models/mhr_measurements.json, so AvatarStudio can measure meshes with
    measurement_engine.py WITHOUT torch or the MHR package at runtime.
    Also write reference values from the original Python pipeline, which the
    C++ tests compare against.

WHAT IS EXPORTED (nothing is redefined here)
    - Joint pairs:    experiments/measurement_recovery.py CIRCUMFERENCES
    - Anchor vertices: experiments/locked_edit.py ANCHORS (latest rule)
    - Plane:          origin = midpoint of the two joints, normal = upper - lower
                      (same as locked_edit.measure)
    - Joint positions: skeleton state at identity 0, pose 0, LOD 1.

ASSUMPTION CHECKED HERE
    At pose 0 the joints used do not move with the 45 identity coefficients,
    and the MHR forward mesh equals the linear blend shapes exported in
    mhr_identity.bin. Both are asserted on random bodies; the export stops
    if either fails, because fixed planes would then be wrong.

Run from the MHR directory:
    pixi run python ../python-fitting/export/export_measurement_definitions.py
"""
import contextlib
import io
import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python-fitting" / "measurements"))
sys.path.insert(0, str(ROOT / "python-fitting" / "experiments"))

with contextlib.redirect_stdout(io.StringIO()):
    import measurement_recovery as M  # noqa: E402
    import locked_edit as L  # noqa: E402

EXPORT = ["waist", "bust", "hip"]
LABELS = {"waist": "Waist circumference", "bust": "Bust circumference",
          "hip": "Hip circumference"}
DEFINITIONS_PATH = ROOT / "models" / "mhr_measurements.json"
REFERENCE_PATH = ROOT / "tests" / "data" / "mhr_measurement_reference.json"
REFERENCE_SEED = 7
REFERENCE_BODIES = 5
JOINT_TOLERANCE_CM = 1e-4
LINEAR_TOLERANCE_CM = 1e-3


def joint_positions(skeleton_state, m, names):
    return {j: skeleton_state[m.skeleton.joint_index(j), :3].astype(float) for j in names}


def main():
    m = M.model()
    joint_names = sorted({j for name in EXPORT for j in M.CIRCUMFERENCES[name]})

    base_vertices, base_state = m.generate_mesh(np.zeros(45))
    base_joints = joint_positions(base_state, m, joint_names)

    blend = m.mhr_model.character.blend_shape
    base_shape = np.asarray(blend.base_shape)
    basis = np.asarray(blend.shape_vectors[:45])

    rng = np.random.default_rng(REFERENCE_SEED)
    bodies = [np.zeros(45)] + [np.clip(rng.normal(size=45), -2.5, 2.5)
                               for _ in range(REFERENCE_BODIES - 1)]
    references = []
    for coeffs in bodies:
        vertices, state = m.generate_mesh(coeffs)
        joints = joint_positions(state, m, joint_names)
        joint_shift = max(np.abs(joints[j] - base_joints[j]).max() for j in joint_names)
        assert joint_shift < JOINT_TOLERANCE_CM, f"joints move with identity ({joint_shift} cm)"
        linear = base_shape + np.tensordot(coeffs, basis, 1)
        linear_error = np.abs(vertices - linear).max()
        assert linear_error < LINEAR_TOLERANCE_CM, f"forward != blend shapes ({linear_error} cm)"

        _, values, reasons = L.measure(coeffs, EXPORT)
        references.append({
            "coefficients": [float(c) for c in coeffs],
            "values_cm": {k: (None if v is None else float(v)) for k, v in values.items()},
            "failures": reasons,
            "max_forward_minus_linear_cm": float(linear_error),
        })

    definitions = []
    for name in EXPORT:
        lower, upper = M.CIRCUMFERENCES[name]
        origin = (base_joints[lower] + base_joints[upper]) / 2.0
        definitions.append({
            "key": name,
            "label": LABELS[name],
            "kind": "plane_circumference",
            "unit": "cm",
            "joints": [lower, upper],
            "plane_origin": origin.tolist(),
            "plane_normal": (base_joints[upper] - base_joints[lower]).tolist(),
            "anchor_vertex": L.ANCHORS.get(name),
        })

    DEFINITIONS_PATH.write_text(json.dumps({
        "format": "avatarstudio.mhr_measurements",
        "version": 1,
        "source": "python-fitting/export/export_measurement_definitions.py",
        "definition_sources": {
            "joints": "python-fitting/experiments/measurement_recovery.py CIRCUMFERENCES",
            "anchors": "python-fitting/experiments/locked_edit.py ANCHORS",
            "algorithm": "python-fitting/measurements/measurement_engine.py measure_circumference",
        },
        "model": {"lod": 1, "identity_parameters": 45, "pose": "zero",
                  "vertex_count": int(base_vertices.shape[0]),
                  "face_count": int(len(m.faces)), "units": "cm", "up_axis": "+Y"},
        "joint_positions_cm": {j: p.tolist() for j, p in base_joints.items()},
        "measurements": definitions,
    }, indent=2) + "\n")

    REFERENCE_PATH.parent.mkdir(parents=True, exist_ok=True)
    REFERENCE_PATH.write_text(json.dumps({
        "description": "Values from locked_edit.measure (torch MHR forward pass + "
                       "measurement_engine) for C++ boundary tests.",
        "seed": REFERENCE_SEED,
        "bodies": references,
    }, indent=2) + "\n")

    print("Wrote", DEFINITIONS_PATH)
    print("Wrote", REFERENCE_PATH)
    for ref in references:
        print(" ", {k: (None if v is None else round(v, 3)) for k, v in ref["values_cm"].items()},
              ref["failures"] or "")


if __name__ == "__main__":
    main()
