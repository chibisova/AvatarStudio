#include "measureui/experimentresultspanel.h"

#include "measure/measurementnodes.h"
#include "measure/measurements.h"
#include "nodegraph/graph.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>

namespace measure {

namespace {

enum Column { Name, Target, Predicted, Absolute, Relative, Status, ColumnCount };

QString number(double value, int decimals = 2)
{
    return std::isfinite(value) ? QString::number(value, 'f', decimals) : QStringLiteral("—");
}

QString original(double value, const QString& unit)
{
    return std::isfinite(value) ? QStringLiteral("%1 %2").arg(value, 0, 'f', 3).arg(unit)
                                : QStringLiteral("—");
}

} // namespace

ExperimentResultsPanel::ExperimentResultsPanel(ng::Graph* graph, QWidget* parent)
    : QWidget(parent)
    , m_graph(graph)
{
    m_header = new QLabel(this);
    m_header->setTextFormat(Qt::RichText);
    m_header->setWordWrap(true);

    m_copyButton = new QPushButton(tr("Copy Table"), this);
    m_copyButton->setToolTip(tr("Copy the results as tab-separated text (paste into a spreadsheet)."));
    connect(m_copyButton, &QPushButton::clicked, this,
            [this] { QApplication::clipboard()->setText(m_tsv); });

    m_table = new QTableWidget(0, ColumnCount, this);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setAlternatingRowColors(true);

    m_summary = new QLabel(this);
    m_summary->setTextFormat(Qt::RichText);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* top = new QHBoxLayout;
    top->addWidget(m_header, 1);
    top->addWidget(m_copyButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->addLayout(top);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summary);

    connect(m_graph, &ng::Graph::nodeStateChanged, this, [this](const QString& id) {
        if (!isComparison(id))
            return;
        const ng::Node* node = m_graph->node(id);
        if (node->status() == ng::NodeStatus::Success) {
            track(id);
            emit resultsUpdated();
        } else if (id == m_nodeId) {
            refresh();
        }
    });
    connect(m_graph, &ng::Graph::nodeAdded, this, [this](const QString&) {
        if (m_nodeId.isEmpty())
            trackFallback();
    });
    connect(m_graph, &ng::Graph::nodeRemoved, this, [this](const QString& id) {
        if (id == m_nodeId)
            trackFallback();
    });
    connect(m_graph, &ng::Graph::nodeRenamed, this, [this](const QString& id) {
        if (id == m_nodeId)
            refresh();
    });
    connect(m_graph, &ng::Graph::nodePropertyChanged, this, [this](const QString& id) {
        if (id == m_nodeId)
            refresh();
    });

    trackFallback();
}

bool ExperimentResultsPanel::isComparison(const QString& nodeId) const
{
    const ng::Node* node = m_graph->node(nodeId);
    return node && node->typeId() == NodeTypes::Compare;
}

void ExperimentResultsPanel::setSelectedNode(const QString& nodeId)
{
    if (isComparison(nodeId))
        track(nodeId);
}

void ExperimentResultsPanel::track(const QString& nodeId)
{
    m_nodeId = nodeId;
    refresh();
}

void ExperimentResultsPanel::trackFallback()
{
    m_nodeId.clear();
    for (const ng::Node* node : m_graph->nodes()) {
        if (node->typeId() == NodeTypes::Compare) {
            m_nodeId = node->id();
            break;
        }
    }
    refresh();
}

QString ExperimentResultsPanel::summaryText() const
{
    return m_summary->text();
}

void ExperimentResultsPanel::refresh()
{
    m_table->setRowCount(0);
    m_tsv.clear();
    m_copyButton->setEnabled(false);

    const ng::Node* node = m_graph->node(m_nodeId);
    if (!node) {
        m_header->setText(tr("<i>No Measurement Comparison node in the graph.</i>"));
        m_summary->clear();
        return;
    }

    QString header = QStringLiteral("<b>%1</b> — %2")
                         .arg(node->displayName().toHtmlEscaped(), ng::nodeStatusName(node->status()));
    if (!node->hasValidCache()) {
        if (!node->errorMessage().isEmpty())
            header += QStringLiteral("<br><span style='color:#e06060'>%1</span>")
                          .arg(node->errorMessage().toHtmlEscaped());
        else
            header += tr(" · run the graph to see results");
        m_header->setText(header);
        m_summary->clear();
        return;
    }
    m_header->setText(header);

    const auto result =
        node->cachedOutputs().value(QStringLiteral("comparison")).value<ComparisonResult>();
    const QString unit = result.unit;
    m_table->setHorizontalHeaderLabels({ tr("Measurement"), tr("Target (%1)").arg(unit),
                                         tr("Predicted (%1)").arg(unit),
                                         tr("Abs. error (%1)").arg(unit), tr("Rel. error (%)"),
                                         tr("Status") });

    m_table->setRowCount(int(result.rows.size()));
    for (int r = 0; r < result.rows.size(); ++r) {
        const ComparisonRow& row = result.rows[r];
        const bool compared = row.status == RowStatus::Compared;

        auto put = [&](int column, const QString& text, Qt::Alignment align = Qt::AlignRight) {
            auto* item = new QTableWidgetItem(text);
            item->setTextAlignment(align | Qt::AlignVCenter);
            if (!compared)
                item->setForeground(QColor(200, 140, 60));
            m_table->setItem(r, column, item);
            return item;
        };

        put(Name, row.label, Qt::AlignLeft)->setToolTip(row.key);
        // Original values (in their own units) where conversion was impossible.
        put(Target, compared ? number(row.target) : original(row.targetValue, row.targetUnit))
            ->setToolTip(tr("As entered: %1").arg(original(row.targetValue, row.targetUnit)));
        put(Predicted, compared ? number(row.predicted) : original(row.predictedValue, row.predictedUnit))
            ->setToolTip(tr("As measured: %1").arg(original(row.predictedValue, row.predictedUnit)));
        put(Absolute, compared ? number(row.absoluteError, 3) : QStringLiteral("—"));
        put(Relative, compared ? number(row.relativeErrorPercent) : QStringLiteral("—"));
        QString status = rowStatusName(row.status);
        if (!row.note.isEmpty())
            status += QStringLiteral(" — ") + row.note;
        put(Status, status, Qt::AlignLeft)->setToolTip(row.note);
    }

    m_summary->setText(
        tr("<b>MAE: %1 %2</b> over %3 of %4 measurements · mean relative error %5 %")
            .arg(number(result.meanAbsoluteError, 3), unit)
            .arg(result.comparedCount)
            .arg(result.rows.size())
            .arg(number(result.meanRelativeErrorPercent)));
    m_tsv = result.toTsv();
    m_copyButton->setEnabled(true);
}

} // namespace measure
