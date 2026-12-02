#pragma once

#include "nodegraph/noderegistry.h"

#include <QWidget>

#include <functional>
#include <memory>

namespace ng {
class Graph;
class GraphExecutor;
struct ExecutionReport;
} // namespace ng

class NodePropertiesPanel;
class NodeScene;
class NodeView;
class QAction;
class QLabel;
class QMenu;
class QPlainTextEdit;
class QSplitter;
class QTabWidget;
class QToolBar;

// The complete node editor: toolbar, canvas, properties panel and log.
// Owns the graph, the node registry and the executor. Domain modules (e.g.
// MHR) plug in through the registration callback, examples and toolbar
// actions; the editor itself knows only the basic nodes.
class NodeEditorWidget : public QWidget
{
    Q_OBJECT

public:
    using NodeRegistration = std::function<void(ng::NodeRegistry&)>;
    using ExampleBuilder = std::function<void(ng::Graph&, const ng::NodeRegistry&)>;

    // `registerNodes` runs before the last session is restored, so saved
    // graphs using those node types load correctly.
    explicit NodeEditorWidget(const NodeRegistration& registerNodes = {},
                              QWidget* parent = nullptr);
    ~NodeEditorWidget() override;

    ng::Graph* graph() const { return m_graph; }
    const ng::NodeRegistry& registry() const { return m_registry; }
    QString selectedNodeId() const;

    void logMessage(const QString& message, bool isError = false);
    void addToolBarAction(QAction* action);
    // Adds an entry to the Examples menu.
    void addExample(const QString& name, const ExampleBuilder& build);
    void loadExample(const QString& name, const ExampleBuilder& build);
    // Adds a tab next to the execution log (e.g. a results panel).
    void addBottomPanel(QWidget* panel, const QString& title);
    void showBottomPanel(QWidget* panel);
    // Places `panel` to the right of the canvas (left of the properties) and
    // adds a checkable toolbar action `title` that shows/hides it. Hidden at
    // start; showSidePanel() reveals it (e.g. when a run has a result for
    // it). One side panel at most.
    void setSidePanel(QWidget* panel, const QString& title);
    void showSidePanel();
    QAction* sidePanelAction() const { return m_sidePanelAction; }

    // Asks the user what to do with unsaved changes. Returns true if it is
    // fine to discard the current graph.
    bool maybeSave();

    // Install on the top-level window to be asked about unsaved changes when
    // the window is closed.
    bool eventFilter(QObject* watched, QEvent* event) override;

    void newGraph();
    void loadExampleGraph();
    bool openGraph();
    bool openGraphFile(const QString& path, bool showErrorDialog = true);
    bool saveGraph();
    bool saveGraphAs();

    void runGraph();
    void runSelectedNode();
    void runNode(const QString& nodeId);
    void clearResults();

signals:
    // Emitted when the selected node changes (empty id: nothing selected).
    void selectedNodeChanged(const QString& nodeId);
    // Emitted after "Clear Results" invalidated every cached result.
    void resultsCleared();

private:
    enum class LogLevel { Info, Success, Warning, Error };

    void createActions();
    void log(const QString& message, LogLevel level = LogLevel::Info);
    void reportExecution(const QString& title, const ng::ExecutionReport& report);
    bool saveToPath(const QString& path);
    void setFilePath(const QString& path);
    void updateTitle();
    void updateActionStates();
    void restoreLastSession();

    ng::NodeRegistry m_registry;
    ng::Graph* m_graph = nullptr;
    std::unique_ptr<ng::GraphExecutor> m_executor;

    NodeScene* m_scene = nullptr;
    NodeView* m_view = nullptr;
    NodePropertiesPanel* m_properties = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QTabWidget* m_bottomTabs = nullptr;
    QSplitter* m_horizontalSplitter = nullptr;
    QWidget* m_sidePanel = nullptr;
    QAction* m_sidePanelAction = nullptr;
    QLabel* m_fileLabel = nullptr;
    QToolBar* m_toolbar = nullptr;
    QMenu* m_examplesMenu = nullptr;
    QString m_filePath;

    QAction* m_runGraphAction = nullptr;
    QAction* m_runSelectedAction = nullptr;
};
