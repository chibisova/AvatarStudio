#include "openglwidget.h"

#include "viewer/displaygeometry.h"

#include <QDebug>
#include <QVector4D>
#include <QMatrix4x4>
#include <QTimer>
#include <QDir>
#include <algorithm>

OpenGLWidget::OpenGLWidget(QWidget *parent)
    : QOpenGLWidget(parent)
{
    shaderProgram = new QOpenGLShaderProgram();
    setFocusPolicy(Qt::StrongFocus);
}

void OpenGLWidget::initializeGL()
{

    initializeOpenGLFunctions(); // Initializes the Qt-provided OpenGL function interface

    glClearColor(0.08f, 0.09f, 0.11f, 1.0f); // clear and draw current frame

    if (!shaderProgram->addShaderFromSourceCode(
            QOpenGLShader::Vertex,
            R"(
            attribute vec3 position;
            attribute vec3 normal;
            attribute vec3 vertexColor;

            uniform mat4 model;
            uniform mat4 view;
            uniform mat4 projection;
            uniform mat3 normalMatrix;

            varying vec3 vertexNormal;
            varying vec3 color;

            void main()
            {
                vertexNormal = normalMatrix * normal;

                gl_Position = projection * view * model * vec4(position, 1.0);

                color = vertexColor;
            }
        )"))
    {
        qDebug() << shaderProgram->log();
    }


    if (!shaderProgram->addShaderFromSourceCode(
            QOpenGLShader::Fragment,
            R"(
            uniform vec4 triangleColor;
            uniform vec3 lightDirection;

            varying vec3 vertexNormal;
            varying vec3 color;


            void main()
            {
                float brightness = max(
                    dot(normalize(vertexNormal), normalize(lightDirection)),
                    0.0
                );

                float ambient = 0.2;

                vec3 finalColor = color * (ambient + brightness);

                gl_FragColor = vec4(finalColor, triangleColor.a);
            }
            )"
            ))
    {
        qDebug() << shaderProgram->log();
    }

    qDebug() << "Working directory:" << QDir::currentPath();

    // Load OBJ
    if (objLoader.load("../../models/mhr_identity0.obj"))
    {
        qDebug() << "OBJ loaded!";
        qDebug() << "Vertex count:" << objLoader.vertices().size();
    }
    else
    {
        qDebug() << "Failed to load OBJ!";
    }

    negativeLoaders.resize(3);
    positiveLoaders.resize(3);

    // Initial geometry (m_currentVertices) was prepared in the constructor.
    qDebug() << "Render vertices:" << m_currentVertices.size();
    qDebug() << "Vertices:" << objLoader.triangleVertices().size();
    qDebug() << "Normals:" << objLoader.triangleNormals().size();

    // Load min and max parameter models

    for (int i = 0; i < 3; ++i)
    {
        QString negativePath =
            QString("../../models/mhr_identity%1_-2.obj").arg(i);

        QString positivePath =
            QString("../../models/mhr_identity%1_+2.obj").arg(i);

        bool negativeLoaded =
            negativeLoaders[i].load(negativePath);

        bool positiveLoaded =
            positiveLoaders[i].load(positivePath);

        qDebug() << "I" << i
                 << "negative:" << negativeLoaded
                 << "positive:" << positiveLoaded;

        qDebug() << "  negative vertices:"
                 << negativeLoaders[i].triangleVertices().size();

        qDebug() << "  positive vertices:"
                 << positiveLoaders[i].triangleVertices().size();
    }

    // Calculate the bounding box of loaded model to calibrate camera view
    qDebug() << "Min bounds:" << objLoader.minBounds();
    qDebug() << "Max bounds:" << objLoader.maxBounds();

    QVector3D minBounds = objLoader.minBounds();
    QVector3D maxBounds = objLoader.maxBounds();

    QVector3D meshCenter = (minBounds + maxBounds) * 0.5f;

    camera.setTarget(meshCenter);

    qDebug() << "Mesh center:" << meshCenter;

    const auto& meshVertices = m_currentVertices;

    shaderProgram->bindAttributeLocation("position", 0);
    shaderProgram->bindAttributeLocation("normal", 1);
    shaderProgram->bindAttributeLocation("vertexColor", 2);

    if (!shaderProgram->link())
    {
        qDebug() << shaderProgram->log();
    }

    // Upload verticies
    glGenBuffers(1, &vbo);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);

    glBufferData(
        GL_ARRAY_BUFFER,
        meshVertices.size() * sizeof(QVector3D),
        meshVertices.data(),
        GL_STATIC_DRAW
    );

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, 0);
    glEnableVertexAttribArray(0);
    glEnable(GL_DEPTH_TEST);


    // Smooth normals for the initial mesh were computed in the constructor.
    // Upload normals
    glGenBuffers(1, &normalVbo);

    glBindBuffer(GL_ARRAY_BUFFER, normalVbo);

    glBufferData(
        GL_ARRAY_BUFFER,
        m_currentNormals.size() * sizeof(QVector3D),
        m_currentNormals.data(),
        GL_STATIC_DRAW
        );

    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);

    glEnableVertexAttribArray(1);

    // Create vertex color buffer
    // Create vertex color buffer with a default white color for every vertex.
    updateColors();
    const std::vector<QVector3D>& initialColors = m_currentColors;

    glGenBuffers(1, &colorVbo);
    glBindBuffer(GL_ARRAY_BUFFER, colorVbo);

    glBufferData(
        GL_ARRAY_BUFFER,
        initialColors.size() * sizeof(QVector3D),
        initialColors.data(),
        GL_DYNAMIC_DRAW
        );

    glVertexAttribPointer(
        2, 3, GL_FLOAT, GL_FALSE, sizeof(QVector3D), nullptr
        );

    glEnableVertexAttribArray(2);

    // Animate object's rotation

    QTimer *timer = new QTimer(this);

    connect(timer, &QTimer::timeout, this, QOverload<>::of(&OpenGLWidget::update));

    timer->start(16);

    qDebug() << "OpenGL Version:" << reinterpret_cast<const char *>(glGetString(GL_VERSION));
    qDebug() << "OpenGL Vendor:" << reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    qDebug() << "OpenGL Renderer:" << reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    m_colorsDirty = false;
}

