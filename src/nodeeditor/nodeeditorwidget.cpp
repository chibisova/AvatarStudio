#include "nodeeditor/nodeeditorwidget.h"

#include "nodeeditor/nodepropertiespanel.h"
#include "nodeeditor/nodescene.h"
#include "nodeeditor/nodeview.h"
#include "nodegraph/basicnodes.h"
#include "nodegraph/graph.h"
#include "nodegraph/graphexecutor.h"
#include "nodegraph/graphserializer.h"

#include <QAction>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSettings>
#include <QSplitter>
#include <QTabWidget>
#include <QStandardPaths>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QSettings settings()
{
    // main() does not set organization/application names, so be explicit.
    return QSettings(QStringLiteral("AvatarStudio"), QStringLiteral("AvatarStudio"));
}

const QString kLastGraphKey = QStringLiteral("nodeEditor/lastGraphPath");

} // namespace

NodeEditorWidget::NodeEditorWidget(const NodeRegistration& registerNodes, QWidget* parent)
    : QWidget(parent)
{
    ng::registerBasicNodes(m_registry);
    if (registerNodes)
        registerNodes(m_registry);

    m_graph = new ng::Graph(this);
    m_executor = std::make_unique<ng::GraphExecutor>(*m_graph);

    m_scene = new NodeScene(m_graph, &m_registry, this);
    m_view = new NodeView(this);
    m_view->setScene(m_scene);

    m_properties = new NodePropertiesPanel(m_graph, &m_registry, this);

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    m_log->setPlaceholderText(tr("Execution log"));

    // Layout: toolbar on top; canvas | properties; log at the bottom.
    auto* horizontal = new QSplitter(Qt::Horizontal, this);
    m_horizontalSplitter = horizontal;
    horizontal->addWidget(m_view);
    horizontal->addWidget(m_properties);
    horizontal->setStretchFactor(0, 1);
    horizontal->setStretchFactor(1, 0);
    horizontal->setCollapsible(1, false); // the inspector is never hidden by a drag
    horizontal->setSizes({ 900, 300 });

    auto* vertical = new QSplitter(Qt::Vertical, this);
    vertical->addWidget(horizontal);
    m_bottomTabs = new QTabWidget(this);
    m_bottomTabs->setDocumentMode(true);
    m_bottomTabs->setTabPosition(QTabWidget::South);
    m_bottomTabs->addTab(m_log, tr("Log"));
    vertical->addWidget(m_bottomTabs);
    vertical->setStretchFactor(0, 1);
    vertical->setStretchFactor(1, 0);
    vertical->setSizes({ 600, 170 });

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    createActions();
    layout->addWidget(vertical, 1);

    connect(m_scene, &NodeScene::selectedNodeChanged, this, [this](const QString& id) {
        m_properties->setNode(id);
        updateActionStates();
        emit selectedNodeChanged(id);
    });
    connect(m_scene, &NodeScene::statusMessage, this, [this](const QString& text, bool isError) {
        log(text, isError ? LogLevel::Error : LogLevel::Info);
    });
    connect(m_scene, &NodeScene::runNodeRequested, this, &NodeEditorWidget::runNode);
    connect(m_properties, &NodePropertiesPanel::runNodeRequested, this, &NodeEditorWidget::runNode);
    connect(m_graph, &ng::Graph::modifiedChanged, this, &NodeEditorWidget::updateTitle);

    restoreLastSession();
    updateActionStates();
}

NodeEditorWidget::~NodeEditorWidget()
{
    // The scene observes the graph; tear it down before the graph goes away.
    m_view->setScene(nullptr);
    delete m_scene;
    m_scene = nullptr;
}

