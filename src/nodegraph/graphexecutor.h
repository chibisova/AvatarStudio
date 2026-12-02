#pragma once

#include "nodegraph/graph.h"

#include <QStringList>

namespace ng {

struct ExecutionReport
{
    bool aborted = false;   // validation failed, nothing was run
    int executed = 0;       // nodes whose execute() ran successfully
    int reused = 0;         // nodes whose valid cached result was reused
    int failed = 0;
    int skipped = 0;
    QStringList errors;     // human-readable, one entry per problem

    bool succeeded() const { return !aborted && failed == 0 && skipped == 0; }
};

// Runs a Graph synchronously on the calling thread.
//
// Results are cached on the nodes. A node is executed only if its cache is
// invalid (Graph invalidates a node and its dependents whenever a property or
// wire changes); otherwise the cached outputs are reused. Execution logic is
// independent of the editor so it can be driven from tests or scripts.
class GraphExecutor
{
public:
    explicit GraphExecutor(Graph& graph);

    // Validates the graph, then executes every node in topological order.
    ExecutionReport runGraph();

    // Executes `nodeId` and only the upstream nodes it depends on. The target
    // itself is always re-executed; its dependencies reuse valid caches.
    // Downstream nodes are not executed.
    ExecutionReport runNode(const QString& nodeId);

private:
    ExecutionReport run(const QSet<QString>& required, const QString& forcedNodeId);

    // Collects the input values for `node`. Returns false if an input is
    // unavailable; `upstreamMissing` distinguishes "upstream has no result"
    // (node is skipped) from a configuration error (node fails).
    bool gatherInputs(const Node& node, ValueMap& inputs, QString& error,
                      bool& upstreamMissing) const;

    Graph& m_graph;
};

} // namespace ng
