#include "nodegraph/basicnodes.h"

#include "nodegraph/noderegistry.h"

#include <cmath>

namespace ng {

// ---- Constant inputs -------------------------------------------------------

ConstantNode::ConstantNode(const QString& typeId, const QString& displayName, DataType type,
                           const QVariant& defaultValue)
    : Node(typeId, displayName)
    , m_type(type)
{
    PropertyDescriptor value;
    value.key = QStringLiteral("value");
    value.label = QStringLiteral("Value");
    value.type = type;
    value.defaultValue = defaultValue;
    addProperty(value);

    addOutput(QStringLiteral("value"), QStringLiteral("Value"), type);
}

bool ConstantNode::execute(ExecutionContext& context, QString& error)
{
    Q_UNUSED(error);
    const QVariant value = property(QStringLiteral("value"));
    context.outputs.insert(QStringLiteral("value"), value);
    context.summary = formatValue(value, m_type);
    return true;
}

NumberInputNode::NumberInputNode()
    : ConstantNode(NodeTypes::NumberInput, QStringLiteral("Number Input"), DataType::Number, 0.0)
{
}

IntegerInputNode::IntegerInputNode()
    : ConstantNode(NodeTypes::IntegerInput, QStringLiteral("Integer Input"), DataType::Integer,
                   qlonglong(0))
{
}

BooleanInputNode::BooleanInputNode()
    : ConstantNode(NodeTypes::BooleanInput, QStringLiteral("Boolean Input"), DataType::Boolean,
                   false)
{
}

TextInputNode::TextInputNode()
    : ConstantNode(NodeTypes::TextInput, QStringLiteral("Text Input"), DataType::String,
                   QString())
{
}

// ---- Multiply --------------------------------------------------------------

MultiplyNode::MultiplyNode()
    : Node(NodeTypes::Multiply, QStringLiteral("Multiply"))
{
    PropertyDescriptor a;
    a.key = QStringLiteral("a");
    a.label = QStringLiteral("A");
    a.type = DataType::Number;
    a.defaultValue = 1.0;
    a.toolTip = QStringLiteral("Used when input A is not connected.");
    addProperty(a);

    PropertyDescriptor b = a;
    b.key = QStringLiteral("b");
    b.label = QStringLiteral("B");
    b.toolTip = QStringLiteral("Used when input B is not connected.");
    addProperty(b);

    addInput(QStringLiteral("a"), QStringLiteral("A"), DataType::Number, QStringLiteral("a"));
    addInput(QStringLiteral("b"), QStringLiteral("B"), DataType::Number, QStringLiteral("b"));
    addOutput(QStringLiteral("result"), QStringLiteral("Result"), DataType::Number);
}

bool MultiplyNode::execute(ExecutionContext& context, QString& error)
{
    const double a = context.inputs.value(QStringLiteral("a")).toDouble();
    const double b = context.inputs.value(QStringLiteral("b")).toDouble();
    const double result = a * b;

    if (!std::isfinite(result)) {
        error = QStringLiteral("Result is not a finite number (%1 × %2).")
                    .arg(formatValue(a, DataType::Number), formatValue(b, DataType::Number));
        return false;
    }

    context.outputs.insert(QStringLiteral("result"), result);
    context.summary = QStringLiteral("%1 × %2 = %3")
                          .arg(formatValue(a, DataType::Number), formatValue(b, DataType::Number),
                               formatValue(result, DataType::Number));
    return true;
}

// ---- Output ----------------------------------------------------------------

OutputNode::OutputNode()
    : Node(NodeTypes::Output, QStringLiteral("Output"))
{
    addInput(QStringLiteral("value"), QStringLiteral("Value"), DataType::Number);
}

bool OutputNode::execute(ExecutionContext& context, QString& error)
{
    Q_UNUSED(error);
    context.summary = formatValue(context.inputs.value(QStringLiteral("value")), DataType::Number);
    return true;
}

// ---- Registration ----------------------------------------------------------

void registerBasicNodes(NodeRegistry& registry)
{
    const QString inputs = QStringLiteral("Inputs");
    registry.registerType<NumberInputNode>(inputs, QStringLiteral("A constant number."));
    registry.registerType<IntegerInputNode>(inputs, QStringLiteral("A constant integer."));
    registry.registerType<BooleanInputNode>(inputs, QStringLiteral("A constant true/false value."));
    registry.registerType<TextInputNode>(inputs, QStringLiteral("A constant text value."));

    registry.registerType<MultiplyNode>(QStringLiteral("Math"),
                                        QStringLiteral("Multiplies two numbers."));

    registry.registerType<OutputNode>(QStringLiteral("Outputs"),
                                      QStringLiteral("Displays the number it receives."));
}

} // namespace ng
