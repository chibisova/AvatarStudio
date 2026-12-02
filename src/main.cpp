#include <QApplication>
#include <QMainWindow>
#include <QWidget>
#include <QHBoxLayout>
#include <QSlider>
#include <Qt>
#include <QLabel>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QVector>
#include <QPushButton>
#include <QTimer>
#include <QFrame>

#include "openglwidget.h"
#include "hoverable_slider.h"
#include "measure/measurementnodes.h"
#include "measureui/experimentresultspanel.h"
#include "humannodes/humannodes.h"
#include "humannodes/viewportbridge.h"
#include "meshmeasure/measurenode.h"
#include "mhr/measurementbackend.h"
#include "mhr/mhrnodes.h"
#include "mhr/mhrviewercontroller.h"
#include "nodeeditor/nodeeditorwidget.h"
#include "nodegraph/graph.h"

#include <QAction>
#include <QMessageBox>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // Load the MHR identity model once; the viewer and the node graph share it.
    QString mhrError;
    const mhr::ModelPtr mhrModel =
        mhr::Model::load("../../models/mhr_identity.bin", &mhrError);
    if (!mhrModel)
    {
        qDebug() << "MHR data loading failed:" << mhrError;
    }
    // The MHR model behind the representation-independent interfaces; the
    // topology is copied from the model once and shared by every mesh.
    const mhr::RepresentationPtr mhrRepresentation =
        mhrModel ? std::make_shared<const mhr::MhrRepresentation>(mhrModel) : nullptr;

    QMainWindow window;
    window.setWindowTitle("Avatar Studio");
    window.resize(1200, 800);

    QWidget* centralWidget = new QWidget(&window);    
    QHBoxLayout* layout = new QHBoxLayout(centralWidget);

    QWidget* controlPanel = new QWidget(centralWidget);
    QVBoxLayout* controlLayout = new QVBoxLayout(controlPanel);
    controlPanel->setMinimumWidth(300); // make control tabs wider

    // Which representation the viewer shows. MHR controls below only drive
    // MHR meshes; another representation must be switched away from
    // explicitly.
    QLabel* representationLabel = new QLabel(controlPanel);
    representationLabel->setWordWrap(true);
    controlLayout->addWidget(representationLabel);
    QPushButton* switchToMhrButton = new QPushButton("Switch to MHR", controlPanel);
    switchToMhrButton->setToolTip(
        "Replace the displayed mesh with the MHR mesh for the slider values and enable the MHR controls");
    controlLayout->addWidget(switchToMhrButton);

    QTabWidget *tabWidget = new QTabWidget(controlPanel); // template for parameters tabs
    controlLayout->addWidget(tabWidget);

    QPushButton *resetButton = new QPushButton("Reset", tabWidget);
    controlLayout->addWidget(resetButton);

    OpenGLWidget* openGLWidget = new OpenGLWidget(centralWidget);
    mhr::MhrViewerController* mhrController =
        mhrRepresentation ? new mhr::MhrViewerController(mhrRepresentation, openGLWidget,
                                                         openGLWidget)
                          : nullptr;

    // Heatmap legend
    QWidget* legendWidget = new QWidget(centralWidget);
    QVBoxLayout* legendLayout = new QVBoxLayout(legendWidget);

    QLabel* legendTitle = new QLabel("Influence", legendWidget);
    legendTitle->setAlignment(Qt::AlignCenter);
    legendLayout->addWidget(legendTitle);

    QLabel* highLabel = new QLabel("High", legendWidget);
    highLabel->setAlignment(Qt::AlignCenter);
    legendLayout->addWidget(highLabel);

    QFrame* colorBar = new QFrame(legendWidget);
    colorBar->setFixedSize(24, 180);
    colorBar->setStyleSheet(
        "QFrame {"
        "border: 1px solid #777;"
        "border-radius: 3px;"
        "background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
        "stop:0 red,"
        "stop:0.25 yellow,"
        "stop:0.5 green,"
        "stop:0.75 cyan,"
        "stop:1 blue);"
        "}"
        );

    legendLayout->addWidget(colorBar, 0, Qt::AlignCenter);

    QLabel* lowLabel = new QLabel("Low", legendWidget);
    lowLabel->setAlignment(Qt::AlignCenter);
    legendLayout->addWidget(lowLabel);

    legendLayout->addStretch();

    QWidget *bodyTab = new QWidget(); // body tab
    QWidget *headTab = new QWidget(); // head tab
    QWidget *handsTab = new QWidget(); // hands tab
    tabWidget->addTab(bodyTab, "Body");
    tabWidget->addTab(headTab, "Head");
    tabWidget->addTab(handsTab, "Hands");

    const int parameterCount = mhrController ? mhrRepresentation->shapeSpace().size() : 0;

    // Body tab
    QVBoxLayout *bodyTabLayout = new QVBoxLayout(bodyTab);

    QScrollArea *bodyScrollArea = new QScrollArea(bodyTab);
    bodyScrollArea->setWidgetResizable(true);

    bodyTabLayout->addWidget(bodyScrollArea);

    QWidget *bodyParametersWidget = new QWidget(bodyScrollArea);
    QVBoxLayout *bodyParametersLayout =
        new QVBoxLayout(bodyParametersWidget);
    bodyScrollArea->setWidget(bodyParametersWidget);

    // Head tab
    QVBoxLayout *headTabLayout = new QVBoxLayout(headTab);

    QScrollArea *headScrollArea = new QScrollArea(headTab);
    headScrollArea->setWidgetResizable(true);

    headTabLayout->addWidget(headScrollArea);

    QWidget *headParametersWidget = new QWidget();
    QVBoxLayout *headParametersLayout =
        new QVBoxLayout(headParametersWidget);

    headScrollArea->setWidget(headParametersWidget);

    // Hands tab
    QVBoxLayout *handsTabLayout = new QVBoxLayout(handsTab);

    QScrollArea *handsScrollArea = new QScrollArea(handsTab);
    handsScrollArea->setWidgetResizable(true);

    handsTabLayout->addWidget(handsScrollArea);

    QWidget *handsParametersWidget = new QWidget(); // where hands the parameteres live
    QVBoxLayout *handsParametersLayout =
        new QVBoxLayout(handsParametersWidget);

    handsScrollArea->setWidget(handsParametersWidget);

    QVector<QSlider*> sliders;
    QVector<QLabel*> sliderLabels;

    for (int i = 0; i < parameterCount; ++i)
    {
        // Introduce 3 groups of parameters
        QVBoxLayout *targetLayout = nullptr;

        if (i < 20)
        {
            targetLayout = bodyParametersLayout;
        }
        else if (i < 40)
        {
            targetLayout = headParametersLayout;
        }
        else
        {
            targetLayout = handsParametersLayout;
        }

        HoverableSlider* slider = new HoverableSlider(Qt::Horizontal);

        const human::ParameterDefinition& parameter =
            mhrRepresentation->shapeSpace().parameters()[i];

        slider->setRange(
            parameter.minimum * 100,
            parameter.maximum * 100
            );

        slider->setValue(0);
        sliders.append(slider); // store sliders in collection

        // detec hover
        QObject::connect(
            slider, &HoverableSlider::hovered,
            [mhrController, i]()
            {
                mhrController->showInfluence(i); // no-op unless MHR is active
            }
        );

        QObject::connect(
            slider, &HoverableSlider::unhovered,
            [mhrController, slider]()
            {
                QTimer::singleShot(0, mhrController, [mhrController, slider]()
                {
                    if (!slider->underMouse())
                        mhrController->clearInfluence();
                });
            }
        );

        QLabel* label = new QLabel(
            QString("%1: %2")
                .arg(parameter.name)
                .arg(mhrController->values()[i], 0, 'f', 2)
            );

        sliderLabels.append(label);
        QString parameterName = parameter.name;

        QObject::connect(slider, &QSlider::valueChanged,
                         [mhrController, label, i, parameterName](int value)
                         {
                             float parameterValue = value / 100.0f;

                             mhrController->setValue(i, parameterValue);

                             label->setText(
                                 QString("%1: %2")
                                     .arg(parameterName)
                                     .arg(parameterValue, 0, 'f', 2)
                                 );
                         });

        QVBoxLayout* singleParameterLayout = new QVBoxLayout();

        singleParameterLayout->addWidget(label);
        singleParameterLayout->addWidget(slider);

        targetLayout->addLayout(singleParameterLayout);
    }

    if (mhrController)
    {
        QObject::connect(resetButton, &QPushButton::clicked, mhrController,
                         [mhrController]() { mhrController->resetValues(); });

        // Values changed elsewhere (a mesh from the node graph, reset): move
        // the sliders to match without regenerating the mesh again.
        QObject::connect(mhrController, &mhr::MhrViewerController::valuesChanged,
                         openGLWidget,
                         [mhrController, sliders, sliderLabels]()
                         {
                             const auto& space = mhrController->representation().shapeSpace();
                             for (int i = 0; i < sliders.size(); ++i) {
                                 const float value = mhrController->values()[i];
                                 QSignalBlocker blocker(sliders[i]);
                                 sliders[i]->setValue(qRound(value * 100.0f));
                                 sliderLabels[i]->setText(
                                     QString("%1: %2")
                                         .arg(space.parameters()[i].name)
                                         .arg(value, 0, 'f', 2));
                             }
                         });
    }

    // MHR controls are enabled only while an MHR mesh is displayed.
    auto updateRepresentationUi =
        [mhrController, representationLabel, switchToMhrButton, tabWidget, resetButton]()
        {
            const bool active = mhrController && mhrController->isActive();
            const QString shown = mhrController ? mhrController->displayedRepresentation()
                                                : QStringLiteral("MHR model not loaded");
            representationLabel->setText(
                active ? QString("Representation: <b>%1</b>").arg(shown)
                       : QString("Representation: <b>%1</b><br>MHR controls are disabled. "
                                 "Use \"Switch to MHR\" to edit an MHR body.").arg(shown));
            tabWidget->setEnabled(active);
            resetButton->setEnabled(active);
            switchToMhrButton->setVisible(mhrController && !active);
        };
    if (mhrController)
        QObject::connect(mhrController, &mhr::MhrViewerController::activeChanged,
                         representationLabel, updateRepresentationUi);
    QObject::connect(openGLWidget, &OpenGLWidget::meshChanged, representationLabel,
                     updateRepresentationUi);
    QObject::connect(switchToMhrButton, &QPushButton::clicked, mhrController,
                     [mhrController]()
                     {
                         QString error;
                         if (mhrController && !mhrController->activate(&error))
                             qWarning() << "Switch to MHR failed:" << error;
                     });

    // Start with the neutral MHR body.
    if (mhrController)
        mhrController->activate();
    updateRepresentationUi();

    layout->addWidget(openGLWidget, 1);
    layout->addWidget(legendWidget);
    layout->addWidget(controlPanel);

    // Top-level tabs: the existing 3D viewer and the node graph editor.
    QTabWidget* mainTabs = new QTabWidget(&window);
    mainTabs->setDocumentMode(true);
    mainTabs->addTab(centralWidget, "3D Viewer");

    // Mesh measurement goes through the existing Python implementation
    // (python-fitting/measurements/measurement_engine.py). Paths follow the
    // same build-dir-relative convention as the models above.
    mhr::PythonMeasurementBackend::Config measureConfig;
    measureConfig.python = mhr::PythonMeasurementBackend::findPython(
        { "../../MHR/.pixi/envs/default/bin/python" });
    measureConfig.script = "../../python-fitting/measurements/measure_mesh.py";
    measureConfig.definitions = "../../models/mhr_measurements.json";
    auto measurementBackend =
        std::make_shared<mhr::PythonMeasurementBackend>(measureConfig);

    // Measurement providers by representation. Only MHR LOD 1 (rest pose)
    // has measurement definitions; other meshes are reported as unsupported.
    auto measurementProviders = std::make_shared<measure::MeasurementProviderRegistry>();
    if (mhrRepresentation)
        measurementProviders->add(
            std::make_shared<mhr::MhrMeasurementProvider>(measurementBackend));

    // Generic nodes (viewport, measurement, comparison) are always
    // available; MHR nodes only when the model loaded.
    NodeEditorWidget::NodeRegistration registerMhr =
        [mhrRepresentation, measurementProviders](ng::NodeRegistry& registry)
        {
            human::registerHumanNodes(registry);
            measure::registerMeasurementNodes(registry);
            measure::registerMeshMeasureNode(registry, measurementProviders);
            if (mhrRepresentation)
                mhr::registerMhrNodes(registry, mhrRepresentation);
        };

    NodeEditorWidget* nodeEditor = new NodeEditorWidget(registerMhr, mainTabs);
    mainTabs->addTab(nodeEditor, "Node Graph");

    auto* resultsPanel = new measure::ExperimentResultsPanel(nodeEditor->graph(), nodeEditor);
    nodeEditor->addBottomPanel(resultsPanel, "Experiment Results");
    QObject::connect(nodeEditor, &NodeEditorWidget::selectedNodeChanged, resultsPanel,
                     &measure::ExperimentResultsPanel::setSelectedNode);
    QObject::connect(resultsPanel, &measure::ExperimentResultsPanel::resultsUpdated, nodeEditor,
                     [nodeEditor, resultsPanel]() { nodeEditor->showBottomPanel(resultsPanel); });

    // Graph -> viewer: the bridge forwards meshes (any representation)
    // reaching a "3D Viewport" node. Graph execution never touches OpenGL.
    auto* bridge = new human::ViewportBridge(nodeEditor->graph(), openGLWidget, nodeEditor);
    QObject::connect(bridge, &human::ViewportBridge::message, nodeEditor,
                     &NodeEditorWidget::logMessage);

    // In-editor preview: a second viewer next to the canvas showing the same
    // "3D Viewport" result, toggled from the node editor toolbar. Its own
    // bridge only displays; the log message and the MHR slider sync stay
    // with the main bridge above.
    {
        auto* previewPanel = new QWidget(nodeEditor);
        auto* previewLayout = new QVBoxLayout(previewPanel);
        previewLayout->setContentsMargins(0, 0, 0, 0);
        previewLayout->setSpacing(2);

        auto* previewTitle = new QLabel("Result Preview", previewPanel);
        previewTitle->setContentsMargins(6, 4, 6, 2);
        previewLayout->addWidget(previewTitle);

        auto* previewViewer = new OpenGLWidget(previewPanel);
        previewViewer->setMinimumWidth(220);
        previewLayout->addWidget(previewViewer, 1);

        auto* previewHint = new QLabel(
            "Run a graph with a 3D Viewport node to preview its mesh here.", previewPanel);
        previewHint->setWordWrap(true);
        previewHint->setAlignment(Qt::AlignCenter);
        previewHint->setContentsMargins(6, 2, 6, 4);
        previewHint->setStyleSheet("color: gray;");
        previewLayout->addWidget(previewHint);
        // Hidden until a run produces a mesh for it, then it opens by itself.
        QObject::connect(previewViewer, &OpenGLWidget::meshChanged, previewHint,
                         [previewViewer, previewHint, nodeEditor]()
                         {
                             const bool hasMesh = bool(previewViewer->displayedMesh());
                             previewHint->setVisible(!hasMesh);
                             if (hasMesh)
                                 nodeEditor->showSidePanel();
                         });

        new human::ViewportBridge(nodeEditor->graph(), previewViewer, previewViewer);
        QObject::connect(nodeEditor, &NodeEditorWidget::resultsCleared, previewViewer,
                         &OpenGLWidget::clearMesh);
        nodeEditor->setSidePanel(previewPanel, "Preview");
    }

    if (mhrController)
    {
        // MHR meshes from the graph update the sliders; any other
        // representation disables the MHR controls.
        QObject::connect(bridge, &human::ViewportBridge::meshDisplayed, mhrController,
                         &mhr::MhrViewerController::onMeshDisplayed);

        QAction* captureAction = new QAction("Capture Viewer Parameters", nodeEditor);
        captureAction->setToolTip(
            "Copy the 3D Viewer's current slider values into the selected MHR Parameters node");
        QObject::connect(captureAction, &QAction::triggered, nodeEditor,
                         [mhrController, nodeEditor]()
                         {
                             QString error;
                             if (mhr::captureParameters(*nodeEditor->graph(),
                                                        nodeEditor->selectedNodeId(),
                                                        mhrController->representation(),
                                                        mhrController->values(), &error))
                                 nodeEditor->logMessage(
                                     "Viewer parameters copied into the selected node.", false);
                             else
                                 nodeEditor->logMessage(error, true);
                         });
        nodeEditor->addToolBarAction(captureAction);

        nodeEditor->addExample(
            "MHR Parameters → MHR Mesh → 3D Viewport",
            [](ng::Graph& graph, const ng::NodeRegistry& registry)
            {
                ng::Node* parameters =
                    graph.addNode(registry.create(mhr::NodeTypes::Parameters), QPointF(-420, -40));
                ng::Node* mesh =
                    graph.addNode(registry.create(mhr::NodeTypes::MeshGen), QPointF(-130, -40));
                ng::Node* viewport =
                    graph.addNode(registry.create(human::NodeTypes::Viewport), QPointF(160, -40));
                graph.connectPins({ parameters->id(), "parameters" },
                                  { mesh->id(), "parameters" });
                graph.connectPins({ mesh->id(), "mesh" }, { viewport->id(), "mesh" });
            });

        nodeEditor->addExample(
            "Measurement experiment (synthetic targets)",
            [](ng::Graph& graph, const ng::NodeRegistry& registry)
            {
                ng::Node* parameters =
                    graph.addNode(registry.create(mhr::NodeTypes::Parameters), QPointF(-560, -60));
                ng::Node* mesh =
                    graph.addNode(registry.create(mhr::NodeTypes::MeshGen), QPointF(-280, -60));
                ng::Node* viewport =
                    graph.addNode(registry.create(human::NodeTypes::Viewport), QPointF(10, -200));
                ng::Node* measureNode =
                    graph.addNode(registry.create(measure::NodeTypes::MeshMeasure), QPointF(10, -20));
                ng::Node* target =
                    graph.addNode(registry.create(measure::NodeTypes::Target), QPointF(10, 160));
                ng::Node* compare =
                    graph.addNode(registry.create(measure::NodeTypes::Compare), QPointF(320, 40));
                graph.connectPins({ parameters->id(), "parameters" }, { mesh->id(), "parameters" });
                graph.connectPins({ mesh->id(), "mesh" }, { viewport->id(), "mesh" });
                graph.connectPins({ mesh->id(), "mesh" }, { measureNode->id(), "mesh" });
                graph.connectPins({ measureNode->id(), "measurements" },
                                  { compare->id(), "predicted" });
                graph.connectPins({ target->id(), "measurements" }, { compare->id(), "target" });
                // Made-up subject, not real data: edit these or the MHR parameters.
                graph.setNodeProperties(target->id(),
                                        { { "use_waist", true }, { "waist", 90.0 },
                                          { "use_bust", true }, { "bust", 100.0 },
                                          { "use_hip", true }, { "hip", 104.0 } });
            });
    }
    window.installEventFilter(nodeEditor); // asks about unsaved graph on close

    window.setCentralWidget(mainTabs);
    window.show();

    return app.exec();
}