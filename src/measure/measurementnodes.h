#pragma once

#include "nodegraph/node.h"

namespace ng {
class NodeRegistry;
}

namespace measure {

namespace NodeTypes {
inline const QString Target = QStringLiteral("measure.target");
inline const QString Compare = QStringLiteral("measure.compare");
} // namespace NodeTypes

// Hand-entered measurements (e.g. tape measurements of a subject).
// One value + "use" flag per standard measurement; unused ones are left out
// of the output so the comparison reports them as missing.
class TargetMeasurementsNode : public ng::Node
{
public:
    TargetMeasurementsNode();
    bool execute(ng::ExecutionContext& context, QString& error) override;

    static QString useKey(const QString& key) { return QStringLiteral("use_") + key; }
};

// Compares predicted against target measurements in a chosen unit.
// Outputs per-measurement absolute and relative errors (as Measurements),
// the MAE, and the full comparison table for the results panel.
class ComparisonNode : public ng::Node
{
public:
    ComparisonNode();
    bool execute(ng::ExecutionContext& context, QString& error) override;
};

// Registers the measurement data types (once) and the nodes above.
void registerMeasurementDataTypes();
void registerMeasurementNodes(ng::NodeRegistry& registry);

} // namespace measure
