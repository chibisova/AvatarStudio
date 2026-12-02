#pragma once

#include "nodegraph/node.h"

namespace ng {

class NodeRegistry;

// Built-in node type ids. Stored in saved graphs: never change them.
namespace NodeTypes {
inline const QString NumberInput = QStringLiteral("input.number");
inline const QString IntegerInput = QStringLiteral("input.integer");
inline const QString BooleanInput = QStringLiteral("input.boolean");
inline const QString TextInput = QStringLiteral("input.text");
inline const QString Multiply = QStringLiteral("math.multiply");
inline const QString Output = QStringLiteral("output.display");
} // namespace NodeTypes

// Emits a constant, user-editable value of one data type.
// Number Input is this node with DataType::Number; the other variants exist
// to exercise the type system (e.g. Text cannot feed a Number input).
class ConstantNode : public Node
{
public:
    ConstantNode(const QString& typeId, const QString& displayName, DataType type,
                 const QVariant& defaultValue);

    bool execute(ExecutionContext& context, QString& error) override;

private:
    DataType m_type;
};

class NumberInputNode : public ConstantNode
{
public:
    NumberInputNode();
};

class IntegerInputNode : public ConstantNode
{
public:
    IntegerInputNode();
};

class BooleanInputNode : public ConstantNode
{
public:
    BooleanInputNode();
};

class TextInputNode : public ConstantNode
{
public:
    TextInputNode();
};

// result = A * B. Each input falls back to an editable property when it is
// not connected, so "Number Input -> Multiply (B = 2)" needs one wire only.
class MultiplyNode : public Node
{
public:
    MultiplyNode();

    bool execute(ExecutionContext& context, QString& error) override;
};

// Terminal node that displays the Number it receives.
class OutputNode : public Node
{
public:
    OutputNode();

    bool execute(ExecutionContext& context, QString& error) override;
};

void registerBasicNodes(NodeRegistry& registry);

} // namespace ng
