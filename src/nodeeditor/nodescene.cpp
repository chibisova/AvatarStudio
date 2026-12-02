#include "nodeeditor/nodescene.h"

#include "nodeeditor/connectionitem.h"
#include "nodeeditor/editorstyle.h"
#include "nodeeditor/nodeitem.h"
#include "nodeeditor/pinitem.h"
#include "nodegraph/graph.h"
#include "nodegraph/noderegistry.h"

#include <QGraphicsSceneContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QtMath>

NodeScene::NodeScene(ng::Graph* graph, const ng::NodeRegistry* registry, QObject* parent)
    : QGraphicsScene(parent)
    , m_graph(graph)
    , m_registry(registry)
{
    // Large fixed rect: avoids the view re-centering as nodes move around.
    setSceneRect(-50000, -50000, 100000, 100000);
    setItemIndexMethod(QGraphicsScene::NoIndex); // items move constantly

    connect(m_graph, &ng::Graph::nodeAdded, this, &NodeScene::onNodeAdded);
    connect(m_graph, &ng::Graph::nodeRemoved, this, &NodeScene::onNodeRemoved);
    connect(m_graph, &ng::Graph::nodeStateChanged, this, &NodeScene::onNodeChanged);
    connect(m_graph, &ng::Graph::nodeRenamed, this, &NodeScene::onNodeChanged);
    connect(m_graph, &ng::Graph::nodePropertyChanged, this,
            [this](const QString& nodeId, const QString&) { onNodeChanged(nodeId); });
    connect(m_graph, &ng::Graph::nodeMoved, this, &NodeScene::onNodeMoved);
    connect(m_graph, &ng::Graph::connectionAdded, this, &NodeScene::onConnectionAdded);
    connect(m_graph, &ng::Graph::connectionRemoved, this, &NodeScene::onConnectionRemoved);

    connect(this, &QGraphicsScene::selectionChanged, this, [this] {
        const QString id = selectedNodeId();
        if (id != m_lastSelectedNodeId) {
            m_lastSelectedNodeId = id;
            emit selectedNodeChanged(id);
        }
    });

    // Pick up anything already in the graph.
    for (const ng::Node* node : m_graph->nodes())
        onNodeAdded(node->id());
    for (const ng::Connection& connection : m_graph->connections())
        onConnectionAdded(connection.id);
}

NodeScene::~NodeScene()
{
    // ~QGraphicsScene clears the items and emits selectionChanged, which
    // would run our handlers after this object's members are destroyed.
    // Silence signals and remove the items while everything is still alive.
    blockSignals(true);
    m_previewWire = nullptr;
    m_dragSource = nullptr;
    clear();
}

// ---- Graph -> items --------------------------------------------------------

void NodeScene::onNodeAdded(const QString& nodeId)
{
    const ng::Node* node = m_graph->node(nodeId);
    if (!node || m_nodeItems.contains(nodeId))
        return;

    const ng::NodeTypeInfo* info = m_registry->find(node->typeId());
    auto* item = new NodeItem(m_graph, nodeId,
                              EditorStyle::categoryColor(info ? info->category : QString()));
    addItem(item);
    m_nodeItems.insert(nodeId, item);
}

void NodeScene::onNodeRemoved(const QString& nodeId)
{
    if (NodeItem* item = m_nodeItems.take(nodeId)) {
        if (m_dragSource && m_dragSource->parentItem() == item)
            endConnectionDrag(QPointF()); // node removed mid-drag
        delete item;
    }
}

void NodeScene::onNodeChanged(const QString& nodeId)
{
    refreshNode(nodeId);
}

void NodeScene::refreshNode(const QString& nodeId)
{
    if (NodeItem* item = m_nodeItems.value(nodeId))
        item->refresh();
}

