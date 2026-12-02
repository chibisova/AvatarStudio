#pragma once

#include "nodegraph/node.h"

namespace ng {
class NodeRegistry;
}

namespace human {

namespace NodeTypes {
// Kept from the MHR-only version so saved graphs still load.
inline const QString Viewport = QStringLiteral("mhr.viewport");
} // namespace NodeTypes

// Sink marking a mesh (any representation) for display in the 3D viewer.
// No side effects: ViewportBridge forwards the mesh when this node succeeds.
class ViewportNode : public ng::Node
{
public:
    ViewportNode();
    bool execute(ng::ExecutionContext& context, QString& error) override;
};

// DataType::Mesh carries human::HumanMeshPtr. Idempotent.
void registerHumanDataTypes();
void registerHumanNodes(ng::NodeRegistry& registry);

} // namespace human
