"""
Measure Mesh (AvatarStudio boundary)
====================================

PURPOSE
    Command-line entry point used by AvatarStudio's Anthropometric
    Measurement node. Measures a mesh with measurement_engine.py using the
    definitions in models/mhr_measurements.json.

DOES NOT
    Define measurements or change the algorithm: planes, anchors and units
    come from the definitions file (exported by
    export/export_measurement_definitions.py); the geometry is
    measurement_engine.measure_circumference, called exactly as
    experiments/locked_edit.py calls it. Needs only NumPy (no torch / MHR).

PROTOCOL
    python measure_mesh.py --mesh MESH.bin --definitions DEFS.json [--only k1,k2]

    MESH.bin (little endian):
        uint32 vertex_count, uint32 face_count,
        float32[vertex_count * 3] vertices (cm, +Y up, MHR LOD 1 rest pose),
        int32[face_count * 3] faces
    stdout: one JSON object
        {"format": "avatarstudio.measurements", "version": 1,
         "measurements": [{"key", "label", "unit", "value" (or null),
                           "error" (if failed), "loop_count", "point_count"}]}
    Exit code 0 when the request was valid (individual measurements may
    still fail and carry "error"); 2 on an invalid request (message on stderr).
"""
import argparse
import contextlib
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from measurement_engine import measure_circumference  # noqa: E402


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(2)


def read_mesh(path):
    data = Path(path).read_bytes()
    if len(data) < 8:
        fail("Mesh file is truncated.")
    vertex_count, face_count = np.frombuffer(data, dtype="<u4", count=2)
    expected = 8 + vertex_count * 12 + face_count * 12
    if len(data) != expected:
        fail(f"Mesh file has {len(data)} bytes, expected {expected}.")
    vertices = np.frombuffer(data, dtype="<f4", count=vertex_count * 3, offset=8)
    faces = np.frombuffer(data, dtype="<i4", count=face_count * 3,
                          offset=8 + vertex_count * 12)
    return vertices.reshape(-1, 3), faces.reshape(-1, 3).astype(np.int64)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mesh", required=True)
    parser.add_argument("--definitions", required=True)
    parser.add_argument("--only", default="")
    args = parser.parse_args()

    definitions = json.loads(Path(args.definitions).read_text())
    if definitions.get("format") != "avatarstudio.mhr_measurements":
        fail("Not an avatarstudio.mhr_measurements file.")
    vertices, faces = read_mesh(args.mesh)

    model = definitions["model"]
    if len(vertices) != model["vertex_count"] or len(faces) != model["face_count"]:
        fail(f"Mesh has {len(vertices)} vertices / {len(faces)} faces; definitions are for "
             f"{model['vertex_count']} / {model['face_count']} (MHR LOD 1).")
    if faces.size and (faces.min() < 0 or faces.max() >= len(vertices)):
        fail("Face indices out of range.")

    only = {k for k in args.only.split(",") if k}
    results = []
    for definition in definitions["measurements"]:
        if only and definition["key"] not in only:
            continue
        entry = {"key": definition["key"], "label": definition["label"],
                 "unit": definition["unit"]}
        if definition["kind"] != "plane_circumference":
            entry.update(value=None, error=f"Unsupported kind {definition['kind']}")
            results.append(entry)
            continue

        origin = np.asarray(definition["plane_origin"], dtype=float)
        normal = np.asarray(definition["plane_normal"], dtype=float)
        # measure_circumference prints timings; keep stdout for the JSON reply.
        with contextlib.redirect_stdout(sys.stderr):
            value, info = measure_circumference(
                vertices, faces, origin, normal, origin,
                anchor_vertex=definition.get("anchor_vertex"))
        entry["value"] = None if value is None else float(value)
        if value is None:
            entry["error"] = info.get("error", "unknown")
        entry["loop_count"] = info.get("loop_count")
        entry["point_count"] = info.get("point_count")
        results.append(entry)

    json.dump({"format": "avatarstudio.measurements", "version": 1,
               "measurements": results}, sys.stdout)
    sys.stdout.write("\n")


if __name__ == "__main__":
    main()