void NodeScene::onNodeMoved(const QString& nodeId)
{
    NodeItem* item = m_nodeItems.value(nodeId);
    const ng::Node* node = m_graph->node(nodeId);
    if (!item || !node)
        return;

    // Position changes may come from the model (e.g. loading a file).
    if (item->pos() != node->position())
        item->setPos(node->position());
    updateConnectionsOf(nodeId);
}

void NodeScene::onConnectionAdded(const QString& connectionId)
{
    const ng::Connection* connection = m_graph->connection(connectionId);
    if (!connection || m_connectionItems.contains(connectionId))
        return;

    const ng::Pin* pin = m_graph->node(connection->from.nodeId)->findPin(connection->from.pinId);
    auto* item = new ConnectionItem(connectionId, connection->from, connection->to,
                                    EditorStyle::pinColor(pin->type));
    addItem(item);
    m_connectionItems.insert(connectionId, item);
    updateConnectionPath(item);

    // Pin fill and fallback labels depend on connection state.
    refreshNode(connection->from.nodeId);
    refreshNode(connection->to.nodeId);
}

void NodeScene::onConnectionRemoved(const QString& connectionId, const ng::PinRef& from,
                                    const ng::PinRef& to)
{
    delete m_connectionItems.take(connectionId);
    refreshNode(from.nodeId);
    refreshNode(to.nodeId);
}

PinItem* NodeScene::pinItem(const ng::PinRef& pin) const
{
    NodeItem* node = m_nodeItems.value(pin.nodeId);
    return node ? node->pinItem(pin.pinId) : nullptr;
}

void NodeScene::updateConnectionPath(ConnectionItem* item)
{
    PinItem* from = pinItem(item->from());
    PinItem* to = pinItem(item->to());
    if (from && to)
        item->setEndpoints(from->scenePos(), to->scenePos());
}

void NodeScene::updateConnectionsOf(const QString& nodeId)
{
    for (ConnectionItem* item : std::as_const(m_connectionItems)) {
        if (item->from().nodeId == nodeId || item->to().nodeId == nodeId)
            updateConnectionPath(item);
    }
}

// ---- Selection and editing -------------------------------------------------

QString NodeScene::selectedNodeId() const
{
    QString result;
    for (QGraphicsItem* item : selectedItems()) {
        if (item->type() != NodeItem::Type)
            continue;
        if (!result.isEmpty())
            return QString(); // more than one
        result = static_cast<NodeItem*>(item)->nodeId();
    }
    return result;
}

void NodeScene::selectNode(const QString& nodeId)
{
    clearSelection();
    if (NodeItem* item = m_nodeItems.value(nodeId))
        item->setSelected(true);
}

QString NodeScene::createNode(const QString& typeId, const QPointF& scenePos)
{
    std::unique_ptr<ng::Node> node = m_registry->create(typeId);
    if (!node) {
        emit statusMessage(tr("Unknown node type '%1'.").arg(typeId), true);
        return QString();
    }

    // Place the node so its header is under the cursor.
    const QPointF position = scenePos - QPointF(NodeItem::kWidth / 2, NodeItem::kHeaderHeight / 2);
    ng::Node* added = m_graph->addNode(std::move(node), position);
    selectNode(added->id());
    return added->id();
}

void NodeScene::deleteSelection()
{
    // Collect ids first: deleting a node deletes items in the selection.
    QStringList nodeIds;
    QStringList connectionIds;
    for (QGraphicsItem* item : selectedItems()) {
        if (item->type() == NodeItem::Type)
            nodeIds << static_cast<NodeItem*>(item)->nodeId();
        else if (item->type() == ConnectionItem::Type)
            connectionIds << static_cast<ConnectionItem*>(item)->connectionId();
    }

    for (const QString& id : connectionIds)
        m_graph->disconnect(id);
    for (const QString& id : nodeIds)
        m_graph->removeNode(id);

    if (!nodeIds.isEmpty() || !connectionIds.isEmpty()) {
        emit statusMessage(tr("Deleted %1 node(s) and %2 connection(s).")
                               .arg(nodeIds.size())
                               .arg(connectionIds.size()),
                           false);
    }
}

