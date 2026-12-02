#include "nodeeditor/pinitem.h"

#include "nodeeditor/editorstyle.h"
#include "nodeeditor/nodeitem.h"
#include "nodeeditor/nodescene.h"
#include "nodegraph/graph.h"

#include <QCursor>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>

PinItem::PinItem(NodeItem* parent, const ng::Pin& pin, const QString& nodeId)
    : QGraphicsItem(parent)
    , m_pin(pin)
    , m_nodeId(nodeId)
{
    setAcceptHoverEvents(true);
    setCursor(Qt::CrossCursor);
    setToolTip(QStringLiteral("%1 (%2 %3)\nDrag to connect, Alt-click to disconnect.")
                   .arg(pin.name, ng::dataTypeName(pin.type),
                        isOutput() ? QObject::tr("output") : QObject::tr("input")));
}

NodeScene* PinItem::nodeScene() const
{
    return static_cast<NodeScene*>(scene());
}

QRectF PinItem::boundingRect() const
{
    const double r = kRadius + 4; // larger hit area than the visible dot
    return QRectF(-r, -r, 2 * r, 2 * r);
}

void PinItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget)
{
    Q_UNUSED(option);
    Q_UNUSED(widget);

    NodeScene* s = nodeScene();
    QColor color = EditorStyle::pinColor(m_pin.type);

    // While a wire is being dragged, dim pins it cannot attach to.
    const bool dragging = s && s->isDraggingConnection();
    const bool compatible = dragging && s->isCompatibleDragTarget(ref());
    if (dragging && !compatible && !s->isDragSource(ref()))
        color.setAlpha(60);

    painter->setRenderHint(QPainter::Antialiasing);

    if (m_hovered || compatible) {
        painter->setPen(Qt::NoPen);
        QColor halo = color;
        halo.setAlpha(m_hovered ? 110 : 60);
        painter->setBrush(halo);
        painter->drawEllipse(QPointF(0, 0), kRadius + 3.5, kRadius + 3.5);
    }

    const bool connected = s && s->graph()->isPinConnected(ref());
    painter->setPen(QPen(color, 2));
    painter->setBrush(connected ? QBrush(color) : QBrush(EditorStyle::kNodeBody));
    painter->drawEllipse(QPointF(0, 0), kRadius, kRadius);
}

void PinItem::mousePressEvent(QGraphicsSceneMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }

    if (event->modifiers() & Qt::AltModifier) {
        nodeScene()->breakPinLinks(ref());
        event->accept();
        return;
    }

    nodeScene()->beginConnectionDrag(this, event->scenePos());
    event->accept();
}

void PinItem::mouseMoveEvent(QGraphicsSceneMouseEvent* event)
{
    nodeScene()->updateConnectionDrag(event->scenePos());
}

void PinItem::mouseReleaseEvent(QGraphicsSceneMouseEvent* event)
{
    nodeScene()->endConnectionDrag(event->scenePos());
}

void PinItem::hoverEnterEvent(QGraphicsSceneHoverEvent* event)
{
    m_hovered = true;
    update();
    QGraphicsItem::hoverEnterEvent(event);
}

void PinItem::hoverLeaveEvent(QGraphicsSceneHoverEvent* event)
{
    m_hovered = false;
    update();
    QGraphicsItem::hoverLeaveEvent(event);
}
