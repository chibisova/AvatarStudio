#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace ng {

class Graph;
class NodeRegistry;

// Reads and writes graphs as JSON.
//
// Format (version 1):
// {
//   "format": "avatarstudio.nodegraph", "version": 1,
//   "metadata": { "name": ..., "createdAt": ..., "modifiedAt": ..., ... },
//   "nodes": [ { "id", "type", "name", "position": {"x","y"},
//                "properties": { key: value },
//                "pins": [ { "id", "name", "direction", "type" } ] } ],
//   "connections": [ { "id", "from": {"node","pin"}, "to": {"node","pin"} } ]
// }
// Pins are defined by the node type; they are stored so that a graph saved
// with an older node definition can be diagnosed on load. Execution results
// are not stored: a loaded graph starts with every node Idle.
namespace GraphSerializer {

inline constexpr int kFormatVersion = 1;
QString formatId();

QJsonObject toJson(const Graph& graph);

// Replaces the contents of `graph`. Returns false with `error` set if the
// document cannot be loaded at all; in that case `graph` is left untouched.
// Recoverable problems (e.g. a connection that is no longer valid) are
// skipped and reported in `warnings`.
bool fromJson(const QJsonObject& json, const NodeRegistry& registry, Graph& graph,
              QStringList* warnings, QString* error);

bool saveToFile(Graph& graph, const QString& path, QString* error);
bool loadFromFile(const QString& path, const NodeRegistry& registry, Graph& graph,
                  QStringList* warnings, QString* error);

} // namespace GraphSerializer

} // namespace ng