void OpenGLWidget::resizeGL(int width, int height)
{
    if (width <= 0 || height <= 0)
        return;

    glViewport(0, 0, width, height);
}


void OpenGLWidget::paintGL()
{
    if (m_meshDirty)
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);

        glBufferData(
            GL_ARRAY_BUFFER,
            m_currentVertices.size() * sizeof(QVector3D),
            m_currentVertices.data(),
            GL_DYNAMIC_DRAW
            );

        glBindBuffer(GL_ARRAY_BUFFER, normalVbo);

        glBufferData(
            GL_ARRAY_BUFFER,
            m_currentNormals.size() * sizeof(QVector3D),
            m_currentNormals.data(),
            GL_DYNAMIC_DRAW
            );

        m_meshDirty = false;
    }

    if (m_colorsDirty)
    {
        glBindBuffer(GL_ARRAY_BUFFER, colorVbo);
        glBufferData(
            GL_ARRAY_BUFFER,
            m_currentColors.size() * sizeof(QVector3D),
            m_currentColors.data(),
            GL_DYNAMIC_DRAW
            );
        m_colorsDirty = false;
    }

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); // clears the frame

    shaderProgram->bind();



    shaderProgram->setUniformValue(
        "lightDirection",
        QVector3D(1.0f, 1.0f, 1.0f)
    );

    shaderProgram->setUniformValue(
        "triangleColor",
        QVector4D(1.0f, 1.0f, 1.0f, 1.0f)
    );

    QMatrix4x4 model;
    model.rotate(rotationAngle, 0.0f, 1.0f, 0.0f);

    QMatrix4x4 view = camera.viewMatrix();

    float aspectRatio = float(width()) / float(height());

    QMatrix4x4 projection =
        camera.projectionMatrix(
        aspectRatio,
        45.0f,
        0.01f,
        1000.f
        );

    QMatrix3x3 normalMatrix = model.normalMatrix();

    shaderProgram->setUniformValue("normalMatrix", normalMatrix);

    shaderProgram->setUniformValue("model", model);
    shaderProgram->setUniformValue("view", view);
    shaderProgram->setUniformValue("projection", projection);

    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_currentVertices.size()));

    // rotationAngle += 1.0f;

    if (rotationAngle >= 360.0f)
        rotationAngle -= 360.0f;

}

