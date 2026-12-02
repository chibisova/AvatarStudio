#include "humannodes/humannodes.h"

#include "human/humanmesh.h"
#include "nodegraph/noderegistry.h"

namespace human {

void registerHumanDataTypes()
{
    ng::registerPayloadMetaType(ng::DataType::Mesh, QMetaType::fromType<HumanMeshPtr>());
}

ViewportNode::ViewportNode()
    : ng::Node(NodeTypes::Viewport, QStringLiteral("3D Viewport"))
{
    addInput(QStringLiteral("mesh"), QStringLiteral("Mesh"), ng::DataType::Mesh);
}

bool ViewportNode::execute(ng::ExecutionContext& context, QString& error)
{
    const HumanMeshPtr mesh = context.inputs.value(QStringLiteral("mesh")).value<HumanMeshPtr>();
    if (!mesh) {
        error = QStringLiteral("Received an empty mesh.");
        return false;
    }
    if (!mesh->validate(&error))
        return false;
    context.summary = QStringLiteral("Shown in 3D Viewer");
    return true;
}

void registerHumanNodes(ng::NodeRegistry& registry)
{
    registerHumanDataTypes();
    registry.registerType<ViewportNode>(QStringLiteral("Mesh"),
                                        QStringLiteral("Displays a mesh in the 3D Viewer tab."));
}

} // namespace human
