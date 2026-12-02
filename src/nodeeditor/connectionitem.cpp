#include "nodeeditor/connectionitem.h"

#include "nodeeditor/editorstyle.h"

#include <QPainter>
#include <QPainterPathStroker>
#include <QStyleOptionGraphicsItem>

#include <cmath>

ConnectionItem::ConnectionItem(const QString& connectionId, const ng::PinRef& from,
                               const ng::PinRef& to, const QColor& color)
    : m_connectionId(connectionId)
    , m_from(from)
    , m_to(to)
    , m_color(color)
{
    if (isPreview()) {
        setZValue(10);
    } else {
        setZValue(-1);
        setFlag(ItemIsSelectable);
        setAcceptHoverEvents(true);
        setToolTip(QObject::tr("Click to select, Delete to remove.\nAlt-click a pin to break all its wires."));
    }
}

void ConnectionItem::setColor(const QColor& color)
{
    m_color = color;
    update();
}

void ConnectionItem::setEndpoints(const QPointF& outputPos, const QPointF& inputPos)
{
    setPath(wirePath(outputPos, inputPos));
}

QPainterPath ConnectionItem::wirePath(const QPointF& outputPos, const QPointF& inputPos)
{
    // Tangents leave outputs to the right and enter inputs from the left;
    // their length grows with distance so backward wires loop around nicely.
    const double dx = std::abs(inputPos.x() - outputPos.x());
    const double dy = std::abs(inputPos.y() - outputPos.y());
    const double tangent = std::max(40.0, std::max(dx * 0.5, std::min(dy, 150.0) * 0.6));

    QPainterPath path(outputPos);
    path.cubicTo(outputPos + QPointF(tangent, 0), inputPos - QPointF(tangent, 0), inputPos);
    return path;
}

QPainterPath ConnectionItem::shape() const
{
    // Wide invisible hit area so thin wires are easy to click.
    QPainterPathStroker stroker;
    stroker.setWidth(12);
    return stroker.createStroke(path());
}

void ConnectionItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
                           QWidget* widget)
{
    Q_UNUSED(option);
    Q_UNUSED(widget);

    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);

    if (isSelected()) {
        QPen glow(EditorStyle::kSelection, 6);
        glow.setCapStyle(Qt::RoundCap);
        painter->setPen(glow);
        painter->drawPath(path());
    }

    QColor color = m_color;
    if (m_hovered)
        color = color.lighter(130);

    QPen pen(color, m_hovered || isSelected() ? 3.0 : 2.2);
    pen.setCapStyle(Qt::RoundCap);
    if (isPreview())
        pen.setStyle(Qt::DashLine);
    painter->setPen(pen);
    painter->drawPath(path());
}

void ConnectionItem::hoverEnterEvent(QGraphicsSceneHoverEvent* event)
{
    m_hovered = true;
    update();
    QGraphicsPathItem::hoverEnterEvent(event);
}

void ConnectionItem::hoverLeaveEvent(QGraphicsSceneHoverEvent* event)
{
    m_hovered = false;
    update();
    QGraphicsPathItem::hoverLeaveEvent(event);
}
