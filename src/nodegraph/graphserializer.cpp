#include "nodegraph/graphserializer.h"

#include "nodegraph/graph.h"
#include "nodegraph/noderegistry.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>

#include <memory>
#include <vector>

namespace ng::GraphSerializer {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("GraphSerializer", text);
}

QJsonObject pinRefToJson(const PinRef& ref)
{
    return QJsonObject{ { QStringLiteral("node"), ref.nodeId }, { QStringLiteral("pin"), ref.pinId } };
}

PinRef pinRefFromJson(const QJsonValue& value)
{
    const QJsonObject object = value.toObject();
    return PinRef{ object.value(QStringLiteral("node")).toString(),
                   object.value(QStringLiteral("pin")).toString() };
}

QString directionId(PinDirection direction)
{
    return direction == PinDirection::Input ? QStringLiteral("input") : QStringLiteral("output");
}

QString nowIso()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

} // namespace

QString formatId()
{
    return QStringLiteral("avatarstudio.nodegraph");
}

QJsonObject toJson(const Graph& graph)
{
    QJsonArray nodes;
    for (const Node* node : graph.nodes()) {
        QJsonObject properties;
        for (const PropertyDescriptor& descriptor : node->propertyDescriptors())
            properties.insert(descriptor.key, QJsonValue::fromVariant(node->property(descriptor.key)));

        QJsonArray pins;
        for (const auto* list : { &node->inputs(), &node->outputs() }) {
            for (const Pin& pin : *list) {
                pins.append(QJsonObject{
                    { QStringLiteral("id"), pin.id },
                    { QStringLiteral("name"), pin.name },
                    { QStringLiteral("direction"), directionId(pin.direction) },
                    { QStringLiteral("type"), dataTypeId(pin.type) },
                });
            }
        }

        nodes.append(QJsonObject{
            { QStringLiteral("id"), node->id() },
            { QStringLiteral("type"), node->typeId() },
            { QStringLiteral("name"), node->displayName() },
            { QStringLiteral("position"),
              QJsonObject{ { QStringLiteral("x"), node->position().x() },
                           { QStringLiteral("y"), node->position().y() } } },
            { QStringLiteral("properties"), properties },
            { QStringLiteral("pins"), pins },
        });
    }

    QJsonArray connections;
    for (const Connection& connection : graph.connections()) {
        connections.append(QJsonObject{
            { QStringLiteral("id"), connection.id },
            { QStringLiteral("from"), pinRefToJson(connection.from) },
            { QStringLiteral("to"), pinRefToJson(connection.to) },
        });
    }

    return QJsonObject{
        { QStringLiteral("format"), formatId() },
        { QStringLiteral("version"), kFormatVersion },
        { QStringLiteral("metadata"), QJsonObject::fromVariantMap(graph.metadata()) },
        { QStringLiteral("nodes"), nodes },
        { QStringLiteral("connections"), connections },
    };
}

