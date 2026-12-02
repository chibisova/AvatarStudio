#include "nodegraph/graph.h"

#include <QUuid>

#include <algorithm>

namespace ng {

Graph::Graph(QObject* parent)
    : QObject(parent)
{
}

Graph::~Graph() = default;

QString Graph::createId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// ---- Nodes -----------------------------------------------------------------

Node* Graph::addNode(std::unique_ptr<Node> node, const QPointF& position, const QString& id)
{
    if (!node)
        return nullptr;

    const QString nodeId = id.isEmpty() ? createId() : id;
    if (m_nodeIndex.contains(nodeId))
        return nullptr;

    node->m_id = nodeId;
    node->m_position = position;

    Node* raw = node.get();
    m_nodes.push_back(std::move(node));
    m_nodeIndex.insert(nodeId, raw);

    setModified(true);
    emit nodeAdded(nodeId);
    return raw;
}

bool Graph::removeNode(const QString& nodeId)
{
    if (!m_nodeIndex.contains(nodeId))
        return false;

    // Remove wires first so observers can still resolve both endpoints.
    for (int i = m_connections.size() - 1; i >= 0; --i) {
        const Connection& c = m_connections.at(i);
        if (c.from.nodeId == nodeId || c.to.nodeId == nodeId)
            removeConnectionAt(i);
    }

    m_nodeIndex.remove(nodeId);
    auto it = std::find_if(m_nodes.begin(), m_nodes.end(),
                           [&](const std::unique_ptr<Node>& n) { return n->id() == nodeId; });
    // Keep the node alive until observers have been notified.
    std::unique_ptr<Node> removed = std::move(*it);
    m_nodes.erase(it);

    setModified(true);
    emit nodeRemoved(nodeId);
    return true;
}

void Graph::clear()
{
    while (!m_nodes.empty())
        removeNode(m_nodes.back()->id());
    m_metadata.clear();
    setModified(false);
}

Node* Graph::node(const QString& nodeId) const
{
    return m_nodeIndex.value(nodeId, nullptr);
}

QList<Node*> Graph::nodes() const
{
    QList<Node*> result;
    result.reserve(int(m_nodes.size()));
    for (const auto& n : m_nodes)
        result.append(n.get());
    return result;
}

bool Graph::setNodeProperty(const QString& nodeId, const QString& key, const QVariant& value,
                            QString* error)
{
    return setNodeProperties(nodeId, QVariantMap{ { key, value } }, error);
}

bool Graph::setNodeProperties(const QString& nodeId, const QVariantMap& values, QString* error)
{
    Node* n = node(nodeId);
    if (!n) {
        if (error)
            *error = tr("Unknown node '%1'.").arg(nodeId);
        return false;
    }

    // Validate and convert everything before touching the node.
    QVariantMap converted;
    for (auto it = values.begin(); it != values.end(); ++it) {
        const PropertyDescriptor* descriptor = n->findProperty(it.key());
        if (!descriptor) {
            if (error)
                *error = tr("Node '%1' has no property '%2'.").arg(n->displayName(), it.key());
            return false;
        }

        QVariant value = coerceValue(it.value(), descriptor->type);
        if (!value.isValid()) {
            if (error)
                *error = tr("Value '%1' is not a valid %2 for property '%3'.")
                             .arg(it.value().toString(), dataTypeName(descriptor->type),
                                  descriptor->label);
            return false;
        }

        if (descriptor->type == DataType::Number) {
            value = std::clamp(value.toDouble(), descriptor->minimum, descriptor->maximum);
        } else if (descriptor->type == DataType::Integer) {
            value = std::clamp(value.toLongLong(), qlonglong(descriptor->minimum),
                               qlonglong(descriptor->maximum));
        }
        converted.insert(it.key(), value);
    }

    QStringList changedKeys;
    for (auto it = converted.begin(); it != converted.end(); ++it) {
        if (n->m_properties.value(it.key()) != it.value()) {
            n->m_properties.insert(it.key(), it.value());
            changedKeys << it.key();
        }
    }
    if (changedKeys.isEmpty())
        return true;

    setModified(true);
    for (const QString& key : changedKeys)
        emit nodePropertyChanged(nodeId, key);
    invalidate(nodeId);
    return true;
}

bool Graph::resetNodeProperties(const QString& nodeId)
{
    Node* n = node(nodeId);
    if (!n)
        return false;

    QVariantMap defaults;
    for (const PropertyDescriptor& descriptor : n->propertyDescriptors())
        defaults.insert(descriptor.key, descriptor.defaultValue);
    return setNodeProperties(nodeId, defaults);
}

void Graph::setNodeDisplayName(const QString& nodeId, const QString& name)
{
    Node* n = node(nodeId);
    const QString trimmed = name.trimmed();
    if (!n || trimmed.isEmpty() || n->m_displayName == trimmed)
        return;

    n->m_displayName = trimmed;
    setModified(true);
    emit nodeRenamed(nodeId);
}

void Graph::setNodePosition(const QString& nodeId, const QPointF& position)
{
    Node* n = node(nodeId);
    if (!n || n->m_position == position)
        return;

    n->m_position = position;
    setModified(true);
    emit nodeMoved(nodeId);
}

// ---- Connections -----------------------------------------------------------

bool Graph::canConnect(const PinRef& a, const PinRef& b, QString* reason) const
{
    auto fail = [reason](const QString& message) {
        if (reason)
            *reason = message;
        return false;
    };

    const Node* nodeA = node(a.nodeId);
    const Node* nodeB = node(b.nodeId);
    if (!nodeA || !nodeB)
        return fail(tr("Unknown node."));

    const Pin* pinA = nodeA->findPin(a.pinId);
    const Pin* pinB = nodeB->findPin(b.pinId);
    if (!pinA || !pinB)
        return fail(tr("Unknown pin."));

    if (pinA->direction == pinB->direction) {
        return fail(pinA->direction == PinDirection::Input
                        ? tr("Cannot connect two input pins.")
                        : tr("Cannot connect two output pins."));
    }

    const bool aIsOutput = pinA->direction == PinDirection::Output;
    const PinRef& from = aIsOutput ? a : b;
    const PinRef& to = aIsOutput ? b : a;
    const Pin* fromPin = aIsOutput ? pinA : pinB;
    const Pin* toPin = aIsOutput ? pinB : pinA;

    if (from.nodeId == to.nodeId)
        return fail(tr("A node cannot be connected to itself."));

    if (!isConvertible(fromPin->type, toPin->type)) {
        return fail(tr("Incompatible types: %1 output cannot feed %2 input.")
                        .arg(dataTypeName(fromPin->type), dataTypeName(toPin->type)));
    }

    const Connection* existing = connectionToInput(to);
    if (existing && existing->from == from)
        return fail(tr("These pins are already connected."));

    // Adding from -> to closes a cycle iff `from` is already reachable from `to`.
    if (downstreamOf(to.nodeId).contains(from.nodeId))
        return fail(tr("Connection would create a cycle."));

    return true;
}

const Connection* Graph::connectPins(const PinRef& a, const PinRef& b, QString* reason,
                                     const QString& id)
{
    if (!canConnect(a, b, reason))
        return nullptr;

    const bool aIsOutput = node(a.nodeId)->findPin(a.pinId)->direction == PinDirection::Output;
    Connection connection;
    connection.id = id.isEmpty() ? createId() : id;
    connection.from = aIsOutput ? a : b;
    connection.to = aIsOutput ? b : a;

    if (this->connection(connection.id)) {
        if (reason)
            *reason = tr("Duplicate connection id '%1'.").arg(connection.id);
        return nullptr;
    }

    // An input accepts a single wire: the new one replaces the old one.
    for (int i = 0; i < m_connections.size(); ++i) {
        if (m_connections.at(i).to == connection.to) {
            removeConnectionAt(i);
            break;
        }
    }

    m_connections.append(connection);
    setModified(true);
    emit connectionAdded(connection.id);
    invalidate(connection.to.nodeId);
    return &m_connections.last();
}

bool Graph::disconnect(const QString& connectionId)
{
    for (int i = 0; i < m_connections.size(); ++i) {
        if (m_connections.at(i).id == connectionId) {
            removeConnectionAt(i);
            return true;
        }
    }
    return false;
}

int Graph::disconnectPin(const PinRef& pin)
{
    int removed = 0;
    for (int i = m_connections.size() - 1; i >= 0; --i) {
        const Connection& c = m_connections.at(i);
        if (c.from == pin || c.to == pin) {
            removeConnectionAt(i);
            ++removed;
        }
    }
    return removed;
}

void Graph::removeConnectionAt(int index)
{
    const Connection removed = m_connections.takeAt(index);
    setModified(true);
    emit connectionRemoved(removed.id, removed.from, removed.to);
    // The input lost its data source, so its result is stale.
    invalidate(removed.to.nodeId);
}

const Connection* Graph::connection(const QString& connectionId) const
{
    for (const auto& c : m_connections) {
        if (c.id == connectionId)
            return &c;
    }
    return nullptr;
}

const Connection* Graph::connectionToInput(const PinRef& input) const
{
    for (const auto& c : m_connections) {
        if (c.to == input)
            return &c;
    }
    return nullptr;
}

bool Graph::isPinConnected(const PinRef& pin) const
{
    return std::any_of(m_connections.begin(), m_connections.end(),
                       [&](const Connection& c) { return c.from == pin || c.to == pin; });
}

// ---- Topology --------------------------------------------------------------

QSet<QString> Graph::upstreamOf(const QString& nodeId) const
{
    QSet<QString> visited;
    QStringList stack{ nodeId };
    while (!stack.isEmpty()) {
        const QString current = stack.takeLast();
        for (const auto& c : m_connections) {
            if (c.to.nodeId == current && !visited.contains(c.from.nodeId)) {
                visited.insert(c.from.nodeId);
                stack.append(c.from.nodeId);
            }
        }
    }
    visited.remove(nodeId);
    return visited;
}

QSet<QString> Graph::downstreamOf(const QString& nodeId) const
{
    QSet<QString> visited;
    QStringList stack{ nodeId };
    while (!stack.isEmpty()) {
        const QString current = stack.takeLast();
        for (const auto& c : m_connections) {
            if (c.from.nodeId == current && !visited.contains(c.to.nodeId)) {
                visited.insert(c.to.nodeId);
                stack.append(c.to.nodeId);
            }
        }
    }
    visited.remove(nodeId);
    return visited;
}

bool Graph::topologicalOrder(const QSet<QString>& subset, QStringList& order) const
{
    order.clear();

    QHash<QString, int> inDegree;
    for (const auto& n : m_nodes) {
        if (subset.contains(n->id()))
            inDegree.insert(n->id(), 0);
    }
    for (const auto& c : m_connections) {
        if (inDegree.contains(c.from.nodeId) && inDegree.contains(c.to.nodeId))
            ++inDegree[c.to.nodeId];
    }

    // Repeatedly pick the first ready node in insertion order. O(N^2) but
    // deterministic, which matters more than speed for graphs of this size.
    QSet<QString> done;
    while (done.size() < inDegree.size()) {
        QString next;
        for (const auto& n : m_nodes) {
            const QString& id = n->id();
            if (inDegree.contains(id) && !done.contains(id) && inDegree.value(id) == 0) {
                next = id;
                break;
            }
        }
        if (next.isEmpty())
            return false; // remaining nodes all wait on each other: cycle

        done.insert(next);
        order.append(next);
        for (const auto& c : m_connections) {
            if (c.from.nodeId == next && inDegree.contains(c.to.nodeId))
                --inDegree[c.to.nodeId];
        }
    }
    return true;
}

QStringList Graph::validate() const
{
    QStringList problems;
    QSet<QString> connectedInputs;

    for (const auto& c : m_connections) {
        const Node* fromNode = node(c.from.nodeId);
        const Node* toNode = node(c.to.nodeId);
        if (!fromNode || !toNode) {
            problems << tr("Connection %1 refers to a missing node.").arg(c.id);
            continue;
        }

        const Pin* fromPin = fromNode->findPin(c.from.pinId);
        const Pin* toPin = toNode->findPin(c.to.pinId);
        if (!fromPin || !toPin) {
            problems << tr("Connection between '%1' and '%2' refers to a missing pin.")
                            .arg(fromNode->displayName(), toNode->displayName());
            continue;
        }

        if (fromPin->direction != PinDirection::Output || toPin->direction != PinDirection::Input) {
            problems << tr("Connection between '%1' and '%2' has wrong pin directions.")
                            .arg(fromNode->displayName(), toNode->displayName());
        }

        if (!isConvertible(fromPin->type, toPin->type)) {
            problems << tr("Connection '%1.%2' -> '%3.%4': %5 is not compatible with %6.")
                            .arg(fromNode->displayName(), fromPin->name, toNode->displayName(),
                                 toPin->name, dataTypeName(fromPin->type),
                                 dataTypeName(toPin->type));
        }

        const QString key = c.to.key();
        if (connectedInputs.contains(key)) {
            problems << tr("Input '%1.%2' has more than one connection.")
                            .arg(toNode->displayName(), toPin->name);
        }
        connectedInputs.insert(key);
    }

    QSet<QString> all;
    for (const auto& n : m_nodes)
        all.insert(n->id());
    QStringList order;
    if (!topologicalOrder(all, order))
        problems << tr("The graph contains a cycle.");

    return problems;
}

// ---- Result cache ----------------------------------------------------------

void Graph::invalidate(const QString& nodeId)
{
    QSet<QString> ids = downstreamOf(nodeId);
    ids.insert(nodeId);
    invalidateNodes(ids);
}

void Graph::invalidateDownstream(const QString& nodeId)
{
    invalidateNodes(downstreamOf(nodeId));
}

void Graph::invalidateAll()
{
    QSet<QString> ids;
    for (const auto& n : m_nodes)
        ids.insert(n->id());
    invalidateNodes(ids);
}

void Graph::invalidateNodes(const QSet<QString>& nodeIds)
{
    for (const auto& n : m_nodes) {
        if (!nodeIds.contains(n->id()))
            continue;

        const bool changed = n->m_cacheValid || n->m_status != NodeStatus::Idle
                             || !n->m_errorMessage.isEmpty() || !n->m_cachedOutputs.isEmpty();
        n->m_cacheValid = false;
        n->m_cachedOutputs.clear();
        n->m_resultSummary.clear();
        n->m_lastResultFromCache = false;
        n->m_status = NodeStatus::Idle;
        n->m_errorMessage.clear();
        if (changed)
            emit nodeStateChanged(n->id());
    }
}

// ---- Execution state -------------------------------------------------------

void Graph::setNodeStatus(const QString& nodeId, NodeStatus status, const QString& errorMessage)
{
    Node* n = node(nodeId);
    if (!n)
        return;

    n->m_status = status;
    n->m_errorMessage = errorMessage;
    if (status != NodeStatus::Success) {
        // Anything but success means there is no usable result.
        n->m_cacheValid = false;
        n->m_cachedOutputs.clear();
        n->m_resultSummary.clear();
        n->m_lastResultFromCache = false;
    }
    emit nodeStateChanged(nodeId);
}

void Graph::storeResult(const QString& nodeId, const ValueMap& outputs, const QString& summary)
{
    Node* n = node(nodeId);
    if (!n)
        return;

    n->m_cachedOutputs = outputs;
    n->m_resultSummary = summary;
    n->m_cacheValid = true;
    n->m_lastResultFromCache = false;
    n->m_status = NodeStatus::Success;
    n->m_errorMessage.clear();
    ++n->m_executionCount;
    emit nodeStateChanged(nodeId);
}

void Graph::markResultReused(const QString& nodeId)
{
    Node* n = node(nodeId);
    if (!n || !n->m_cacheValid)
        return;

    n->m_lastResultFromCache = true;
    n->m_status = NodeStatus::Success;
    n->m_errorMessage.clear();
    emit nodeStateChanged(nodeId);
}

// ---- Metadata --------------------------------------------------------------

void Graph::setMetadata(const QVariantMap& metadata)
{
    if (m_metadata == metadata)
        return;
    m_metadata = metadata;
    setModified(true);
}

void Graph::setModified(bool modified)
{
    if (m_modified == modified)
        return;
    m_modified = modified;
    emit modifiedChanged(modified);
}

} // namespace ng