void NodeEditorWidget::createActions()
{
    auto* toolbar = new QToolBar(this);
    m_toolbar = toolbar;
    toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    toolbar->setIconSize(QSize(16, 16));
    layout()->addWidget(toolbar);

    // Shortcuts are scoped to this widget so they do not fire in the 3D viewer tab.
    auto makeAction = [this](const QString& text, const QKeySequence& shortcut,
                             const QString& tip) {
        auto* action = new QAction(text, this);
        if (!shortcut.isEmpty()) {
            action->setShortcut(shortcut);
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            action->setToolTip(QStringLiteral("%1 (%2)").arg(tip, shortcut.toString(
                                                                      QKeySequence::NativeText)));
        } else {
            action->setToolTip(tip);
        }
        addAction(action);
        return action;
    };

    // Add Node: drop-down with one sub-menu per category, placed at the
    // centre of the visible canvas.
    auto* addButton = new QToolButton(toolbar);
    addButton->setText(tr("Add Node"));
    addButton->setToolTip(tr("Add a node at the centre of the view (or right-click the canvas)"));
    addButton->setPopupMode(QToolButton::InstantPopup);
    auto* addMenu = new QMenu(addButton);
    connect(addMenu, &QMenu::aboutToShow, this, [this, addMenu] {
        addMenu->clear();
        m_scene->populateAddNodeMenu(addMenu,
                                     m_view->mapToScene(m_view->viewport()->rect().center()));
    });
    addButton->setMenu(addMenu);
    toolbar->addWidget(addButton);
    toolbar->addSeparator();

    m_runGraphAction = makeAction(tr("Run Graph"), QKeySequence(Qt::CTRL | Qt::Key_R),
                                  tr("Validate and execute the whole graph"));
    connect(m_runGraphAction, &QAction::triggered, this, &NodeEditorWidget::runGraph);
    toolbar->addAction(m_runGraphAction);

    m_runSelectedAction = makeAction(tr("Run Selected Node"),
                                     QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R),
                                     tr("Execute the selected node and its upstream dependencies"));
    connect(m_runSelectedAction, &QAction::triggered, this, &NodeEditorWidget::runSelectedNode);
    toolbar->addAction(m_runSelectedAction);

    QAction* clearAction = makeAction(tr("Clear Results"), QKeySequence(),
                                      tr("Invalidate all cached results"));
    connect(clearAction, &QAction::triggered, this, &NodeEditorWidget::clearResults);
    toolbar->addAction(clearAction);
    toolbar->addSeparator();

    QAction* newAction = makeAction(tr("New"), QKeySequence(Qt::CTRL | Qt::Key_N),
                                    tr("Start an empty graph"));
    connect(newAction, &QAction::triggered, this, &NodeEditorWidget::newGraph);
    toolbar->addAction(newAction);

    auto* examplesButton = new QToolButton(toolbar);
    examplesButton->setText(tr("Examples"));
    examplesButton->setToolTip(tr("Load an example graph"));
    examplesButton->setPopupMode(QToolButton::InstantPopup);
    m_examplesMenu = new QMenu(examplesButton);
    m_examplesMenu->addAction(tr("Number Input → Multiply → Output"), this,
                              &NodeEditorWidget::loadExampleGraph);
    examplesButton->setMenu(m_examplesMenu);
    toolbar->addWidget(examplesButton);

    QAction* openAction = makeAction(tr("Load Graph…"), QKeySequence(Qt::CTRL | Qt::Key_O),
                                     tr("Load a graph from a JSON file"));
    connect(openAction, &QAction::triggered, this, &NodeEditorWidget::openGraph);
    toolbar->addAction(openAction);

    QAction* saveAction = makeAction(tr("Save Graph"), QKeySequence(Qt::CTRL | Qt::Key_S),
                                     tr("Save the graph"));
    connect(saveAction, &QAction::triggered, this, &NodeEditorWidget::saveGraph);
    toolbar->addAction(saveAction);

    QAction* saveAsAction = makeAction(tr("Save As…"),
                                       QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S),
                                       tr("Save the graph to a new file"));
    connect(saveAsAction, &QAction::triggered, this, &NodeEditorWidget::saveGraphAs);
    toolbar->addAction(saveAsAction);
    toolbar->addSeparator();

    // Frame: shortcut "F" only while the canvas has focus, so it does not
    // swallow the letter in text fields.
    auto* frameAction = new QAction(tr("Frame All"), this);
    frameAction->setShortcut(QKeySequence(Qt::Key_F));
    frameAction->setShortcutContext(Qt::WidgetShortcut);
    frameAction->setToolTip(tr("Fit all nodes in the view (F)"));
    m_view->addAction(frameAction);
    connect(frameAction, &QAction::triggered, m_view, &NodeView::frameAll);
    toolbar->addAction(frameAction);

    auto* spacer = new QWidget(toolbar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(spacer);

    m_fileLabel = new QLabel(toolbar);
    m_fileLabel->setContentsMargins(8, 0, 8, 0);
    toolbar->addWidget(m_fileLabel);
}

