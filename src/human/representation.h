#pragma once

#include "human/humanmesh.h"

#include <QString>

#include <vector>

namespace human {

struct ParameterDefinition
{
    QString name;
    float minimum = -1.0f;
    float maximum = 1.0f;
    float defaultValue = 0.0f;
};

// Describes one parameter vector of a representation (shape, pose, ...).
class ParameterSpace
{
public:
    ParameterSpace() = default;
    ParameterSpace(QString spaceId, std::vector<ParameterDefinition> parameters);

    const QString& spaceId() const { return m_spaceId; }
    const std::vector<ParameterDefinition>& parameters() const { return m_parameters; }
    int size() const { return int(m_parameters.size()); }
    std::vector<float> defaults() const;
    // Correct length and finite values. Ranges are UI hints, not enforced.
    bool validate(const std::vector<float>& values, QString* error) const;

private:
    QString m_spaceId;
    std::vector<ParameterDefinition> m_parameters;
};

inline const QString kShapeSpace = QStringLiteral("shape");
inline const QString kPoseSpace = QStringLiteral("pose");
inline const QString kExpressionSpace = QStringLiteral("expression");

// What every representation provides: identity and output conventions.
// Everything else is an optional capability, queried with capability<T>().
class HumanRepresentation
{
public:
    virtual ~HumanRepresentation() = default;

    virtual QString id() const = 0;          // "mhr"
    virtual QString displayName() const = 0; // "MHR"
    virtual QString variant() const = 0;     // "lod1"
    // Fixed topology of every generated mesh; nullptr if it varies per mesh.
    virtual TopologyPtr topology() const = 0;
    virtual CoordinateSystem coordinates() const = 0;

    // The capability interface if this representation implements it, else nullptr.
    template <class Capability>
    const Capability* capability() const
    {
        return dynamic_cast<const Capability*>(this);
    }
};

// ---- Capabilities (mixins a representation may also inherit) ---------------

class ShapeCapability
{
public:
    virtual ~ShapeCapability() = default;
    virtual const ParameterSpace& shapeSpace() const = 0;
};

class PoseCapability
{
public:
    virtual ~PoseCapability() = default;
    virtual const ParameterSpace& poseSpace() const = 0;
};

class ExpressionCapability
{
public:
    virtual ~ExpressionCapability() = default;
    virtual const ParameterSpace& expressionSpace() const = 0;
};

// Parameter values for generation, one vector per supported space.
struct ModelState
{
    std::vector<ParameterVector> parameters;
    const ParameterVector* find(const QString& space) const;
};

class MeshGenerationCapability
{
public:
    virtual ~MeshGenerationCapability() = default;
    // Fails (nullptr + error) for spaces the representation does not support.
    virtual HumanMeshPtr generate(const ModelState& state, QString* error) const = 0;
};

// "Representation 'MHR' does not support pose."
QString unsupportedCapabilityError(const HumanRepresentation& representation,
                                   const QString& capability);

} // namespace human