void OpenGLWidget::updateMeshVertices(
    const std::vector<QVector3D>& vertices)
{
    makeCurrent();

    m_currentVertices = vertices;

    // These vertices are already expanded into triangles.
    // Calculate flat normals here only if this function is used.
    std::vector<QVector3D> normals(vertices.size());

    for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
        QVector3D normal = QVector3D::crossProduct(
                               vertices[i + 1] - vertices[i],
                               vertices[i + 2] - vertices[i]
                               ).normalized();

        normals[i] = normal;
        normals[i + 1] = normal;
        normals[i + 2] = normal;
    }

    m_currentNormals = normals;
    m_meshDirty = true;

    update();
    doneCurrent();
}

// Camera controls

void OpenGLWidget::wheelEvent(QWheelEvent *event)
{

    float delta = event->angleDelta().y() / 120.0f * 0.2f;
    camera.zoom(delta);

    update();
}

void OpenGLWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton &&
        event->modifiers() & Qt::ShiftModifier)
    {
        isPanning = true;
        lastMousePosition = event->pos();
        return;
    }

    if (event->button() == Qt::LeftButton)
    {
        isDragging = true;
        lastMousePosition = event->pos();
    }

    if (event->button() == Qt::MiddleButton)
    {

        isPanning = true;
        lastMousePosition = event->pos();
    }

    setFocus();
}


void OpenGLWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (isPanning)
    {
        QPoint delta = event->pos() - lastMousePosition;

        camera.pan(-delta.x() * 0.01f,
                   delta.y() * 0.01f);

        lastMousePosition = event->pos();

        update();
        return;
    }

    if (!isDragging)
        return;

    QPoint delta = event->pos() - lastMousePosition;

    camera.orbit(delta.x() * 0.5f,
                 delta.y() * 0.5f);

    lastMousePosition = event->pos();

    update();
}

void OpenGLWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        isDragging = false;
        isPanning = false;
    }

    if (event->button() == Qt::MiddleButton)
    {
        isPanning = false;
    }
}

void OpenGLWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_R)
    {
        camera.reset();
        update();
    }
}

bool OpenGLWidget::displayMesh(const human::HumanMeshPtr& mesh, QString* error)
{
    if (!mesh) {
        if (error)
            *error = QStringLiteral("Empty mesh.");
        return false;
    }
    if (!mesh->validate(error))
        return false;

    // Converted copy in the display frame; `mesh` stays untouched.
    const viewer::DisplayGeometry geometry = viewer::toDisplayGeometry(*mesh);

    std::vector<QVector3D> renderVertices;
    renderVertices.reserve(geometry.triangles.size());
    for (std::int32_t index : geometry.triangles)
        renderVertices.push_back(geometry.positions[index]);

    if (geometry.normals.empty()) {
        m_currentNormals = calculateSmoothNormals(geometry.positions, geometry.triangles);
    } else {
        m_currentNormals.clear();
        m_currentNormals.reserve(geometry.triangles.size());
        for (std::int32_t index : geometry.triangles)
            m_currentNormals.push_back(geometry.normals[index]);
    }

    m_currentVertices = std::move(renderVertices);
    m_displayTriangles = geometry.triangles;
    m_mesh = mesh;
    m_overlay.clear(); // overlays belong to the previous mesh
    updateColors();
    m_meshDirty = true;
    update();
    emit meshChanged();
    return true;
}

