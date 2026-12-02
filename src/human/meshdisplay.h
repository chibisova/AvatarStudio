#pragma once

#include "human/humanmesh.h"

#include <vector>

namespace human {

// What graph integration and controllers need from a 3D view. Implemented by
// the OpenGL viewer; tests use fakes. No OpenGL or widgets here.
class MeshDisplay
{
public:
    virtual ~MeshDisplay() = default;

    // Shows `mesh` (converted to the display's coordinate system as needed;
    // the mesh itself is never modified). False + error if it is invalid.
    virtual bool displayMesh(const HumanMeshPtr& mesh, QString* error) = 0;
    virtual HumanMeshPtr displayedMesh() const = 0;

    // Per-vertex overlay values in [0, 1] for the displayed mesh (heatmap).
    // An empty vector clears the overlay; a wrong size is ignored.
    virtual void setVertexOverlay(std::vector<float> values) = 0;
};

} // namespace human