bool fromJson(const QJsonObject& json, const NodeRegistry& registry, Graph& graph,
              QStringList* warnings, QString* error)
{
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    auto warn = [warnings](const QString& message) {
        if (warnings)
            warnings->append(message);
    };

    if (json.value(QStringLiteral("format")).toString() != formatId())
        return fail(tr("Not an AvatarStudio node graph file."));

    const int version = json.value(QStringLiteral("version")).toInt(-1);
    if (version < 1)
        return fail(tr("Missing or invalid format version."));
    if (version > kFormatVersion) {
        return fail(tr("The file was written by a newer version (format %1, supported %2).")
                        .arg(version)
                        .arg(kFormatVersion));
    }

    // Phase 1: build every node without touching `graph`, so an unusable file
    // never leaves the current graph half-replaced.
    struct PendingNode
    {
        std::unique_ptr<Node> node;
        QString id;
        QString name;
        QPointF position;
        QJsonObject properties;
        QJsonArray pins;
    };
    std::vector<PendingNode> pending;
    QSet<QString> ids;

    const QJsonArray nodesJson = json.value(QStringLiteral("nodes")).toArray();
    for (const QJsonValue& value : nodesJson) {
        const QJsonObject object = value.toObject();
        PendingNode entry;
        entry.id = object.value(QStringLiteral("id")).toString();
        const QString typeId = object.value(QStringLiteral("type")).toString();

        if (entry.id.isEmpty())
            return fail(tr("A node is missing its id."));
        if (ids.contains(entry.id))
            return fail(tr("Duplicate node id '%1'.").arg(entry.id));
        ids.insert(entry.id);

        entry.node = registry.create(typeId);
        if (!entry.node)
            return fail(tr("Unknown node type '%1' (node %2).").arg(typeId, entry.id));

        entry.name = object.value(QStringLiteral("name")).toString();
        const QJsonObject position = object.value(QStringLiteral("position")).toObject();
        entry.position = QPointF(position.value(QStringLiteral("x")).toDouble(),
                                 position.value(QStringLiteral("y")).toDouble());
        entry.properties = object.value(QStringLiteral("properties")).toObject();
        entry.pins = object.value(QStringLiteral("pins")).toArray();
        pending.push_back(std::move(entry));
    }

    // Phase 2: replace the graph contents.
    graph.clear();

    for (PendingNode& entry : pending) {
        Node* node = graph.addNode(std::move(entry.node), entry.position, entry.id);
        if (!entry.name.isEmpty())
            graph.setNodeDisplayName(entry.id, entry.name);

        for (auto it = entry.properties.begin(); it != entry.properties.end(); ++it) {
            QString propertyError;
            if (!graph.setNodeProperty(entry.id, it.key(), it.value().toVariant(), &propertyError))
                warn(tr("Node '%1': %2").arg(node->displayName(), propertyError));
        }

        // Compare the saved pin layout with the current node definition.
        for (const QJsonValue& pinValue : entry.pins) {
            const QJsonObject pinObject = pinValue.toObject();
            const QString pinId = pinObject.value(QStringLiteral("id")).toString();
            const Pin* pin = node->findPin(pinId);
            if (!pin) {
                warn(tr("Node '%1': saved pin '%2' no longer exists.")
                         .arg(node->displayName(), pinId));
                continue;
            }
            const QString savedType = pinObject.value(QStringLiteral("type")).toString();
            if (savedType != dataTypeId(pin->type)) {
                warn(tr("Node '%1': pin '%2' changed type from %3 to %4.")
                         .arg(node->displayName(), pin->name, savedType, dataTypeId(pin->type)));
            }
        }
    }

    const QJsonArray connectionsJson = json.value(QStringLiteral("connections")).toArray();
    for (const QJsonValue& value : connectionsJson) {
        const QJsonObject object = value.toObject();
        const PinRef from = pinRefFromJson(object.value(QStringLiteral("from")));
        const PinRef to = pinRefFromJson(object.value(QStringLiteral("to")));
        QString reason;
        if (!graph.connectPins(from, to, &reason, object.value(QStringLiteral("id")).toString())) {
            warn(tr("Skipped connection %1.%2 -> %3.%4: %5")
                     .arg(from.nodeId.left(8), from.pinId, to.nodeId.left(8), to.pinId, reason));
        }
    }

    graph.setMetadata(json.value(QStringLiteral("metadata")).toObject().toVariantMap());
    graph.setModified(false);
    return true;
}

bool saveToFile(Graph& graph, const QString& path, QString* error)
{
    QVariantMap metadata = graph.metadata();
    if (!metadata.contains(QStringLiteral("createdAt")))
        metadata.insert(QStringLiteral("createdAt"), nowIso());
    metadata.insert(QStringLiteral("modifiedAt"), nowIso());
    metadata.insert(QStringLiteral("application"), QStringLiteral("AvatarStudio"));
    graph.setMetadata(metadata);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    file.write(QJsonDocument(toJson(graph)).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }

    graph.setModified(false);
    return true;
}

bool loadFromFile(const QString& path, const NodeRegistry& registry, Graph& graph,
                  QStringList* warnings, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = tr("Invalid JSON at offset %1: %2")
                         .arg(parseError.offset)
                         .arg(parseError.errorString());
        return false;
    }
    if (!document.isObject()) {
        if (error)
            *error = tr("Invalid graph file: top-level value must be an object.");
        return false;
    }

    return fromJson(document.object(), registry, graph, warnings, error);
}

} // namespace ng::GraphSerializer
