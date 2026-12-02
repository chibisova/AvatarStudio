#include "nodeeditor/nodeitem.h"

#include "nodeeditor/editorstyle.h"
#include "nodeeditor/pinitem.h"
#include "nodegraph/graph.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QStyleOptionGraphicsItem>

#include <algorithm>

NodeItem::NodeItem(ng::Graph* graph, const QString& nodeId, const QColor& headerColor)
    : m_graph(graph)
    , m_nodeId(nodeId)
    , m_headerColor(headerColor)
{
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setZValue(1);

    const ng::Node* n = node();
    Q_ASSERT(n);
    setPos(n->position());

    // Pins are fixed per node type, so they are created once.
    m_rowCount = std::max(n->inputs().size(), n->outputs().size());
    auto rowCenter = [](int row) { return kHeaderHeight + 4 + row * kRowHeight + kRowHeight / 2; };
    for (int i = 0; i < n->inputs().size(); ++i) {
        auto* pin = new PinItem(this, n->inputs().at(i), nodeId);
        pin->setPos(0, rowCenter(i));
        m_pins.insert(n->inputs().at(i).id, pin);
    }
    for (int i = 0; i < n->outputs().size(); ++i) {
        auto* pin = new PinItem(this, n->outputs().at(i), nodeId);
        pin->setPos(kWidth, rowCenter(i));
        m_pins.insert(n->outputs().at(i).id, pin);
    }

    refresh();
}

const ng::Node* NodeItem::node() const
{
    return m_graph->node(m_nodeId);
}

double NodeItem::height() const
{
    return kHeaderHeight + 8 + m_rowCount * kRowHeight + kFooterHeight;
}

QRectF NodeItem::boundingRect() const
{
    // Includes the drop shadow.
    return QRectF(-2, -2, kWidth + 7, height() + 8);
}

void NodeItem::refresh()
{
    const ng::Node* n = node();
    if (!n)
        return;

    QString tip = QStringLiteral("%1\nType: %2\nStatus: %3")
                      .arg(n->displayName(), n->typeId(), ng::nodeStatusName(n->status()));
    if (!n->errorMessage().isEmpty())
        tip += QStringLiteral("\n\n") + n->errorMessage();
    setToolTip(tip);

    for (PinItem* pin : std::as_const(m_pins))
        pin->update();
    update();
}

QVariant NodeItem::itemChange(GraphicsItemChange change, const QVariant& value)
{
    if (change == ItemPositionHasChanged) {
        // Model is the source of truth; NodeScene reacts to nodeMoved and
        // re-routes the attached wires.
        m_graph->setNodePosition(m_nodeId, value.toPointF());
    } else if (change == ItemSelectedHasChanged) {
        setZValue(value.toBool() ? 2 : 1);
    }
    return QGraphicsItem::itemChange(change, value);
}

void NodeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget)
{
    Q_UNUSED(option);
    Q_UNUSED(widget);

    const ng::Node* n = node();
    if (!n)
        return;

    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);

    const QRectF body(0, 0, kWidth, height());
    const QColor statusColor = EditorStyle::statusColor(n->status());

    // Shadow and body.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(0, 0, 0, 90));
    painter->drawRoundedRect(body.translated(3, 4), kCornerRadius, kCornerRadius);
    painter->setBrush(EditorStyle::kNodeBody);
    painter->drawRoundedRect(body, kCornerRadius, kCornerRadius);

    // Header: draw the rounded body shape clipped to the header strip so only
    // the top corners are rounded.
    const QRectF headerRect(0, 0, kWidth, kHeaderHeight);
    painter->save();
    painter->setClipRect(headerRect);
    QLinearGradient gradient(headerRect.topLeft(), headerRect.bottomLeft());
    gradient.setColorAt(0, m_headerColor.lighter(125));
    gradient.setColorAt(1, m_headerColor);
    painter->setBrush(gradient);
    painter->drawRoundedRect(body, kCornerRadius, kCornerRadius);
    painter->restore();

    // Title.
    QFont titleFont = painter->font();
    titleFont.setPointSizeF(11);
    titleFont.setBold(true);
    painter->setFont(titleFont);
    painter->setPen(EditorStyle::kText);
    const QRectF titleRect = headerRect.adjusted(10, 0, -28, 0);
    painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft,
                      QFontMetricsF(titleFont).elidedText(n->displayName(), Qt::ElideRight,
                                                          titleRect.width()));

    // Status dot.
    painter->setPen(QPen(QColor(0, 0, 0, 120), 1));
    painter->setBrush(statusColor);
    painter->drawEllipse(QPointF(kWidth - 15, kHeaderHeight / 2), 5, 5);

    // Pin labels. Unconnected inputs with a fallback property show its value.
    QFont labelFont = painter->font();
    labelFont.setPointSizeF(10);
    labelFont.setBold(false);
    painter->setFont(labelFont);
    const QFontMetricsF labelMetrics(labelFont);
    const double halfWidth = kWidth / 2 - 16;

    for (int i = 0; i < n->inputs().size(); ++i) {
        const ng::Pin& pin = n->inputs().at(i);
        const QRectF row(14, kHeaderHeight + 4 + i * kRowHeight, halfWidth + 30, kRowHeight);
        QString text = pin.name;
        const bool connected = m_graph->isPinConnected({ m_nodeId, pin.id });
        painter->setPen(EditorStyle::kText);
        if (!connected && !pin.fallbackProperty.isEmpty()) {
            text += QStringLiteral(" = ")
                    + ng::formatValue(n->property(pin.fallbackProperty), pin.type);
        } else if (!connected) {
            painter->setPen(EditorStyle::kTextDim);
        }
        painter->drawText(row, Qt::AlignVCenter | Qt::AlignLeft,
                          labelMetrics.elidedText(text, Qt::ElideRight, row.width()));
    }

    painter->setPen(EditorStyle::kText);
    for (int i = 0; i < n->outputs().size(); ++i) {
        const ng::Pin& pin = n->outputs().at(i);
        const QRectF row(kWidth - 14 - halfWidth, kHeaderHeight + 4 + i * kRowHeight, halfWidth,
                         kRowHeight);
        painter->drawText(row, Qt::AlignVCenter | Qt::AlignRight,
                          labelMetrics.elidedText(pin.name, Qt::ElideRight, row.width()));
    }

    // Footer: result or error on the first line, status on the second.
    const double footerTop = height() - kFooterHeight;
    painter->setPen(QPen(QColor(255, 255, 255, 25), 1));
    painter->drawLine(QPointF(8, footerTop), QPointF(kWidth - 8, footerTop));

    const QRectF line1(10, footerTop + 3, kWidth - 20, 19);
    const QRectF line2(10, footerTop + 21, kWidth - 20, 17);

    QString resultText;
    QColor resultColor = EditorStyle::kText;
    QFont resultFont = labelFont;
    if (n->status() == ng::NodeStatus::Failed || n->status() == ng::NodeStatus::Skipped) {
        resultText = n->errorMessage();
        resultColor = statusColor;
    } else if (n->hasValidCache()) {
        resultText = n->resultSummary().isEmpty() ? QObject::tr("Done")
                                                  : QStringLiteral("= ") + n->resultSummary();
        resultFont.setBold(true);
        resultFont.setPointSizeF(11);
    } else {
        resultText = QObject::tr("No result");
        resultColor = EditorStyle::kTextDim;
    }
    painter->setFont(resultFont);
    painter->setPen(resultColor);
    painter->drawText(line1, Qt::AlignVCenter | Qt::AlignLeft,
                      QFontMetricsF(resultFont).elidedText(resultText, Qt::ElideRight,
                                                           line1.width()));

    QFont statusFont = labelFont;
    statusFont.setPointSizeF(9);
    painter->setFont(statusFont);
    painter->setPen(statusColor);
    QString statusText = ng::nodeStatusName(n->status());
    if (n->status() == ng::NodeStatus::Success && n->lastResultFromCache())
        statusText += QObject::tr(" (cached)");
    painter->drawText(line2, Qt::AlignVCenter | Qt::AlignLeft, statusText);
    painter->setPen(EditorStyle::kTextDim);
    painter->drawText(line2, Qt::AlignVCenter | Qt::AlignRight,
                      QObject::tr("runs: %1").arg(n->executionCount()));

    // Border: selection wins over status.
    QPen border;
    if (isSelected()) {
        border = QPen(EditorStyle::kSelection, 2.5);
    } else if (n->status() == ng::NodeStatus::Idle) {
        border = QPen(EditorStyle::kNodeBorder, 1.5);
    } else {
        border = QPen(statusColor.darker(110), 1.5);
    }
    painter->setPen(border);
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(body, kCornerRadius, kCornerRadius);
}