void OpenGLWidget::clearMesh()
{
    m_mesh.reset();
    m_currentVertices.clear();
    m_currentNormals.clear();
    m_displayTriangles.clear();
    m_overlay.clear();
    updateColors();
    m_meshDirty = true;
    update();
    emit meshChanged();
}

void OpenGLWidget::setVertexOverlay(std::vector<float> values)
{
    if (!values.empty() && (!m_mesh || int(values.size()) != m_mesh->vertexCount()))
        return;
    m_overlay = std::move(values);
    updateColors();
    update();
}

void OpenGLWidget::updateColors()
{
    if (m_overlay.empty()) {
        m_currentColors.assign(m_currentVertices.size(), QVector3D(1.0f, 1.0f, 1.0f));
    } else {
        m_currentColors.clear();
        m_currentColors.reserve(m_displayTriangles.size());
        for (std::int32_t index : m_displayTriangles)
            m_currentColors.push_back(influenceToColor(m_overlay[index]));
    }
    m_colorsDirty = true;
}

std::vector<QVector3D> OpenGLWidget::calculateSmoothNormals(
    const std::vector<QVector3D>& vertices,
    const std::vector<std::int32_t>& faces)
{
    // One accumulated normal per original vertex.
    std::vector<QVector3D> vertexNormals(vertices.size());

    // Accumulate each triangle's normal at its three vertices.
    for (size_t i = 0; i + 2 < faces.size(); i += 3)
    {
        int i0 = faces[i];
        int i1 = faces[i + 1];
        int i2 = faces[i + 2];

        const QVector3D& v0 = vertices[i0];
        const QVector3D& v1 = vertices[i1];
        const QVector3D& v2 = vertices[i2];

        QVector3D faceNormal =
            QVector3D::crossProduct(v1 - v0, v2 - v0);

        vertexNormals[i0] += faceNormal;
        vertexNormals[i1] += faceNormal;
        vertexNormals[i2] += faceNormal;
    }

    // Normalize the accumulated normals.
    for (auto& normal : vertexNormals)
    {
        if (normal.lengthSquared() > 1e-12f)
            normal.normalize();
    }

    // Expand normals in exactly the same order as the triangle list.
    std::vector<QVector3D> triangleNormals;
    triangleNormals.reserve(faces.size());

    for (std::int32_t index : faces)
        triangleNormals.push_back(vertexNormals[index]);

    return triangleNormals;
}

QVector3D OpenGLWidget::influenceToColor(float influence)
{

    QVector3D blue = QVector3D(0.0f, 0.0f, 1.0f);
    QVector3D cyan = QVector3D(0.0f, 1.0f, 1.0f);
    QVector3D green = QVector3D(0.0f, 1.0f, 0.0f);
    QVector3D yellow = QVector3D(1.0f, 1.0f, 0.0f);
    QVector3D red = QVector3D(1.0f, 0.0f, 0.0f);

    float clamp_inlfuence = std::clamp(influence, 0.0f, 1.0f);

    float scaled = clamp_inlfuence * 4.0f;

    QVector3D A = blue;
    QVector3D B = cyan;

    int segment = 0;
    float t = 0.0f;

    if (scaled < 1){
        segment = 0;
        A = blue;
        B = cyan;
    } else if (scaled < 2) {
        segment = 1;
        A = cyan;
        B = green;
    } else if (scaled < 3) {
        segment = 2;
        A = green;
        B = yellow;
    } else {
        segment = 3;
        A = yellow;
        B = red;
    }

    t = scaled - segment;

    return A + t*(B-A);
}
