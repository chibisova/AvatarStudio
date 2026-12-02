#pragma once

#include "nodegraph/datatype.h"

#include <QHash>
#include <QPointF>
#include <QString>
#include <QVariant>
#include <QVector>

namespace ng {

enum class PinDirection
{
    Input,
    Output
};

// A connection point on a node.
//
// `id` is unique within its node and stable across releases: saved graphs
// refer to it. Together with the owning node id (see PinRef) it identifies a
// pin uniquely within the whole graph.
struct Pin
{
    QString id;
    QString name;
    PinDirection direction = PinDirection::Input;
    DataType type = DataType::Number;

    // Inputs only: key of a node property whose value is used when the pin is
    // not connected. Empty means the input is required.
    QString fallbackProperty;
};

// Graph-wide reference to a pin.
struct PinRef
{
    QString nodeId;
    QString pinId;

    bool isValid() const { return !nodeId.isEmpty() && !pinId.isEmpty(); }
    QString key() const { return nodeId + QLatin1Char('/') + pinId; }

    bool operator==(const PinRef& other) const
    {
        return nodeId == other.nodeId && pinId == other.pinId;
    }
    bool operator!=(const PinRef& other) const { return !(*this == other); }
};

// Describes one user-editable property of a node.
struct PropertyDescriptor
{
    QString key;
    QString label;
    DataType type = DataType::Number;
    QVariant defaultValue;

    // Numeric types only.
    double minimum = -1e9;
    double maximum = 1e9;
    int decimals = 4;

    QString toolTip;
};

enum class NodeStatus
{
    Idle,       // never run, or result invalidated
    Ready,      // scheduled in the current run, waiting for its turn
    Running,
    Success,
    Failed,
    Skipped     // not run because an upstream node produced no result
};

QString nodeStatusName(NodeStatus status);

using ValueMap = QHash<QString, QVariant>; // pin id -> value

// Passed to Node::execute().
struct ExecutionContext
{
    ValueMap inputs;    // one entry per input pin, already converted to the pin type
    ValueMap outputs;   // the node must fill one entry per output pin
    QString summary;    // optional short result text shown on the node
};

// Base class of every node type.
//
// A node describes its pins and properties in its constructor and implements
// execute(). Everything else (identity, execution state, cached outputs) is
// managed by Graph and GraphExecutor, which is why the corresponding setters
// are private.
class Node
{
public:
    virtual ~Node() = default;

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    const QString& id() const { return m_id; }
    const QString& typeId() const { return m_typeId; }
    const QString& displayName() const { return m_displayName; }
    QPointF position() const { return m_position; }

    const QVector<Pin>& inputs() const { return m_inputs; }
    const QVector<Pin>& outputs() const { return m_outputs; }
    const Pin* findPin(const QString& pinId) const;

    const QVector<PropertyDescriptor>& propertyDescriptors() const { return m_propertyDescriptors; }
    const PropertyDescriptor* findProperty(const QString& key) const;
    QVariant property(const QString& key) const { return m_properties.value(key); }

    NodeStatus status() const { return m_status; }
    const QString& errorMessage() const { return m_errorMessage; }

    // True while cachedOutputs() hold a result computed from the current
    // properties and the current upstream results.
    bool hasValidCache() const { return m_cacheValid; }
    const ValueMap& cachedOutputs() const { return m_cachedOutputs; }
    const QString& resultSummary() const { return m_resultSummary; }
    bool lastResultFromCache() const { return m_lastResultFromCache; }
    int executionCount() const { return m_executionCount; }

    // Performs the node's operation. Return false and set `error` on failure.
    // The result must depend only on inputs and properties, otherwise cached
    // results would be wrong.
    virtual bool execute(ExecutionContext& context, QString& error) = 0;

protected:
    Node(const QString& typeId, const QString& displayName);

    void addInput(const QString& id, const QString& name, DataType type,
                  const QString& fallbackProperty = QString());
    void addOutput(const QString& id, const QString& name, DataType type);
    void addProperty(const PropertyDescriptor& descriptor);

private:
    friend class Graph;

    QString m_id;
    QString m_typeId;
    QString m_displayName;
    QPointF m_position;

    QVector<Pin> m_inputs;
    QVector<Pin> m_outputs;
    QVector<PropertyDescriptor> m_propertyDescriptors;
    QHash<QString, QVariant> m_properties;

    NodeStatus m_status = NodeStatus::Idle;
    QString m_errorMessage;
    bool m_cacheValid = false;
    ValueMap m_cachedOutputs;
    QString m_resultSummary;
    bool m_lastResultFromCache = false;
    int m_executionCount = 0;
};

} // namespace ng
