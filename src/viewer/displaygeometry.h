#pragma once

#include "human/humanmesh.h"

#include <vector>

namespace viewer {

// The viewer's own frame: cm, subject's left +X, up +Y, forward +Z
// (the frame the existing camera and lighting were built for; equal to MHR).
human::CoordinateSystem displayCoordinateSystem();

// A mesh converted into the display frame. Always a new copy: the source
// HumanMesh is never modified.
struct DisplayGeometry
{
    std::vector<QVector3D> positions;     // per vertex, display frame
    std::vector<QVector3D> normals;       // per vertex if the mesh provided them, else empty
    std::vector<std::int32_t> triangles;  // winding reversed when the transform mirrors
    bool mirrored = false;                // source handedness differed from the display's
};

// Positions: change of basis + unit scale. Normals: change of basis only
// (orthogonal), so they stay unit length. Winding: reversed for mirroring
// transforms so faces keep pointing outward. `mesh` must be valid.
DisplayGeometry toDisplayGeometry(const human::HumanMesh& mesh,
                                  const human::CoordinateSystem& display = displayCoordinateSystem());

// Area-weighted face normal of triangle `t` (from winding), for tests and
// flat shading.
QVector3D faceNormal(const std::vector<QVector3D>& positions,
                     const std::vector<std::int32_t>& triangles, int t);

} // namespace viewer