void NodeScene::populateAddNodeMenu(QMenu* menu, const QPointF& scenePos)
{
    for (const QString& category : m_registry->categories()) {
        QMenu* sub = menu->addMenu(category);
        for (const ng::NodeTypeInfo& info : m_registry->types()) {
            if (info.category != category)
                continue;
            QAction* action = sub->addAction(info.displayName);
            action->setToolTip(info.description);
            action->setStatusTip(info.description);
            const QString typeId = info.typeId;
            connect(action, &QAction::triggered, this,
                    [this, typeId, scenePos] { createNode(typeId, scenePos); });
        }
    }
}

QRectF NodeScene::nodesBoundingRect() const
{
    QRectF rect;
    for (NodeItem* item : std::as_const(m_nodeItems))
        rect = rect.united(item->sceneBoundingRect());
    return rect;
}

// ---- Wire dragging ---------------------------------------------------------

void NodeScene::beginConnectionDrag(PinItem* source, const QPointF& scenePos)
{
    m_dragSource = source;

    m_compatibleTargets.clear();
    for (NodeItem* node : std::as_const(m_nodeItems)) {
        for (PinItem* pin : node->pinItems()) {
            if (m_graph->canConnect(source->ref(), pin->ref()))
                m_compatibleTargets.insert(pin->ref().key());
        }
    }

    m_previewWire = new ConnectionItem(QString(), {}, {}, EditorStyle::pinColor(source->pin().type));
    addItem(m_previewWire);
    updateConnectionDrag(scenePos);
    setAllPinsNeedRepaint();
}

void NodeScene::updateConnectionDrag(const QPointF& scenePos)
{
    if (!m_dragSource || !m_previewWire)
        return;

    // Snap the loose end to a compatible pin under the cursor.
    QPointF end = scenePos;
    if (PinItem* target = pinNear(scenePos)) {
        if (m_compatibleTargets.contains(target->ref().key()))
            end = target->scenePos();
    }

    const QPointF start = m_dragSource->scenePos();
    if (m_dragSource->isOutput())
        m_previewWire->setEndpoints(start, end);
    else
        m_previewWire->setEndpoints(end, start);
}

void NodeScene::endConnectionDrag(const QPointF& scenePos)
{
    if (!m_dragSource)
        return;

    const ng::PinRef source = m_dragSource->ref();
    PinItem* target = pinNear(scenePos);

    delete m_previewWire;
    m_previewWire = nullptr;
    m_dragSource = nullptr;
    m_compatibleTargets.clear();
    setAllPinsNeedRepaint();

    if (!target || target->ref() == source)
        return;

    QString reason;
    if (m_graph->connectPins(source, target->ref(), &reason))
        emit statusMessage(tr("Connected."), false);
    else
        emit statusMessage(tr("Cannot connect: %1").arg(reason), true);
}

bool NodeScene::isDragSource(const ng::PinRef& pin) const
{
    return m_dragSource && m_dragSource->ref() == pin;
}

bool NodeScene::isCompatibleDragTarget(const ng::PinRef& pin) const
{
    return m_compatibleTargets.contains(pin.key());
}

void NodeScene::breakPinLinks(const ng::PinRef& pin)
{
    const int removed = m_graph->disconnectPin(pin);
    if (removed > 0)
        emit statusMessage(tr("Removed %1 connection(s).").arg(removed), false);
}

PinItem* NodeScene::pinNear(const QPointF& scenePos) const
{
    // Generous radius: dropping a wire "roughly" on a pin should work.
    constexpr double kSnapDistance = 14;
    PinItem* best = nullptr;
    double bestDistance = kSnapDistance;
    for (NodeItem* node : std::as_const(m_nodeItems)) {
        for (PinItem* pin : node->pinItems()) {
            const QPointF delta = pin->scenePos() - scenePos;
            const double distance = std::hypot(delta.x(), delta.y());
            if (distance < bestDistance) {
                bestDistance = distance;
                best = pin;
            }
        }
    }
    return best;
}

