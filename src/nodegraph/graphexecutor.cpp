#include "nodegraph/graphexecutor.h"

#include <QCoreApplication>

#include <exception>

namespace ng {

namespace {
QString tr(const char* text)
{
    return QCoreApplication::translate("GraphExecutor", text);
}
} // namespace

GraphExecutor::GraphExecutor(Graph& graph)
    : m_graph(graph)
{
}

ExecutionReport GraphExecutor::runGraph()
{
    QSet<QString> all;
    for (const Node* node : m_graph.nodes())
        all.insert(node->id());
    return run(all, QString());
}

ExecutionReport GraphExecutor::runNode(const QString& nodeId)
{
    if (!m_graph.node(nodeId)) {
        ExecutionReport report;
        report.aborted = true;
        report.errors << tr("No node selected.");
        return report;
    }

    QSet<QString> required = m_graph.upstreamOf(nodeId);
    required.insert(nodeId);
    return run(required, nodeId);
}

ExecutionReport GraphExecutor::run(const QSet<QString>& required, const QString& forcedNodeId)
{
    ExecutionReport report;

    const QStringList problems = m_graph.validate();
    if (!problems.isEmpty()) {
        report.aborted = true;
        report.errors = problems;
        return report;
    }

    QStringList order;
    if (!m_graph.topologicalOrder(required, order)) {
        report.aborted = true;
        report.errors << tr("The graph contains a cycle.");
        return report;
    }

    // A forced re-run replaces a result that downstream nodes may have
    // consumed, so their caches become stale whatever the outcome.
    if (!forcedNodeId.isEmpty())
        m_graph.invalidateDownstream(forcedNodeId);

    auto needsExecution = [&](const Node* node) {
        return node->id() == forcedNodeId || !node->hasValidCache();
    };

    // Mark everything that will actually run so the UI shows the pending work.
    for (const QString& id : order) {
        if (needsExecution(m_graph.node(id)))
            m_graph.setNodeStatus(id, NodeStatus::Ready);
    }

    for (const QString& id : order) {
        Node* node = m_graph.node(id);

        if (!needsExecution(node)) {
            m_graph.markResultReused(id);
            ++report.reused;
            continue;
        }

        ExecutionContext context;
        QString error;
        bool upstreamMissing = false;
        if (!gatherInputs(*node, context.inputs, error, upstreamMissing)) {
            const NodeStatus status = upstreamMissing ? NodeStatus::Skipped : NodeStatus::Failed;
            m_graph.setNodeStatus(id, status, error);
            (upstreamMissing ? report.skipped : report.failed)++;
            report.errors << QStringLiteral("%1 '%2': %3")
                                 .arg(nodeStatusName(status), node->displayName(), error);
            continue;
        }

        m_graph.setNodeStatus(id, NodeStatus::Running);

        bool ok = false;
        try {
            ok = node->execute(context, error);
        } catch (const std::exception& exception) {
            ok = false;
            error = tr("Unhandled exception: %1").arg(QString::fromLocal8Bit(exception.what()));
        } catch (...) {
            ok = false;
            error = tr("Unhandled unknown exception.");
        }

        // Never trust a node to honour its own pin contract.
        ValueMap outputs;
        if (ok) {
            for (const Pin& pin : node->outputs()) {
                const QVariant value = coerceValue(context.outputs.value(pin.id), pin.type);
                if (!value.isValid()) {
                    ok = false;
                    error = tr("No valid %1 value produced for output '%2'.")
                                .arg(dataTypeName(pin.type), pin.name);
                    break;
                }
                outputs.insert(pin.id, value);
            }
        }

        if (!ok) {
            if (error.isEmpty())
                error = tr("Execution failed without an error message.");
            m_graph.setNodeStatus(id, NodeStatus::Failed, error);
            ++report.failed;
            report.errors << QStringLiteral("Failed '%1': %2").arg(node->displayName(), error);
            continue;
        }

        m_graph.storeResult(id, outputs, context.summary);
        ++report.executed;
    }

    return report;
}

bool GraphExecutor::gatherInputs(const Node& node, ValueMap& inputs, QString& error,
                                 bool& upstreamMissing) const
{
    upstreamMissing = false;

    for (const Pin& pin : node.inputs()) {
        QVariant raw;
        const Connection* connection = m_graph.connectionToInput({ node.id(), pin.id });

        if (connection) {
            const Node* upstream = m_graph.node(connection->from.nodeId);
            if (!upstream || !upstream->hasValidCache()) {
                upstreamMissing = true;
                error = tr("Input '%1' has no data because upstream node '%2' did not succeed.")
                            .arg(pin.name, upstream ? upstream->displayName() : QString());
                return false;
            }
            raw = upstream->cachedOutputs().value(connection->from.pinId);
        } else if (!pin.fallbackProperty.isEmpty()) {
            raw = node.property(pin.fallbackProperty);
        } else {
            error = tr("Required input '%1' is not connected.").arg(pin.name);
            return false;
        }

        const QVariant value = coerceValue(raw, pin.type);
        if (!value.isValid()) {
            error = tr("Input '%1' could not be converted to %2.")
                        .arg(pin.name, dataTypeName(pin.type));
            return false;
        }
        inputs.insert(pin.id, value);
    }

    return true;
}

} // namespace ng
