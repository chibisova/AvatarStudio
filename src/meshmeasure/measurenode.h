#pragma once

#include "meshmeasure/measurementprovider.h"
#include "nodegraph/node.h"

namespace ng {
class NodeRegistry;
}

namespace measure {

namespace NodeTypes {
// Kept from the MHR-only version so saved graphs still load.
inline const QString MeshMeasure = QStringLiteral("mhr.measure");
} // namespace NodeTypes

// Measures any mesh with the first compatible MeasurementProvider. Fails
// with an "Unsupported: ..." error when no provider accepts the mesh.
// Succeeds if at least one measurement was taken; failed measurements stay
// in the output with their error.
class MeshMeasureNode : public ng::Node
{
public:
    explicit MeshMeasureNode(ProviderRegistryPtr providers);
    bool execute(ng::ExecutionContext& context, QString& error) override;

private:
    ProviderRegistryPtr m_providers;
};

// Registers the measurement data types and the Anthropometric Measurement node.
void registerMeshMeasureNode(ng::NodeRegistry& registry, ProviderRegistryPtr providers);

} // namespace measure
