#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

namespace ng {
class Graph;
}

namespace measure {

// Shows the result of a Measurement Comparison node as a table: target,
// predicted, absolute and relative error per measurement, plus MAE.
//
// Follows the selected comparison node; otherwise the comparison node that
// most recently finished. Reads only the node's cached "comparison" output,
// so it shows exactly what the graph computed.
class ExperimentResultsPanel : public QWidget
{
    Q_OBJECT

public:
    explicit ExperimentResultsPanel(ng::Graph* graph, QWidget* parent = nullptr);

    // Call when the editor selection changes; comparison nodes become tracked.
    void setSelectedNode(const QString& nodeId);
    QString trackedNodeId() const { return m_nodeId; }

    QTableWidget* table() const { return m_table; }
    QString summaryText() const;
    QString tsv() const { return m_tsv; }

signals:
    // A tracked comparison finished successfully (e.g. to bring the panel forward).
    void resultsUpdated();

private:
    bool isComparison(const QString& nodeId) const;
    void track(const QString& nodeId);
    void trackFallback();
    void refresh();

    ng::Graph* m_graph;
    QString m_nodeId;
    QString m_tsv;

    QLabel* m_header = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_summary = nullptr;
    QPushButton* m_copyButton = nullptr;
};

} // namespace measure
