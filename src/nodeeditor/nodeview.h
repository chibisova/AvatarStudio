#pragma once

#include <QGraphicsView>

// Canvas view with zoom and pan.
//
//  - Mouse wheel / pinch / Cmd(Ctrl)+scroll: zoom around the cursor
//  - Trackpad two-finger scroll: pan
//  - Middle-button drag, or Space + left drag: pan
//  - Left drag on empty space: rubber-band selection
//
// Right-drag panning (as in Unreal) is deliberately not used: on macOS the
// context menu is delivered on mouse press, which conflicts with it.
class NodeView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit NodeView(QWidget* parent = nullptr);

    void zoomBy(double factor);
    void resetZoom();
    void frameAll();
    // Frames all nodes now, or as soon as the view has a real size (the
    // editor may be built while its tab is still hidden).
    void requestFrameAll();
    double zoomLevel() const;

signals:
    void zoomChanged(double zoom);

protected:
    bool viewportEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void panBy(const QPointF& delta);

    bool m_middlePanning = false;
    bool m_spaceHeld = false;
    bool m_framePending = false;
    QPoint m_lastPanPos;
};
