#include "nodeeditor/nodeview.h"

#include "nodeeditor/nodescene.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>

namespace {
constexpr double kMinZoom = 0.15;
constexpr double kMaxZoom = 3.0;
} // namespace

NodeView::NodeView(QWidget* parent)
    : QGraphicsView(parent)
{
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    // Wires span large areas; partial updates leave artefacts behind.
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setDragMode(QGraphicsView::RubberBandDrag);
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
}

double NodeView::zoomLevel() const
{
    return transform().m11();
}

void NodeView::zoomBy(double factor)
{
    const double current = zoomLevel();
    const double target = std::clamp(current * factor, kMinZoom, kMaxZoom);
    if (qFuzzyCompare(target, current))
        return;
    scale(target / current, target / current);
    emit zoomChanged(target);
}

void NodeView::resetZoom()
{
    const QPointF center = mapToScene(viewport()->rect().center());
    resetTransform();
    centerOn(center);
    emit zoomChanged(1.0);
}

void NodeView::frameAll()
{
    auto* nodeScene = qobject_cast<NodeScene*>(scene());
    const QRectF bounds = nodeScene ? nodeScene->nodesBoundingRect() : QRectF();
    if (bounds.isEmpty()) {
        resetTransform();
        centerOn(0, 0);
        emit zoomChanged(1.0);
        return;
    }

    fitInView(bounds.adjusted(-60, -60, 60, 60), Qt::KeepAspectRatio);
    // Do not blow small graphs up beyond 1:1.
    if (zoomLevel() > 1.0) {
        resetTransform();
        centerOn(bounds.center());
    } else if (zoomLevel() < kMinZoom) {
        const double factor = kMinZoom / zoomLevel();
        scale(factor, factor);
        centerOn(bounds.center());
    }
    emit zoomChanged(zoomLevel());
}

void NodeView::requestFrameAll()
{
    if (isVisible() && viewport()->width() > 50 && viewport()->height() > 50) {
        m_framePending = false;
        frameAll();
    } else {
        m_framePending = true;
    }
}

void NodeView::resizeEvent(QResizeEvent* event)
{
    QGraphicsView::resizeEvent(event);
    if (m_framePending)
        requestFrameAll();
}

void NodeView::panBy(const QPointF& delta)
{
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() - qRound(delta.x()));
    verticalScrollBar()->setValue(verticalScrollBar()->value() - qRound(delta.y()));
}

bool NodeView::viewportEvent(QEvent* event)
{
    // macOS trackpad pinch.
    if (event->type() == QEvent::NativeGesture) {
        auto* gesture = static_cast<QNativeGestureEvent*>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            zoomBy(1.0 + gesture->value());
            return true;
        }
    }
    return QGraphicsView::viewportEvent(event);
}

void NodeView::wheelEvent(QWheelEvent* event)
{
    const bool trackpadScroll = !event->pixelDelta().isNull()
                                && !(event->modifiers() & Qt::ControlModifier);
    if (trackpadScroll) {
        panBy(event->pixelDelta());
    } else {
        const int delta = event->angleDelta().y() != 0 ? event->angleDelta().y()
                                                       : event->pixelDelta().y();
        zoomBy(qPow(1.0015, delta));
    }
    event->accept();
}

void NodeView::mousePressEvent(QMouseEvent* event)
{
    const bool spacePan = m_spaceHeld && event->button() == Qt::LeftButton;
    if (event->button() == Qt::MiddleButton || spacePan) {
        m_middlePanning = true;
        m_lastPanPos = event->position().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void NodeView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_middlePanning) {
        const QPoint pos = event->position().toPoint();
        panBy(pos - m_lastPanPos);
        m_lastPanPos = pos;
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void NodeView::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_middlePanning) {
        m_middlePanning = false;
        if (m_spaceHeld)
            viewport()->setCursor(Qt::OpenHandCursor);
        else
            viewport()->unsetCursor();
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void NodeView::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = true;
        viewport()->setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void NodeView::keyReleaseEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = false;
        if (!m_middlePanning)
            viewport()->unsetCursor();
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}
