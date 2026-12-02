#include "measure/measurementnodes.h"

#include "measure/measurements.h"
#include "nodegraph/noderegistry.h"

#include <cmath>

namespace measure {

namespace {
QString unknownUnitError(const QString& unit)
{
    return QStringLiteral("Unknown unit '%1'. Supported: %2.")
        .arg(unit, knownUnits().join(QStringLiteral(", ")));
}
} // namespace

void registerMeasurementDataTypes()
{
    ng::registerPayloadMetaType(ng::DataType::Measurements, QMetaType::fromType<MeasurementSet>());
    ng::registerPayloadMetaType(ng::DataType::MeasurementComparison,
                                QMetaType::fromType<ComparisonResult>());
}

// ---- Target ----------------------------------------------------------------

TargetMeasurementsNode::TargetMeasurementsNode()
    : ng::Node(NodeTypes::Target, QStringLiteral("Target Measurements"))
{
    ng::PropertyDescriptor unit;
    unit.key = QStringLiteral("unit");
    unit.label = QStringLiteral("Unit");
    unit.type = ng::DataType::String;
    unit.defaultValue = QStringLiteral("cm");
    unit.toolTip = QStringLiteral("Unit of all values below: %1").arg(knownUnits().join(", "));
    addProperty(unit);

    for (const MeasurementInfo& info : standardMeasurements()) {
        ng::PropertyDescriptor use;
        use.key = useKey(info.key);
        use.label = QStringLiteral("Use %1").arg(info.key);
        use.type = ng::DataType::Boolean;
        use.defaultValue = false;
        use.toolTip = QStringLiteral("Include %1 in the output.").arg(info.label);
        addProperty(use);

        ng::PropertyDescriptor value;
        value.key = info.key;
        value.label = info.label;
        value.type = ng::DataType::Number;
        value.defaultValue = 0.0;
        value.minimum = 0.0;
        value.maximum = 100000.0;
        value.decimals = 2;
        addProperty(value);
    }

    addOutput(QStringLiteral("measurements"), QStringLiteral("Measurements"),
              ng::DataType::Measurements);
}

bool TargetMeasurementsNode::execute(ng::ExecutionContext& context, QString& error)
{
    const QString unit = property(QStringLiteral("unit")).toString().trimmed();
    if (!isKnownUnit(unit)) {
        error = unknownUnitError(unit);
        return false;
    }

    MeasurementSet set;
    QStringList parts;
    for (const MeasurementInfo& info : standardMeasurements()) {
        if (!property(useKey(info.key)).toBool())
            continue;
        const double value = property(info.key).toDouble();
        set.set({ info.key, info.label, value, unit, QString() });
        parts << QStringLiteral("%1 %2").arg(info.key).arg(value, 0, 'f', 1);
    }

    context.outputs.insert(QStringLiteral("measurements"), QVariant::fromValue(set));
    context.summary = parts.isEmpty() ? QStringLiteral("No measurements enabled")
                                      : parts.join(QStringLiteral(", ")) + QLatin1Char(' ') + unit;
    return true;
}

// ---- Comparison ------------------------------------------------------------

ComparisonNode::ComparisonNode()
    : ng::Node(NodeTypes::Compare, QStringLiteral("Measurement Comparison"))
{
    ng::PropertyDescriptor unit;
    unit.key = QStringLiteral("unit");
    unit.label = QStringLiteral("Report unit");
    unit.type = ng::DataType::String;
    unit.defaultValue = QStringLiteral("cm");
    unit.toolTip = QStringLiteral("Unit for errors and MAE: %1").arg(knownUnits().join(", "));
    addProperty(unit);

    addInput(QStringLiteral("target"), QStringLiteral("Target"), ng::DataType::Measurements);
    addInput(QStringLiteral("predicted"), QStringLiteral("Predicted"), ng::DataType::Measurements);

    addOutput(QStringLiteral("absolute_error"), QStringLiteral("Absolute Error"),
              ng::DataType::Measurements);
    addOutput(QStringLiteral("relative_error"), QStringLiteral("Relative Error %"),
              ng::DataType::Measurements);
    addOutput(QStringLiteral("mae"), QStringLiteral("MAE"), ng::DataType::Number);
    addOutput(QStringLiteral("comparison"), QStringLiteral("Comparison"),
              ng::DataType::MeasurementComparison);
}

bool ComparisonNode::execute(ng::ExecutionContext& context, QString& error)
{
    const QString unit = property(QStringLiteral("unit")).toString().trimmed();
    if (!isKnownUnit(unit)) {
        error = unknownUnitError(unit);
        return false;
    }

    const auto target = context.inputs.value(QStringLiteral("target")).value<MeasurementSet>();
    const auto predicted =
        context.inputs.value(QStringLiteral("predicted")).value<MeasurementSet>();
    const ComparisonResult result = compareMeasurements(target, predicted, unit);

    if (result.comparedCount == 0) {
        QStringList reasons;
        for (const ComparisonRow& row : result.rows)
            reasons << QStringLiteral("%1: %2").arg(row.key, rowStatusName(row.status));
        error = QStringLiteral("No measurement could be compared")
                + (reasons.isEmpty() ? QStringLiteral(" (both inputs are empty).")
                                     : QStringLiteral(" (") + reasons.join("; ") + ").");
        return false;
    }

    // Per-measurement errors. Rows that were not compared stay in the sets
    // with an error, so downstream nodes see them as explicitly missing.
    MeasurementSet absolute;
    MeasurementSet relative;
    for (const ComparisonRow& row : result.rows) {
        Measurement a{ row.key, row.label, row.absoluteError, unit, QString() };
        Measurement r{ row.key, row.label, row.relativeErrorPercent, QStringLiteral("%"), QString() };
        if (row.status != RowStatus::Compared) {
            a.value = r.value = 0.0;
            a.error = r.error = rowStatusName(row.status) + QStringLiteral(": ") + row.note;
        } else if (!std::isfinite(row.relativeErrorPercent)) {
            r.value = 0.0;
            r.error = row.note;
        }
        absolute.set(a);
        relative.set(r);
    }

    context.outputs.insert(QStringLiteral("absolute_error"), QVariant::fromValue(absolute));
    context.outputs.insert(QStringLiteral("relative_error"), QVariant::fromValue(relative));
    context.outputs.insert(QStringLiteral("mae"), result.meanAbsoluteError);
    context.outputs.insert(QStringLiteral("comparison"), QVariant::fromValue(result));

    context.summary = QStringLiteral("MAE %1 %2 (%3 of %4 compared)")
                          .arg(result.meanAbsoluteError, 0, 'f', 3)
                          .arg(unit)
                          .arg(result.comparedCount)
                          .arg(result.rows.size());
    return true;
}

// ---- Registration ----------------------------------------------------------

void registerMeasurementNodes(ng::NodeRegistry& registry)
{
    registerMeasurementDataTypes();
    const QString category = QStringLiteral("Measurement");
    registry.registerType<TargetMeasurementsNode>(
        category, QStringLiteral("Hand-entered target measurements (e.g. tape measurements)."));
    registry.registerType<ComparisonNode>(
        category, QStringLiteral("Absolute / relative error and MAE between two measurement sets."));
}

} // namespace measure
