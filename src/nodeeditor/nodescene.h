#pragma once

#include "nodegraph/node.h"

#include <QGraphicsScene>
#include <QHash>
#include <QSet>

namespace ng {
class Graph;
class NodeRegistry;
} // namespace ng

class ConnectionItem;
class NodeItem;
class PinItem;
class QMenu;

// Mirrors a ng::Graph as graphics items and turns user interaction into
// model edits. The graph is the single source of truth: the scene never
// creates or deletes items on its own, it only reacts to graph signals.
class NodeScene : public QGraphicsScene
{
    Q_OBJECT

public:
    NodeScene(ng::Graph* graph, const ng::NodeRegistry* registry, QObject* parent = nullptr);
    ~NodeScene() override;

    ng::Graph* graph() const { return m_graph; }
    NodeItem* nodeItem(const QString& nodeId) const { return m_nodeItems.value(nodeId); }

    // Id of the single selected node; empty if none or several are selected.
    QString selectedNodeId() const;
    void selectNode(const QString& nodeId);

    // Creates a node of `typeId` centred on `scenePos` and selects it.
    QString createNode(const QString& typeId, const QPointF& scenePos);
    void deleteSelection();

    // Fills `menu` with one sub-menu per node category.
    void populateAddNodeMenu(QMenu* menu, const QPointF& scenePos);

    QRectF nodesBoundingRect() const;

    // ---- Wire dragging, driven by PinItem ----------------------------------
    void beginConnectionDrag(PinItem* source, const QPointF& scenePos);
    void updateConnectionDrag(const QPointF& scenePos);
    void endConnectionDrag(const QPointF& scenePos);
    bool isDraggingConnection() const { return m_dragSource != nullptr; }
    bool isDragSource(const ng::PinRef& pin) const;
    bool isCompatibleDragTarget(const ng::PinRef& pin) const;
    void breakPinLinks(const ng::PinRef& pin);

signals:
    void selectedNodeChanged(const QString& nodeId);
    void statusMessage(const QString& text, bool isError);
    void runNodeRequested(const QString& nodeId);

protected:
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;

private:
    void onNodeAdded(const QString& nodeId);
    void onNodeRemoved(const QString& nodeId);
    void onNodeChanged(const QString& nodeId);
    void onNodeMoved(const QString& nodeId);
    void onConnectionAdded(const QString& connectionId);
    void onConnectionRemoved(const QString& connectionId, const ng::PinRef& from,
                             const ng::PinRef& to);

    void updateConnectionPath(ConnectionItem* item);
    void updateConnectionsOf(const QString& nodeId);
    void refreshNode(const QString& nodeId);
    PinItem* pinItem(const ng::PinRef& pin) const;
    PinItem* pinNear(const QPointF& scenePos) const;
    void setAllPinsNeedRepaint();

    ng::Graph* m_graph;
    const ng::NodeRegistry* m_registry;
    QHash<QString, NodeItem*> m_nodeItems;
    QHash<QString, ConnectionItem*> m_connectionItems;

    PinItem* m_dragSource = nullptr;
    ConnectionItem* m_previewWire = nullptr;
    QSet<QString> m_compatibleTargets; // PinRef::key() values
    QString m_lastSelectedNodeId;
};
