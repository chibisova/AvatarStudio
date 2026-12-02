#pragma once

#include <QColor>
#include <QGraphicsItem>
#include <QHash>

namespace ng {
class Graph;
class Node;
} // namespace ng

class PinItem;

// Visual representation of one graph node. Holds no state of its own: it
// reads name, pins, properties and execution state from the model on paint.
//
// Layout (top to bottom): coloured header with title and status dot,
// one row per pin pair (inputs left, outputs right), footer with the latest
// result or error and the execution status.
class NodeItem : public QGraphicsItem
{
public:
    enum { Type = UserType + 1 };
    static constexpr double kWidth = 210;
    static constexpr double kHeaderHeight = 28;
    static constexpr double kRowHeight = 24;
    static constexpr double kFooterHeight = 42;
    static constexpr double kCornerRadius = 7;

    NodeItem(ng::Graph* graph, const QString& nodeId, const QColor& headerColor);

    int type() const override { return Type; }
    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
               QWidget* widget) override;

    const QString& nodeId() const { return m_nodeId; }
    PinItem* pinItem(const QString& pinId) const { return m_pins.value(pinId); }
    QList<PinItem*> pinItems() const { return m_pins.values(); }

    // Call when the model changed (status, properties, name, connections).
    void refresh();

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;

private:
    const ng::Node* node() const;
    double height() const;

    ng::Graph* m_graph;
    QString m_nodeId;
    QColor m_headerColor;
    int m_rowCount = 0;
    QHash<QString, PinItem*> m_pins;
};
