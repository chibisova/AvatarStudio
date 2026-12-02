#ifndef OPENGLWIDGET_H
#define OPENGLWIDGET_H

#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QString>
#include <vector>

#include "OBJLoader.h"
#include "camera.h"
#include "human/meshdisplay.h"

// Generic 3D viewer for human::HumanMesh of any representation. Meshes are
// converted into the display frame (viewer::toDisplayGeometry: axes, units,
// normals, winding) on a copy; the shown HumanMesh is never modified.
// Representation-specific controls (MHR sliders/heatmap) live outside, in
// mhr::MhrViewerController, and talk to this widget only through
// human::MeshDisplay.
class OpenGLWidget : public QOpenGLWidget, protected QOpenGLFunctions, public human::MeshDisplay
{
    Q_OBJECT

public:
    explicit OpenGLWidget(QWidget *parent = nullptr);

    // human::MeshDisplay
    bool displayMesh(const human::HumanMeshPtr& mesh, QString* error) override;
    human::HumanMeshPtr displayedMesh() const override { return m_mesh; }
    void setVertexOverlay(std::vector<float> values) override;
    // Removes the displayed mesh; the view renders empty until the next
    // displayMesh(). Emits meshChanged.
    void clearMesh();

    // Blue -> cyan -> green -> yellow -> red for [0, 1].
    static QVector3D influenceToColor(float influence);

    // Rendered (triangle-expanded) data, for tests.
    const std::vector<QVector3D>& renderPositions() const { return m_currentVertices; }
    const std::vector<QVector3D>& renderNormals() const { return m_currentNormals; }
    const std::vector<QVector3D>& renderColors() const { return m_currentColors; }

signals:
    void meshChanged();

protected:
    void initializeGL() override;
    void resizeGL(int width, int height) override;
    void paintGL() override;

    void wheelEvent(QWheelEvent *event) override;

    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

    void keyPressEvent(QKeyEvent *event) override;

    void updateMeshVertices(const std::vector<QVector3D>& vertices);

private:
    QOpenGLShaderProgram *shaderProgram;
    GLuint vbo;
    GLuint normalVbo;
    GLuint colorVbo;

    OBJLoader objLoader;

    std::vector<OBJLoader> negativeLoaders;
    std::vector<OBJLoader> positiveLoaders;

    Camera camera;

    float rotationAngle = 0.0f;
    QPoint lastMousePosition;
    bool isDragging = false;

    bool isPanning = false;

    std::vector<QVector3D> m_currentVertices;
    std::vector<QVector3D> m_currentNormals;
    std::vector<QVector3D> m_currentColors;

public:
    // Smooth per-vertex normals, expanded in triangle-list order.
    static std::vector<QVector3D> calculateSmoothNormals(
        const std::vector<QVector3D>& vertices,
        const std::vector<std::int32_t>& faces
        );

private:
    void updateColors();

    human::HumanMeshPtr m_mesh;
    std::vector<std::int32_t> m_displayTriangles; // winding as rendered
    std::vector<float> m_overlay;                 // per vertex; empty = none

    bool m_meshDirty = false;
    bool m_colorsDirty = false;
};

#endif // OPENGLWIDGET_H