void NodeScene::setAllPinsNeedRepaint()
{
    for (NodeItem* node : std::as_const(m_nodeItems)) {
        for (PinItem* pin : node->pinItems())
            pin->update();
    }
}

// ---- Events ----------------------------------------------------------------

void NodeScene::contextMenuEvent(QGraphicsSceneContextMenuEvent* event)
{
    QMenu menu;
    const QPointF scenePos = event->scenePos();

    // Find the top-most node or wire under the cursor.
    NodeItem* nodeItem = nullptr;
    ConnectionItem* connectionItem = nullptr;
    for (QGraphicsItem* item : items(scenePos)) {
        QGraphicsItem* candidate = item;
        if (candidate->type() == PinItem::Type)
            candidate = candidate->parentItem();
        if (candidate->type() == NodeItem::Type) {
            nodeItem = static_cast<NodeItem*>(candidate);
            break;
        }
        if (candidate->type() == ConnectionItem::Type
            && !static_cast<ConnectionItem*>(candidate)->isPreview()) {
            connectionItem = static_cast<ConnectionItem*>(candidate);
            break;
        }
    }

    if (nodeItem) {
        if (!nodeItem->isSelected())
            selectNode(nodeItem->nodeId());
        const QString nodeId = nodeItem->nodeId();
        menu.addAction(tr("Run This Node"), this, [this, nodeId] { emit runNodeRequested(nodeId); });
        menu.addSeparator();
        menu.addAction(tr("Disconnect All Pins"), this, [this, nodeId] {
            if (const ng::Node* node = m_graph->node(nodeId)) {
                for (const auto* pins : { &node->inputs(), &node->outputs() }) {
                    for (const ng::Pin& pin : *pins)
                        m_graph->disconnectPin({ nodeId, pin.id });
                }
            }
        });
        menu.addAction(tr("Delete"), this, [this] { deleteSelection(); });
    } else if (connectionItem) {
        const QString connectionId = connectionItem->connectionId();
        menu.addAction(tr("Delete Connection"), this,
                       [this, connectionId] { m_graph->disconnect(connectionId); });
    } else {
        QMenu* addMenu = menu.addMenu(tr("Add Node"));
        populateAddNodeMenu(addMenu, scenePos);
    }

    menu.exec(event->screenPos());
    event->accept();
}

void NodeScene::keyPressEvent(QKeyEvent* event)
{
    // Let a focused item (none today) handle keys first.
    QGraphicsScene::keyPressEvent(event);
    if (event->isAccepted() && focusItem())
        return;

    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        deleteSelection();
        event->accept();
        return;
    }
    event->ignore();
}

void NodeScene::drawBackground(QPainter* painter, const QRectF& rect)
{
    painter->fillRect(rect, EditorStyle::kCanvasBackground);

    // Skip the minor grid when zoomed far out; it would just be noise.
    const double scale = painter->worldTransform().m11();
    auto drawGrid = [&](double spacing, const QColor& color) {
        if (spacing * scale < 6)
            return;
        painter->setPen(QPen(color, 0)); // cosmetic 1px
        const double left = std::floor(rect.left() / spacing) * spacing;
        const double top = std::floor(rect.top() / spacing) * spacing;
        QVector<QLineF> lines;
        for (double x = left; x < rect.right(); x += spacing)
            lines.append(QLineF(x, rect.top(), x, rect.bottom()));
        for (double y = top; y < rect.bottom(); y += spacing)
            lines.append(QLineF(rect.left(), y, rect.right(), y));
        painter->drawLines(lines);
    };
    drawGrid(20, EditorStyle::kGridMinor);
    drawGrid(100, EditorStyle::kGridMajor);
}
