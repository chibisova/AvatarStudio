#pragma once

#include "nodegraph/node.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <memory>
#include <vector>

namespace ng {

// A directed edge from an output pin to an input pin.
struct Connection
{
    QString id;
    PinRef from; // output pin
    PinRef to;   // input pin
};

// The graph data model: owns nodes and connections, enforces structural
// rules (pin directions, types, one wire per input, no cycles) and keeps
// cached results consistent by invalidating downstream nodes on change.
//
// The model knows nothing about how it is drawn; the editor observes it
// through the signals below.
class Graph : public QObject
{
    Q_OBJECT

public:
    explicit Graph(QObject* parent = nullptr);
    ~Graph() override;

    // ---- Nodes -------------------------------------------------------------

    // Takes ownership. A new unique id is generated when `id` is empty.
    // Returns nullptr if `id` is already in use.
    Node* addNode(std::unique_ptr<Node> node, const QPointF& position = QPointF(),
                  const QString& id = QString());
    bool removeNode(const QString& nodeId);
    void clear();

    Node* node(const QString& nodeId) const;
    QList<Node*> nodes() const; // in insertion order
    int nodeCount() const { return int(m_nodes.size()); }

    // Validates and converts `value`; invalidates the node and everything
    // downstream if the value actually changed.
    bool setNodeProperty(const QString& nodeId, const QString& key, const QVariant& value,
                         QString* error = nullptr);
    // Sets several properties at once: all values are validated first, then
    // applied, and the node is invalidated once. Fails without changes if
    // any value is invalid.
    bool setNodeProperties(const QString& nodeId, const QVariantMap& values,
                           QString* error = nullptr);
    // Restores every property of the node to its default value.
    bool resetNodeProperties(const QString& nodeId);
    void setNodeDisplayName(const QString& nodeId, const QString& name);
    void setNodePosition(const QString& nodeId, const QPointF& position);

    // ---- Connections -------------------------------------------------------

    // `a` and `b` may be given in either order (output/input).
    bool canConnect(const PinRef& a, const PinRef& b, QString* reason = nullptr) const;

    // Connects two pins after validation. An existing wire on the input pin is
    // replaced. Returns nullptr and sets `reason` if the connection is invalid.
    const Connection* connectPins(const PinRef& a, const PinRef& b, QString* reason = nullptr,
                                  const QString& id = QString());
    bool disconnect(const QString& connectionId);
    int disconnectPin(const PinRef& pin);

    const QVector<Connection>& connections() const { return m_connections; }
    const Connection* connection(const QString& connectionId) const;
    const Connection* connectionToInput(const PinRef& input) const;
    bool isPinConnected(const PinRef& pin) const;

    // ---- Topology ----------------------------------------------------------

    // Transitive dependencies / dependents, excluding the node itself.
    QSet<QString> upstreamOf(const QString& nodeId) const;
    QSet<QString> downstreamOf(const QString& nodeId) const;

    // Topological order (Kahn) of the nodes in `subset`, considering only
    // edges inside the subset. Ties keep node insertion order so execution is
    // deterministic. Returns false if the subset contains a cycle.
    bool topologicalOrder(const QSet<QString>& subset, QStringList& order) const;

    // Structural problems in human-readable form; empty means the graph is
    // valid. connectPins() already enforces these rules, this is a safety net
    // run before every execution.
    QStringList validate() const;

    // ---- Result cache ------------------------------------------------------

    void invalidate(const QString& nodeId);           // node and downstream
    void invalidateDownstream(const QString& nodeId); // downstream only
    void invalidateAll();

    // ---- Execution state (used by GraphExecutor) ----------------------------

    void setNodeStatus(const QString& nodeId, NodeStatus status,
                       const QString& errorMessage = QString());
    void storeResult(const QString& nodeId, const ValueMap& outputs, const QString& summary);
    void markResultReused(const QString& nodeId);

    // ---- Metadata ----------------------------------------------------------

    QVariantMap metadata() const { return m_metadata; }
    void setMetadata(const QVariantMap& metadata);

    bool isModified() const { return m_modified; }
    void setModified(bool modified);

    static QString createId();

signals:
    void nodeAdded(const QString& nodeId);
    void nodeRemoved(const QString& nodeId);
    void connectionAdded(const QString& connectionId);
    // Emitted after removal; carries the endpoints since the connection is gone.
    void connectionRemoved(const QString& connectionId, const ng::PinRef& from, const ng::PinRef& to);
    void nodePropertyChanged(const QString& nodeId, const QString& key);
    void nodeRenamed(const QString& nodeId);
    void nodeMoved(const QString& nodeId);
    void nodeStateChanged(const QString& nodeId); // status, error or cached result
    void modifiedChanged(bool modified);

private:
    void invalidateNodes(const QSet<QString>& nodeIds);
    void removeConnectionAt(int index);

    std::vector<std::unique_ptr<Node>> m_nodes;
    QHash<QString, Node*> m_nodeIndex;
    QVector<Connection> m_connections;
    QVariantMap m_metadata;
    bool m_modified = false;
};

} // namespace ng
