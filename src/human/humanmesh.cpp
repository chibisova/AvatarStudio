#include "human/humanmesh.h"

#include <cmath>

namespace human {

QString poseStateName(PoseState state)
{
    switch (state) {
    case PoseState::Unknown: return QStringLiteral("unknown");
    case PoseState::Rest:    return QStringLiteral("rest");
    case PoseState::Posed:   return QStringLiteral("posed");
    }
    return QString();
}

bool Topology::validate(QString* error) const
{
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    if (vertexCount <= 0)
        return fail(QStringLiteral("Topology '%1' has no vertices.").arg(id));
    if (triangles.empty() || triangles.size() % 3 != 0)
        return fail(QStringLiteral("Topology '%1' has %2 indices (need a non-zero multiple of 3).")
                        .arg(id)
                        .arg(triangles.size()));
    for (std::int32_t index : triangles) {
        if (index < 0 || index >= vertexCount)
            return fail(QStringLiteral("Topology '%1' has index %2 outside 0..%3.")
                            .arg(id)
                            .arg(index)
                            .arg(vertexCount - 1));
    }
    return true;
}

const ParameterVector* MeshSource::find(const QString& space) const
{
    for (const ParameterVector& vector : parameters) {
        if (vector.space == space)
            return &vector;
    }
    return nullptr;
}

bool HumanMesh::validate(QString* error) const
{
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    if (!topology)
        return fail(QStringLiteral("Mesh has no topology."));
    if (!topology->validate(error))
        return false;
    if (int(positions.size()) != topology->vertexCount)
        return fail(QStringLiteral("Mesh has %1 positions, topology '%2' expects %3.")
                        .arg(positions.size())
                        .arg(topology->id)
                        .arg(topology->vertexCount));
    if (!normals.empty() && normals.size() != positions.size())
        return fail(QStringLiteral("Mesh has %1 normals for %2 positions.")
                        .arg(normals.size())
                        .arg(positions.size()));
    for (const QVector3D& p : positions) {
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
            return fail(QStringLiteral("Mesh has non-finite positions."));
    }
    return coordinates.isValid(error);
}

} // namespace human
