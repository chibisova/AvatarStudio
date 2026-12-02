#include "nodeeditor/nodepropertiespanel.h"

#include "nodeeditor/editorstyle.h"
#include "nodegraph/graph.h"
#include "nodegraph/noderegistry.h"

#include <QCheckBox>
#include <QEvent>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace {
constexpr int kMinimumWidth = 260;
}

NodePropertiesPanel::NodePropertiesPanel(ng::Graph* graph, const ng::NodeRegistry* registry,
                                         QWidget* parent)
    : QWidget(parent)
    , m_graph(graph)
    , m_registry(registry)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_stack = new QStackedWidget(this);
    layout->addWidget(m_stack);

    auto* empty = new QLabel(
        tr("<b>No node selected</b><br><br>"
           "Select a node to edit its properties.<br><br>"
           "Right-click the canvas to add nodes.<br>"
           "Drag from a pin to another pin to connect.<br>"
           "Alt-click a pin to disconnect it.<br>"
           "Delete / Backspace removes the selection."),
        m_stack);
    empty->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    empty->setWordWrap(true);
    empty->setMargin(12);
    m_stack->addWidget(empty);

    auto* scroll = new QScrollArea(m_stack);
    m_scroll = scroll;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    // Content always fits the width (see minimumSizeHint); only scroll down.
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_content = new QWidget(scroll);
    m_contentLayout = new QVBoxLayout(m_content);
    scroll->setWidget(m_content);
    m_stack->addWidget(scroll);

    connect(m_graph, &ng::Graph::nodeStateChanged, this, [this](const QString& id) {
        if (id == m_nodeId)
            refreshState();
    });
    connect(m_graph, &ng::Graph::nodePropertyChanged, this,
            [this](const QString& id, const QString& key) {
                if (id == m_nodeId) {
                    refreshPropertyValue(key);
                    refreshState();
                }
            });
    connect(m_graph, &ng::Graph::nodeRenamed, this, [this](const QString& id) {
        if (id == m_nodeId && m_nameEdit && !m_nameEdit->hasFocus())
            m_nameEdit->setText(m_graph->node(id)->displayName());
    });
    connect(m_graph, &ng::Graph::nodeRemoved, this, [this](const QString& id) {
        if (id == m_nodeId)
            setNode(QString());
    });
    connect(m_graph, &ng::Graph::connectionAdded, this, [this] { refreshState(); });
    connect(m_graph, &ng::Graph::connectionRemoved, this, [this] { refreshState(); });

    m_content->installEventFilter(this);
    setMinimumWidth(kMinimumWidth);
    rebuild();
}

bool NodePropertiesPanel::eventFilter(QObject* watched, QEvent* event)
{
    // The content's layout changed (rebuild, new result text...): its
    // minimum width may have changed too.
    if (watched == m_content && event->type() == QEvent::LayoutRequest)
        scheduleMinimumWidthUpdate();
    return QWidget::eventFilter(watched, event);
}

void NodePropertiesPanel::scheduleMinimumWidthUpdate()
{
    if (m_minimumWidthPending)
        return;
    m_minimumWidthPending = true;
    // After the content layout has been recalculated.
    QTimer::singleShot(0, this, &NodePropertiesPanel::updateMinimumWidth);
}

void NodePropertiesPanel::updateMinimumWidth()
{
    m_minimumWidthPending = false;
    int needed = kMinimumWidth;
    if (m_stack->currentWidget() == m_scroll) {
        needed = std::max(needed, m_content->minimumSizeHint().width()
                                      + m_scroll->verticalScrollBar()->sizeHint().width()
                                      + 2 * m_scroll->frameWidth());
    }
    // An explicit minimum (unlike a size hint) is enforced at once: Qt grows
    // the widget, and splitters/layouts cannot shrink it below this.
    if (needed != minimumWidth())
        setMinimumWidth(needed);
}