// ---- Logging ---------------------------------------------------------------

void NodeEditorWidget::log(const QString& message, LogLevel level)
{
    QString color;
    switch (level) {
    case LogLevel::Info:    color = QStringLiteral("#c8c8c8"); break;
    case LogLevel::Success: color = QStringLiteral("#50c86e"); break;
    case LogLevel::Warning: color = QStringLiteral("#e6a03c"); break;
    case LogLevel::Error:   color = QStringLiteral("#eb4646"); break;
    }
    const QString time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    m_log->appendHtml(QStringLiteral("<span style='color:gray'>%1</span> "
                                     "<span style='color:%2'>%3</span>")
                          .arg(time, color, message.toHtmlEscaped()));
}

void NodeEditorWidget::reportExecution(const QString& title, const ng::ExecutionReport& report)
{
    if (report.aborted) {
        log(tr("%1 aborted: graph is invalid.").arg(title), LogLevel::Error);
        for (const QString& error : report.errors)
            log(QStringLiteral("  • ") + error, LogLevel::Error);
        return;
    }

    const QString counts = tr("%1 executed, %2 reused from cache, %3 failed, %4 skipped")
                               .arg(report.executed)
                               .arg(report.reused)
                               .arg(report.failed)
                               .arg(report.skipped);
    log(QStringLiteral("%1: %2").arg(title, counts),
        report.succeeded() ? LogLevel::Success : LogLevel::Error);
    for (const QString& error : report.errors)
        log(QStringLiteral("  • ") + error, LogLevel::Error);

    // Surface results of terminal nodes (no outputs), e.g. Output.
    for (const ng::Node* node : m_graph->nodes()) {
        if (node->outputs().isEmpty() && node->hasValidCache()) {
            log(tr("  %1 = %2").arg(node->displayName(), node->resultSummary()),
                LogLevel::Success);
        }
    }
}

// ---- Execution -------------------------------------------------------------

void NodeEditorWidget::runGraph()
{
    if (m_graph->nodeCount() == 0) {
        log(tr("Nothing to run: the graph is empty."), LogLevel::Warning);
        return;
    }
    m_properties->commitPendingEdits();
    reportExecution(tr("Run Graph"), m_executor->runGraph());
}

void NodeEditorWidget::runSelectedNode()
{
    const QString nodeId = m_scene->selectedNodeId();
    if (nodeId.isEmpty()) {
        log(tr("Run Selected Node: select exactly one node first."), LogLevel::Warning);
        return;
    }
    runNode(nodeId);
}

void NodeEditorWidget::runNode(const QString& nodeId)
{
    const ng::Node* node = m_graph->node(nodeId);
    if (!node)
        return;
    m_properties->commitPendingEdits();
    reportExecution(tr("Run '%1'").arg(node->displayName()), m_executor->runNode(nodeId));
}

void NodeEditorWidget::clearResults()
{
    m_graph->invalidateAll();
    log(tr("All cached results cleared."));
    emit resultsCleared();
}

// ---- Files -----------------------------------------------------------------

