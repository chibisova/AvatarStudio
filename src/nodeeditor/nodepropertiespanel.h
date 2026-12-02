#pragma once

#include <QHash>
#include <QWidget>

namespace ng {
class Graph;
class NodeRegistry;
struct PropertyDescriptor;
} // namespace ng

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

// Inspector for the selected node: name, type, execution state, editable
// properties, pin connection state and the last result. Edits go straight to
// the graph, which invalidates cached results as needed.
class NodePropertiesPanel : public QWidget
{
    Q_OBJECT

public:
    NodePropertiesPanel(ng::Graph* graph, const ng::NodeRegistry* registry,
                        QWidget* parent = nullptr);

    void setNode(const QString& nodeId);
    const QString& nodeId() const { return m_nodeId; }

    // Applies values typed into an editor but not yet committed (no Enter,
    // focus still in the field). Call before running, so a run never uses
    // the previous value.
    void commitPendingEdits();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void runNodeRequested(const QString& nodeId);

private:
    void rebuild();
    void refreshState();
    void refreshPropertyValue(const QString& key);
    // Keeps the panel at least as wide as its content needs, so a splitter
    // or a small window never cuts it off sideways (it only scrolls down).
    void scheduleMinimumWidthUpdate();
    void updateMinimumWidth();
    QWidget* createEditor(const ng::PropertyDescriptor& descriptor);

    ng::Graph* m_graph;
    const ng::NodeRegistry* m_registry;
    QString m_nodeId;

    QStackedWidget* m_stack = nullptr;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_content = nullptr;      // rebuilt for each node
    QVBoxLayout* m_contentLayout = nullptr;

    QLineEdit* m_nameEdit = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_errorLabel = nullptr;
    QLabel* m_runsLabel = nullptr;
    QLabel* m_pinsLabel = nullptr;
    QLabel* m_resultLabel = nullptr;
    QHash<QString, QWidget*> m_editors;
    bool m_minimumWidthPending = false;
};