void NodePropertiesPanel::commitPendingEdits()
{
    if (!m_graph->node(m_nodeId))
        return;
    // Each commit is a no-op when the value did not change.
    if (m_nameEdit)
        m_graph->setNodeDisplayName(m_nodeId, m_nameEdit->text());
    for (auto it = m_editors.cbegin(); it != m_editors.cend(); ++it) {
        if (auto* spin = qobject_cast<QAbstractSpinBox*>(it.value()))
            spin->interpretText(); // emits valueChanged -> setNodeProperty
        else if (auto* edit = qobject_cast<QLineEdit*>(it.value()))
            m_graph->setNodeProperty(m_nodeId, it.key(), edit->text());
    }
}

void NodePropertiesPanel::setNode(const QString& nodeId)
{
    if (nodeId == m_nodeId)
        return;
    m_nodeId = nodeId;
    rebuild();
}

void NodePropertiesPanel::rebuild()
{
    // Throw away the previous node's widgets.
    m_editors.clear();
    m_nameEdit = nullptr;
    m_statusLabel = m_errorLabel = m_runsLabel = m_pinsLabel = m_resultLabel = nullptr;
    // Silence old editors first: losing focus while being destroyed would
    // otherwise emit editingFinished from a half-destroyed widget.
    for (QWidget* child : m_content->findChildren<QWidget*>())
        child->blockSignals(true);
    while (QLayoutItem* item = m_contentLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    const ng::Node* node = m_graph->node(m_nodeId);
    if (!node) {
        m_stack->setCurrentIndex(0);
        scheduleMinimumWidthUpdate();
        return;
    }
    m_stack->setCurrentIndex(1);

    // ---- Node --------------------------------------------------------------
    auto* nodeGroup = new QGroupBox(tr("Node"), m_content);
    auto* nodeForm = new QFormLayout(nodeGroup);
    nodeForm->setRowWrapPolicy(QFormLayout::WrapLongRows);

    m_nameEdit = new QLineEdit(node->displayName(), nodeGroup);
    // Lambdas capture the node id: an editor may emit editingFinished while it
    // is being destroyed, after m_nodeId already refers to another node.
    const QString nodeId = m_nodeId;
    QLineEdit* nameEdit = m_nameEdit;
    connect(nameEdit, &QLineEdit::editingFinished, this, [this, nodeId, nameEdit] {
        m_graph->setNodeDisplayName(nodeId, nameEdit->text());
    });
    nodeForm->addRow(tr("Name"), m_nameEdit);

    const ng::NodeTypeInfo* info = m_registry->find(node->typeId());
    auto* typeLabel = new QLabel(info ? QStringLiteral("%1 <span style='color:gray'>(%2)</span>")
                                            .arg(info->displayName, node->typeId())
                                      : node->typeId(),
                                 nodeGroup);
    typeLabel->setWordWrap(true);
    if (info)
        typeLabel->setToolTip(info->description);
    nodeForm->addRow(tr("Type"), typeLabel);

    auto* idLabel = new QLabel(node->id(), nodeGroup);
    idLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    idLabel->setStyleSheet(QStringLiteral("color: gray; font-size: 10px;"));
    idLabel->setWordWrap(true);
    nodeForm->addRow(tr("ID"), idLabel);
    m_contentLayout->addWidget(nodeGroup);

    // ---- Properties --------------------------------------------------------
    if (!node->propertyDescriptors().isEmpty()) {
        auto* propertiesGroup = new QGroupBox(tr("Properties"), m_content);
        auto* form = new QFormLayout(propertiesGroup);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        for (const ng::PropertyDescriptor& descriptor : node->propertyDescriptors()) {
            QWidget* editor = createEditor(descriptor);
            editor->setParent(propertiesGroup);
            editor->setToolTip(descriptor.toolTip);
            auto* label = new QLabel(descriptor.label, propertiesGroup);
            label->setWordWrap(true);
            label->setToolTip(descriptor.toolTip);
            form->addRow(label, editor);
            m_editors.insert(descriptor.key, editor);
        }
        auto* resetButton = new QPushButton(tr("Reset to Defaults"), propertiesGroup);
        resetButton->setToolTip(tr("Restore every property of this node to its default value."));
        connect(resetButton, &QPushButton::clicked, this,
                [this, nodeId] { m_graph->resetNodeProperties(nodeId); });
        form->addRow(resetButton);
        m_contentLayout->addWidget(propertiesGroup);
    }

    // ---- Execution ---------------------------------------------------------
    auto* executionGroup = new QGroupBox(tr("Execution"), m_content);
    auto* executionForm = new QFormLayout(executionGroup);
    executionForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_statusLabel = new QLabel(executionGroup);
    m_statusLabel->setWordWrap(true);
    executionForm->addRow(tr("Status"), m_statusLabel);
    m_runsLabel = new QLabel(executionGroup);
    executionForm->addRow(tr("Executions"), m_runsLabel);
    m_resultLabel = new QLabel(executionGroup);
    m_resultLabel->setWordWrap(true);
    m_resultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    executionForm->addRow(tr("Result"), m_resultLabel);
    m_errorLabel = new QLabel(executionGroup);
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_errorLabel->setStyleSheet(QStringLiteral("color: #eb4646;"));
    executionForm->addRow(m_errorLabel);

    auto* runButton = new QPushButton(tr("Run This Node"), executionGroup);
    runButton->setToolTip(tr("Execute this node and the upstream nodes it depends on."));
    connect(runButton, &QPushButton::clicked, this, [this, nodeId] { emit runNodeRequested(nodeId); });
    executionForm->addRow(runButton);
    m_contentLayout->addWidget(executionGroup);

    // ---- Pins --------------------------------------------------------------
    auto* pinsGroup = new QGroupBox(tr("Pins"), m_content);
    auto* pinsLayout = new QVBoxLayout(pinsGroup);
    m_pinsLabel = new QLabel(pinsGroup);
    m_pinsLabel->setWordWrap(true);
    m_pinsLabel->setTextFormat(Qt::RichText);
    pinsLayout->addWidget(m_pinsLabel);
    m_contentLayout->addWidget(pinsGroup);

    m_contentLayout->addStretch();
    refreshState();
    scheduleMinimumWidthUpdate();
}

QWidget* NodePropertiesPanel::createEditor(const ng::PropertyDescriptor& descriptor)
{
    const QString key = descriptor.key;
    const QString nodeId = m_nodeId;
    const QVariant value = m_graph->node(nodeId)->property(key);

    switch (descriptor.type) {
    case ng::DataType::Number: {
        auto* spin = new QDoubleSpinBox();
        spin->setDecimals(descriptor.decimals);
        spin->setRange(descriptor.minimum, descriptor.maximum);
        spin->setValue(value.toDouble());
        // Commit on Enter / focus loss / arrows, not on every keystroke, so
        // typing "125" does not invalidate the graph three times.
        spin->setKeyboardTracking(false);
        connect(spin, &QDoubleSpinBox::valueChanged, this,
                [this, nodeId, key](double v) { m_graph->setNodeProperty(nodeId, key, v); });
        return spin;
    }
    case ng::DataType::Integer: {
        auto* spin = new QSpinBox();
        spin->setRange(int(std::max<double>(descriptor.minimum, std::numeric_limits<int>::min())),
                       int(std::min<double>(descriptor.maximum, std::numeric_limits<int>::max())));
        spin->setValue(int(value.toLongLong()));
        spin->setKeyboardTracking(false);
        connect(spin, &QSpinBox::valueChanged, this,
                [this, nodeId, key](int v) { m_graph->setNodeProperty(nodeId, key, qlonglong(v)); });
        return spin;
    }
    case ng::DataType::Boolean: {
        auto* check = new QCheckBox();
        check->setChecked(value.toBool());
        connect(check, &QCheckBox::toggled, this,
                [this, nodeId, key](bool v) { m_graph->setNodeProperty(nodeId, key, v); });
        return check;
    }
    case ng::DataType::String: {
        auto* edit = new QLineEdit(value.toString());
        connect(edit, &QLineEdit::editingFinished, this, [this, nodeId, key, edit] {
            m_graph->setNodeProperty(nodeId, key, edit->text());
        });
        return edit;
    }
    case ng::DataType::MHRParameters:
    case ng::DataType::Mesh:
    case ng::DataType::Measurements:
    case ng::DataType::MeasurementComparison:
        break; // payload types are never properties
    }
    return new QLabel(tr("Unsupported type"));
}

void NodePropertiesPanel::refreshPropertyValue(const QString& key)
{
    QWidget* editor = m_editors.value(key);
    const ng::Node* node = m_graph->node(m_nodeId);
    if (!editor || !node)
        return;

    const QVariant value = node->property(key);
    const QSignalBlocker blocker(editor);
    if (auto* spin = qobject_cast<QDoubleSpinBox*>(editor))
        spin->setValue(value.toDouble());
    else if (auto* spin = qobject_cast<QSpinBox*>(editor))
        spin->setValue(int(value.toLongLong()));
    else if (auto* check = qobject_cast<QCheckBox*>(editor))
        check->setChecked(value.toBool());
    else if (auto* edit = qobject_cast<QLineEdit*>(editor); edit && !edit->hasFocus())
        edit->setText(value.toString());
}

void NodePropertiesPanel::refreshState()
{
    const ng::Node* node = m_graph->node(m_nodeId);
    if (!node || !m_statusLabel)
        return;

    QString status = ng::nodeStatusName(node->status());
    if (node->status() == ng::NodeStatus::Success && node->lastResultFromCache())
        status += tr(" (cached result reused)");
    m_statusLabel->setText(QStringLiteral("<b style='color:%1'>%2</b>")
                               .arg(EditorStyle::statusColor(node->status()).name(), status));
    m_runsLabel->setText(QString::number(node->executionCount()));

    m_errorLabel->setText(node->errorMessage());
    m_errorLabel->setVisible(!node->errorMessage().isEmpty());

    // Result: summary plus each output value.
    if (node->hasValidCache()) {
        QStringList lines;
        if (!node->resultSummary().isEmpty())
            lines << QStringLiteral("<b>%1</b>").arg(node->resultSummary().toHtmlEscaped());
        for (const ng::Pin& pin : node->outputs()) {
            lines << QStringLiteral("%1: %2").arg(
                pin.name.toHtmlEscaped(),
                ng::formatValue(node->cachedOutputs().value(pin.id), pin.type).toHtmlEscaped());
        }
        m_resultLabel->setText(lines.join(QStringLiteral("<br>")));
    } else {
        m_resultLabel->setText(QStringLiteral("<span style='color:gray'>%1</span>")
                                   .arg(tr("No valid result — run the node.")));
    }

    // Pins: direction, type and where the data comes from.
    QStringList rows;
    auto describe = [&](const ng::Pin& pin) {
        const QString color = EditorStyle::pinColor(pin.type).name();
        QString source;
        if (pin.direction == ng::PinDirection::Input) {
            if (const ng::Connection* c = m_graph->connectionToInput({ node->id(), pin.id })) {
                const ng::Node* from = m_graph->node(c->from.nodeId);
                const ng::Pin* fromPin = from ? from->findPin(c->from.pinId) : nullptr;
                source = tr("← %1.%2").arg(from ? from->displayName() : QStringLiteral("?"),
                                           fromPin ? fromPin->name : c->from.pinId);
            } else if (!pin.fallbackProperty.isEmpty()) {
                source = tr("uses property “%1”").arg(pin.fallbackProperty);
            } else {
                source = QStringLiteral("<span style='color:#e6a03c'>%1</span>")
                             .arg(tr("not connected (required)"));
            }
        } else {
            int count = 0;
            for (const ng::Connection& c : m_graph->connections()) {
                if (c.from == ng::PinRef{ node->id(), pin.id })
                    ++count;
            }
            source = tr("→ %n connection(s)", nullptr, count);
        }
        rows << QStringLiteral("<span style='color:%1'>●</span> <b>%2</b> "
                               "<span style='color:gray'>%3 %4</span><br>&nbsp;&nbsp;&nbsp;%5")
                    .arg(color, pin.name.toHtmlEscaped(),
                         pin.direction == ng::PinDirection::Input ? tr("input") : tr("output"),
                         ng::dataTypeName(pin.type), source);
    };
    for (const ng::Pin& pin : node->inputs())
        describe(pin);
    for (const ng::Pin& pin : node->outputs())
        describe(pin);
    m_pinsLabel->setText(rows.join(QStringLiteral("<br>")));
    scheduleMinimumWidthUpdate(); // results can change the width the content needs
}