bool NodeEditorWidget::maybeSave()
{
    if (!m_graph->isModified())
        return true;

    const auto answer = QMessageBox::warning(
        this, tr("Unsaved Graph"), tr("The node graph has unsaved changes. Save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return saveGraph();
    return answer == QMessageBox::Discard;
}

bool NodeEditorWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Close && !maybeSave()) {
        event->ignore();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void NodeEditorWidget::newGraph()
{
    if (!maybeSave())
        return;
    m_graph->clear();
    setFilePath(QString());
    log(tr("New graph."));
}

void NodeEditorWidget::loadExampleGraph()
{
    loadExample(tr("Example"), [](ng::Graph& graph, const ng::NodeRegistry& registry) {
        using namespace ng;
        Node* input = graph.addNode(registry.create(NodeTypes::NumberInput), QPointF(-380, -40));
        Node* multiply = graph.addNode(registry.create(NodeTypes::Multiply), QPointF(-100, -40));
        Node* output = graph.addNode(registry.create(NodeTypes::Output), QPointF(180, -40));
        graph.setNodeProperty(input->id(), QStringLiteral("value"), 10.0);
        graph.setNodeProperty(multiply->id(), QStringLiteral("b"), 2.0);
        graph.connectPins({ input->id(), QStringLiteral("value") },
                          { multiply->id(), QStringLiteral("a") });
        graph.connectPins({ multiply->id(), QStringLiteral("result") },
                          { output->id(), QStringLiteral("value") });
    });
}

void NodeEditorWidget::addExample(const QString& name, const ExampleBuilder& build)
{
    m_examplesMenu->addAction(name, this, [this, name, build] { loadExample(name, build); });
}

void NodeEditorWidget::loadExample(const QString& name, const ExampleBuilder& build)
{
    if (!maybeSave())
        return;

    m_graph->clear();
    build(*m_graph, m_registry);
    m_graph->setMetadata({ { QStringLiteral("name"), name } });
    m_graph->setModified(false);

    setFilePath(QString());
    m_view->requestFrameAll();
    log(tr("Loaded example graph \u201c%1\u201d. Press Run Graph.").arg(name));
}

void NodeEditorWidget::addBottomPanel(QWidget* panel, const QString& title)
{
    m_bottomTabs->addTab(panel, title);
}

void NodeEditorWidget::showBottomPanel(QWidget* panel)
{
    m_bottomTabs->setCurrentWidget(panel);
}

void NodeEditorWidget::setSidePanel(QWidget* panel, const QString& title)
{
    Q_ASSERT(panel && !m_sidePanel);
    m_sidePanel = panel;

    // canvas | side panel | properties
    m_horizontalSplitter->insertWidget(1, panel);
    m_horizontalSplitter->setStretchFactor(0, 1);
    m_horizontalSplitter->setStretchFactor(1, 0);
    m_horizontalSplitter->setStretchFactor(2, 0);
    m_horizontalSplitter->setCollapsible(1, false);
    m_horizontalSplitter->setSizes({ 650, 350, 300 });

    panel->setVisible(false);

    m_sidePanelAction = new QAction(title, this);
    m_sidePanelAction->setCheckable(true);
    m_sidePanelAction->setChecked(false);
    m_sidePanelAction->setToolTip(tr("Show or hide the %1 panel").arg(title));
    connect(m_sidePanelAction, &QAction::toggled, panel, &QWidget::setVisible);
    addToolBarAction(m_sidePanelAction);
}

void NodeEditorWidget::showSidePanel()
{
    if (m_sidePanelAction)
        m_sidePanelAction->setChecked(true);
}

QString NodeEditorWidget::selectedNodeId() const
{
    return m_scene->selectedNodeId();
}

void NodeEditorWidget::logMessage(const QString& message, bool isError)
{
    log(message, isError ? LogLevel::Error : LogLevel::Info);
}

void NodeEditorWidget::addToolBarAction(QAction* action)
{
    m_toolbar->insertAction(m_toolbar->actions().value(m_toolbar->actions().size() - 2), action);
}

bool NodeEditorWidget::openGraph()
{
    if (!maybeSave())
        return false;

    const QString dir = m_filePath.isEmpty()
                            ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                            : QFileInfo(m_filePath).absolutePath();
    const QString path = QFileDialog::getOpenFileName(this, tr("Load Graph"), dir,
                                                      tr("Node Graph (*.json);;All Files (*)"));
    if (path.isEmpty())
        return false;
    return openGraphFile(path);
}

bool NodeEditorWidget::openGraphFile(const QString& path, bool showErrorDialog)
{
    QStringList warnings;
    QString error;
    if (!ng::GraphSerializer::loadFromFile(path, m_registry, *m_graph, &warnings, &error)) {
        log(tr("Could not load %1: %2").arg(QDir::toNativeSeparators(path), error),
            LogLevel::Error);
        if (showErrorDialog) {
            QMessageBox::critical(this, tr("Load Graph"),
                                  tr("Could not load the graph:\n%1").arg(error));
        }
        return false;
    }

    setFilePath(path);
    settings().setValue(kLastGraphKey, path);
    m_view->requestFrameAll();
    log(tr("Loaded %1 (%2 nodes, %3 connections).")
            .arg(QDir::toNativeSeparators(path))
            .arg(m_graph->nodeCount())
            .arg(m_graph->connections().size()),
        LogLevel::Success);
    for (const QString& warning : warnings)
        log(QStringLiteral("  • ") + warning, LogLevel::Warning);
    return true;
}

bool NodeEditorWidget::saveGraph()
{
    if (m_filePath.isEmpty())
        return saveGraphAs();
    return saveToPath(m_filePath);
}

bool NodeEditorWidget::saveGraphAs()
{
    const QString dir = m_filePath.isEmpty()
                            ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                  + QStringLiteral("/untitled.graph.json")
                            : m_filePath;
    QString path = QFileDialog::getSaveFileName(this, tr("Save Graph"), dir,
                                                tr("Node Graph (*.json)"));
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        path += QStringLiteral(".graph.json");
    return saveToPath(path);
}

bool NodeEditorWidget::saveToPath(const QString& path)
{
    QString error;
    if (!ng::GraphSerializer::saveToFile(*m_graph, path, &error)) {
        log(tr("Could not save %1: %2").arg(QDir::toNativeSeparators(path), error),
            LogLevel::Error);
        QMessageBox::critical(this, tr("Save Graph"),
                              tr("Could not save the graph:\n%1").arg(error));
        return false;
    }
    setFilePath(path);
    settings().setValue(kLastGraphKey, path);
    log(tr("Saved %1.").arg(QDir::toNativeSeparators(path)), LogLevel::Success);
    return true;
}

void NodeEditorWidget::setFilePath(const QString& path)
{
    m_filePath = path;
    updateTitle();
}

void NodeEditorWidget::updateTitle()
{
    const QString name = m_filePath.isEmpty() ? tr("Untitled") : QFileInfo(m_filePath).fileName();
    m_fileLabel->setText(m_graph->isModified() ? name + QStringLiteral(" •") : name);
    m_fileLabel->setToolTip(m_filePath.isEmpty() ? tr("Not saved yet")
                                                 : QDir::toNativeSeparators(m_filePath));
}

void NodeEditorWidget::updateActionStates()
{
    const bool hasSelection = !m_scene->selectedNodeId().isEmpty();
    m_runSelectedAction->setEnabled(hasSelection);
}

void NodeEditorWidget::restoreLastSession()
{
    // Reopen the last saved/loaded graph so work survives an app restart;
    // fall back to the example graph on first launch.
    const QString lastPath = settings().value(kLastGraphKey).toString();
    if (!lastPath.isEmpty() && QFileInfo::exists(lastPath)
        && openGraphFile(lastPath, /*showErrorDialog=*/false))
        return;

    loadExampleGraph();
}
