#include "viewer/displaygeometry.h"

#include <utility>

namespace viewer {

human::CoordinateSystem displayCoordinateSystem()
{
    return human::CoordinateSystem{ human::LengthUnit::Centimetre, human::Axis::PosX,
                                    human::Axis::PosY, human::Axis::PosZ };
}

DisplayGeometry toDisplayGeometry(const human::HumanMesh& mesh,
                                  const human::CoordinateSystem& display)
{
    DisplayGeometry geometry;
    geometry.triangles = mesh.topology->triangles;

    const human::CoordinateTransform transform =
        human::CoordinateTransform::between(mesh.coordinates, display);

    if (transform.isIdentity()) {
        geometry.positions = mesh.positions;
        geometry.normals = mesh.normals;
        return geometry;
    }

    geometry.positions.reserve(mesh.positions.size());
    for (const QVector3D& p : mesh.positions)
        geometry.positions.push_back(transform.mapPosition(p));

    geometry.normals.reserve(mesh.normals.size());
    for (const QVector3D& n : mesh.normals)
        geometry.normals.push_back(transform.mapNormal(n));

    geometry.mirrored = transform.reversesHandedness();
    if (geometry.mirrored) {
        for (std::size_t i = 0; i + 2 < geometry.triangles.size(); i += 3)
            std::swap(geometry.triangles[i + 1], geometry.triangles[i + 2]);
    }
    return geometry;
}

QVector3D faceNormal(const std::vector<QVector3D>& positions,
                     const std::vector<std::int32_t>& triangles, int t)
{
    const QVector3D& a = positions[triangles[3 * t]];
    const QVector3D& b = positions[triangles[3 * t + 1]];
    const QVector3D& c = positions[triangles[3 * t + 2]];
    return QVector3D::crossProduct(b - a, c - a);
}

} // namespace viewer
