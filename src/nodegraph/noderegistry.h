#pragma once

#include "nodegraph/node.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

namespace ng {

struct NodeTypeInfo
{
    QString typeId;      // stable id stored in saved graphs, e.g. "math.multiply"
    QString displayName; // shown in the Add Node menu
    QString category;    // menu grouping, e.g. "Math"
    QString description;
    std::function<std::unique_ptr<Node>()> create;
};

// Catalogue of node types available to the editor and the graph loader.
// New node families (image processing, reconstruction, evaluation, ...)
// register themselves here; nothing else needs to know about them.
class NodeRegistry
{
public:
    // Registers a node class. The type id and display name are read from a
    // temporary instance so they are defined in exactly one place.
    template <typename T>
    void registerType(const QString& category, const QString& description = QString())
    {
        registerType([] { return std::unique_ptr<Node>(new T()); }, category, description);
    }

    void registerType(std::function<std::unique_ptr<Node>()> factory, const QString& category,
                      const QString& description = QString());

    const NodeTypeInfo* find(const QString& typeId) const;
    const QList<NodeTypeInfo>& types() const { return m_types; }
    QStringList categories() const; // in registration order

    std::unique_ptr<Node> create(const QString& typeId) const;

private:
    QList<NodeTypeInfo> m_types;
};

} // namespace ng
