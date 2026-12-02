#include "nodegraph/node.h"

namespace ng {

QString nodeStatusName(NodeStatus status)
{
    switch (status) {
    case NodeStatus::Idle:    return QStringLiteral("Idle");
    case NodeStatus::Ready:   return QStringLiteral("Ready");
    case NodeStatus::Running: return QStringLiteral("Running");
    case NodeStatus::Success: return QStringLiteral("Success");
    case NodeStatus::Failed:  return QStringLiteral("Failed");
    case NodeStatus::Skipped: return QStringLiteral("Skipped");
    }
    return QStringLiteral("Unknown");
}

Node::Node(const QString& typeId, const QString& displayName)
    : m_typeId(typeId)
    , m_displayName(displayName)
{
}

const Pin* Node::findPin(const QString& pinId) const
{
    for (const auto& pin : m_inputs) {
        if (pin.id == pinId)
            return &pin;
    }
    for (const auto& pin : m_outputs) {
        if (pin.id == pinId)
            return &pin;
    }
    return nullptr;
}

const PropertyDescriptor* Node::findProperty(const QString& key) const
{
    for (const auto& descriptor : m_propertyDescriptors) {
        if (descriptor.key == key)
            return &descriptor;
    }
    return nullptr;
}

void Node::addInput(const QString& id, const QString& name, DataType type,
                    const QString& fallbackProperty)
{
    Q_ASSERT(!findPin(id));
    m_inputs.append(Pin{ id, name, PinDirection::Input, type, fallbackProperty });
}

void Node::addOutput(const QString& id, const QString& name, DataType type)
{
    Q_ASSERT(!findPin(id));
    m_outputs.append(Pin{ id, name, PinDirection::Output, type, QString() });
}

void Node::addProperty(const PropertyDescriptor& descriptor)
{
    Q_ASSERT(!findProperty(descriptor.key));

    PropertyDescriptor stored = descriptor;
    if (stored.label.isEmpty())
        stored.label = stored.key;

    QVariant initial = coerceValue(stored.defaultValue, stored.type);
    if (!initial.isValid())
        initial = defaultValueFor(stored.type);
    stored.defaultValue = initial;

    m_propertyDescriptors.append(stored);
    m_properties.insert(stored.key, initial);
}

} // namespace ng
