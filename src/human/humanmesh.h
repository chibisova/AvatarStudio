#pragma once

#include "human/coordinates.h"

#include <QMetaType>
#include <QString>
#include <QVector3D>

#include <cstdint>
#include <memory>
#include <vector>

namespace human {

enum class PoseState { Unknown, Rest, Posed };
QString poseStateName(PoseState state);

// Connectivity shared by every mesh of one model variant. Immutable once
// created; held through TopologyPtr so meshes never copy their faces.
struct Topology
{
    QString id;                          // vertex order/meaning, e.g. "mhr.lod1"
    int vertexCount = 0;
    std::vector<std::int32_t> triangles; // 3 indices per triangle, CCW = outward

    int triangleCount() const { return int(triangles.size() / 3); }
    bool validate(QString* error) const;
};
using TopologyPtr = std::shared_ptr<const Topology>;

// One named parameter vector, e.g. space "shape" with 45 values.
struct ParameterVector
{
    QString space;
    std::vector<float> values;

    bool operator==(const ParameterVector& other) const
    {
        return space == other.space && values == other.values;
    }
};

// Optional provenance of a mesh.
struct MeshSource
{
    QString representationId;   // "mhr"; empty for imported / unknown meshes
    QString variant;            // e.g. "lod1"
    PoseState pose = PoseState::Unknown;
    std::vector<ParameterVector> parameters;

    const ParameterVector* find(const QString& space) const;
};

// Representation-independent mesh. Owns its positions (and optional
// normals); shares its topology. Treated as immutable once wrapped in a
// HumanMeshPtr - consumers that need different coordinates make their own
// converted copies.
struct HumanMesh
{
    std::vector<QVector3D> positions; // topology->vertexCount entries
    std::vector<QVector3D> normals;   // optional per-vertex normals; empty = not provided
    TopologyPtr topology;
    CoordinateSystem coordinates;
    MeshSource source;

    int vertexCount() const { return int(positions.size()); }
    // Checks counts, index range, finite positions and coordinate system.
    bool validate(QString* error) const;
};
using HumanMeshPtr = std::shared_ptr<const HumanMesh>;

} // namespace human

Q_DECLARE_METATYPE(human::HumanMeshPtr)
