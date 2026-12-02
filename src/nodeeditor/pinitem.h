#pragma once

#include "nodegraph/node.h"

#include <QGraphicsItem>

class NodeItem;
class NodeScene;

// Clickable pin circle, child of a NodeItem. Pressing on it starts dragging
// a new wire; Alt-click breaks all wires attached to it.
class PinItem : public QGraphicsItem
{
public:
    enum { Type = UserType + 2 };
    static constexpr double kRadius = 5.5;

    PinItem(NodeItem* parent, const ng::Pin& pin, const QString& nodeId);

    int type() const override { return Type; }
    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
               QWidget* widget) override;

    const ng::Pin& pin() const { return m_pin; }
    ng::PinRef ref() const { return { m_nodeId, m_pin.id }; }
    bool isOutput() const { return m_pin.direction == ng::PinDirection::Output; }

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override;

private:
    NodeScene* nodeScene() const;

    ng::Pin m_pin;
    QString m_nodeId;
    bool m_hovered = false;
};
