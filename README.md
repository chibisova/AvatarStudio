# AvatarStudio

Interactive viewer for exploring the identity (body shape) parameters of
[MHR](https://github.com/facebookresearch/MHR), Meta's Momentum Human Rig.

The project has two parts:

- **C++ / Qt viewer** — renders the MHR mesh with OpenGL and exposes each
  identity parameter as a slider. Hovering a slider shows a heatmap of which
  vertices that parameter influences.
- **Python fitting** — scripts that export MHR data for the viewer, analyse
  the identity parameters, and prototype fitting MHR to user-given body
  measurements (bust, waist, hips).

> Work in progress.

<img src="docs/screenshot.png" alt="AvatarStudio viewer" width="640">

## Repository layout

```
AvatarStudio/
├── CMakeLists.txt        # Qt viewer build
├── src/                  # C++ viewer sources
├── models/               # Mesh data generated from MHR, loaded by the viewer
└── python-fitting/
    ├── export/           # Export MHR data to models/ (.bin, .obj)
    ├── measurements/     # Circumference measurement + fitting prototype
    ├── analysis/         # Parameter / measurement analysis
    └── visualization/    # Matplotlib visualisations of identity parameters
```

## C++ viewer

### Features

- 45 identity parameters as sliders, grouped into Body (0–19),
  Head (20–39) and Hands (40–44) tabs
- Live mesh deformation from the MHR identity basis
- Influence heatmap on slider hover
- Camera with orbit, pan and zoom (mouse + wheel); Reset button

### Node Graph tab

A visual editor for building and running different pipelines as graphs of nodes.
Built for experiments on the reconstruction error of 3D morphable models
(3DMMs): a graph generates a body mesh from model parameters, measures it
(waist, bust, hip circumferences), and compares the result with target tape
measurements, reporting the error per measurement and overall (MAE). Changing
parameters and re-running shows the new mesh and error immediately, so
different shapes and targets are quick to try. 

> Only MHR is supported for now; comparing the outputs of different 3DMMs in one graph is planned future work.

<img src="docs/screenshot2.png" alt="Node Graph tab" width="640">

- **Canvas** — right-click (or **Add Node**) to add nodes; drag from pin to
  pin to connect; Alt-click a pin to disconnect; Delete removes the
  selection; **F** frames all nodes.
- **Nodes** — MHR Parameters → MHR Mesh, 3D Viewport (sends the mesh to the
  3D Viewer tab), Anthropometric Measurement, Target Measurements,
  Measurement Comparison, plus basic number/text inputs, Multiply and Output.
- **Running** — **Run Graph** (Ctrl+R) runs everything; **Run Selected Node**
  (Ctrl+Shift+R) runs a node and its upstream; results are cached and only
  invalidated nodes re-run. **Clear Results** drops all caches.
- **Properties panel** (right) — name, editable properties, execution status,
  result and pin connections of the selected node.
- **Result preview** — opens next to the canvas when a run sends a mesh to a
  3D Viewport node; toggle it with the **Preview** toolbar button.
- **Bottom panels** — execution log and Experiment Results (measurement
  comparison tables).
- **Examples / Save / Load** — example graphs from the **Examples** menu;
  graphs are saved as JSON and the last one is reopened on start.
  **Capture Viewer Parameters** copies the 3D Viewer's slider values into the
  selected MHR Parameters node.

### Requirements

- Qt 6 (Widgets, OpenGLWidgets)
- CMake ≥ 3.21
- C++17 compiler

### Build

Open `CMakeLists.txt` in Qt Creator, or:

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/macos
cmake --build build
```

**Note:** model paths are currently hardcoded as `../../models/...`, relative
to the working directory. Run the app from a directory two levels below the
project root (e.g. Qt Creator's default `build/<kit>/`).

### Model data

| File | Used for |
|---|---|
| `models/mhr_identity.bin` | Base vertices, identity basis, faces (main mesh data) |
| `models/mhr_identity0.obj` | Initial mesh / camera framing |
| `models/mhr_identity{0,1,2}_{-2,+2}.obj` | Min/max shapes for the first three parameters (loaded, not yet used) |

`mhr_identity.bin` layout (little-endian):

```
uint32 vertexCount
uint32 parameterCount
uint32 faceCount
float32[vertexCount * 3]                  base vertices
float32[parameterCount * vertexCount * 3] identity basis
int32[faceCount * 3]                      triangle indices
```

## Python fitting

### Setup

The scripts depend on the `mhr` package and its model assets. Clone MHR and
set up its environment following
[its README](https://github.com/facebookresearch/MHR#installation):

```bash
git clone https://github.com/facebookresearch/MHR.git
cd MHR
pixi install
pixi run download-assets
pixi add matplotlib scipy trimesh
```

Then run scripts from inside the MHR environment, e.g.:

```bash
cd MHR
pixi run python ../python-fitting/export/export_mhr_identity.py
```

Scripts write their output to the current directory; copy results into
`models/` manually.

### Scripts

- `export/export_mhr_identity.py` — writes `mhr_identity.bin` (LOD 1,
  first 45 identity parameters)
- `export/export_shapes.py` — exports per-parameter `.obj` meshes
- `measurements/measurement_engine.py` — circumference measurement on the
  MHR mesh
- `measurements/test_mhr_fitting.py` — fitting prototype: estimates a
  measurement Jacobian (waist, bust, hip vs. body parameters) and iteratively
  solves for identity coefficients that hit target measurements

## Credits

Built on [MHR](https://github.com/facebookresearch/MHR) by Meta, licensed
under Apache 2.0. Meshes in `models/` are generated from MHR.
