#include "humannodes/viewportbridge.h"

#include "human/meshdisplay.h"
#include "humannodes/humannodes.h"
#include "nodegraph/graph.h"

namespace human {

ViewportBridge::ViewportBridge(ng::Graph* graph, MeshDisplay* display, QObject* parent)
    : QObject(parent)
    , m_graph(graph)
    , m_display(display)
{
    connect(m_graph, &ng::Graph::nodeStateChanged, this, &ViewportBridge::onNodeStateChanged);
}

void ViewportBridge::onNodeStateChanged(const QString& nodeId)
{
    const ng::Node* node = m_graph->node(nodeId);
    if (!node || node->typeId() != NodeTypes::Viewport
        || node->status() != ng::NodeStatus::Success) {
        return;
    }

    // The viewport node succeeded, so its input is a valid cached output of
    // the upstream node.
    const ng::Connection* connection =
        m_graph->connectionToInput({ nodeId, QStringLiteral("mesh") });
    const ng::Node* upstream = connection ? m_graph->node(connection->from.nodeId) : nullptr;
    if (!upstream || !upstream->hasValidCache())
        return;

    const HumanMeshPtr mesh =
        upstream->cachedOutputs().value(connection->from.pinId).value<HumanMeshPtr>();
    QString error;
    if (!mesh || !m_display->displayMesh(mesh, &error)) {
        emit message(tr("3D Viewport '%1': %2")
                         .arg(node->displayName(), error.isEmpty() ? tr("no mesh") : error),
                     true);
        return;
    }

    emit message(tr("Mesh from '%1' shown in the 3D Viewer tab.").arg(upstream->displayName()),
                 false);
    emit meshDisplayed(mesh);
}

} // namespace human
