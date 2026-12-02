#pragma once

#include "nodegraph/node.h"

#include <QGraphicsPathItem>

// A wire between an output pin and an input pin, drawn as a horizontal
// S-curve. Also used (with an empty id) for the preview wire while dragging.
class ConnectionItem : public QGraphicsPathItem
{
public:
    enum { Type = UserType + 3 };

    ConnectionItem(const QString& connectionId, const ng::PinRef& from, const ng::PinRef& to,
                   const QColor& color);

    int type() const override { return Type; }

    const QString& connectionId() const { return m_connectionId; }
    const ng::PinRef& from() const { return m_from; }
    const ng::PinRef& to() const { return m_to; }
    bool isPreview() const { return m_connectionId.isEmpty(); }

    void setColor(const QColor& color);
    void setEndpoints(const QPointF& outputPos, const QPointF& inputPos);

    QPainterPath shape() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
               QWidget* widget) override;

    static QPainterPath wirePath(const QPointF& outputPos, const QPointF& inputPos);

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override;

private:
    QString m_connectionId;
    ng::PinRef m_from;
    ng::PinRef m_to;
    QColor m_color;
    bool m_hovered = false;
};
