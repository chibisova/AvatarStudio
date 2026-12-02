#include "measure/measurements.h"

#include <cmath>
#include <limits>

namespace measure {

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

std::optional<double> unitInCentimetres(const QString& unit)
{
    if (unit == QLatin1String("mm"))
        return 0.1;
    if (unit == QLatin1String("cm"))
        return 1.0;
    if (unit == QLatin1String("m"))
        return 100.0;
    if (unit == QLatin1String("in"))
        return 2.54;
    return std::nullopt;
}

bool sameOrBothNaN(double a, double b)
{
    return a == b || (std::isnan(a) && std::isnan(b));
}
} // namespace

bool Measurement::isValid() const
{
    return error.isEmpty() && std::isfinite(value);
}

bool Measurement::operator==(const Measurement& other) const
{
    return key == other.key && label == other.label && sameOrBothNaN(value, other.value)
        && unit == other.unit && error == other.error;
}

const Measurement* MeasurementSet::find(const QString& key) const
{
    for (const Measurement& m : m_items) {
        if (m.key == key)
            return &m;
    }
    return nullptr;
}

void MeasurementSet::set(const Measurement& measurement)
{
    for (Measurement& m : m_items) {
        if (m.key == measurement.key) {
            m = measurement;
            return;
        }
    }
    m_items.append(measurement);
}

const QList<MeasurementInfo>& standardMeasurements()
{
    static const QList<MeasurementInfo> list = {
        { QStringLiteral("waist"), QStringLiteral("Waist circumference"), QStringLiteral("cm") },
        { QStringLiteral("bust"), QStringLiteral("Bust circumference"), QStringLiteral("cm") },
        { QStringLiteral("hip"), QStringLiteral("Hip circumference"), QStringLiteral("cm") },
    };
    return list;
}

const MeasurementInfo* findStandardMeasurement(const QString& key)
{
    for (const MeasurementInfo& info : standardMeasurements()) {
        if (info.key == key)
            return &info;
    }
    return nullptr;
}

QStringList knownUnits()
{
    return { QStringLiteral("mm"), QStringLiteral("cm"), QStringLiteral("m"), QStringLiteral("in") };
}

bool isKnownUnit(const QString& unit)
{
    return unitInCentimetres(unit).has_value();
}

std::optional<double> convertUnit(double value, const QString& from, const QString& to)
{
    const auto fromScale = unitInCentimetres(from);
    const auto toScale = unitInCentimetres(to);
    if (!fromScale || !toScale)
        return std::nullopt;
    if (from == to)
        return value;
    return value * *fromScale / *toScale;
}

QString rowStatusName(RowStatus status)
{
    switch (status) {
    case RowStatus::Compared:          return QStringLiteral("Compared");
    case RowStatus::MissingTarget:     return QStringLiteral("Missing target");
    case RowStatus::MissingPrediction: return QStringLiteral("Missing prediction");
    case RowStatus::PredictionFailed:  return QStringLiteral("Prediction failed");
    case RowStatus::UnitMismatch:      return QStringLiteral("Unit mismatch");
    }
    return QString();
}

ComparisonRow::ComparisonRow()
    : targetValue(kNaN)
    , predictedValue(kNaN)
    , target(kNaN)
    , predicted(kNaN)
    , absoluteError(kNaN)
    , relativeErrorPercent(kNaN)
{
}

ComparisonResult::ComparisonResult()
    : meanAbsoluteError(kNaN)
    , meanRelativeErrorPercent(kNaN)
{
}

bool ComparisonResult::hasMeanAbsoluteError() const
{
    return std::isfinite(meanAbsoluteError);
}

QString ComparisonResult::toTsv() const
{
    auto number = [](double v) {
        return std::isfinite(v) ? QString::number(v, 'f', 4) : QString();
    };
    QStringList lines;
    lines << QStringLiteral("measurement\ttarget (%1)\tpredicted (%1)\tabsolute error (%1)\t"
                            "relative error (%)\tstatus\tnote")
                 .arg(unit);
    for (const ComparisonRow& row : rows) {
        lines << QStringList{ row.key, number(row.target), number(row.predicted),
                              number(row.absoluteError), number(row.relativeErrorPercent),
                              rowStatusName(row.status), row.note }
                     .join(QLatin1Char('\t'));
    }
    lines << QStringLiteral("MAE\t\t\t%1\t%2\t%3 of %4 compared\t")
                 .arg(number(meanAbsoluteError), number(meanRelativeErrorPercent))
                 .arg(comparedCount)
                 .arg(rows.size());
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

ComparisonResult compareMeasurements(const MeasurementSet& target,
                                     const MeasurementSet& predicted, const QString& unit)
{
    ComparisonResult result;
    result.unit = unit;

    QStringList keys;
    for (const Measurement& m : target.items())
        keys << m.key;
    for (const Measurement& m : predicted.items()) {
        if (!keys.contains(m.key))
            keys << m.key;
    }

    double absoluteSum = 0.0;
    double relativeSum = 0.0;
    int relativeCount = 0;

    for (const QString& key : keys) {
        const Measurement* t = target.find(key);
        const Measurement* p = predicted.find(key);

        ComparisonRow row;
        row.key = key;
        row.label = t && !t->label.isEmpty() ? t->label : (p ? p->label : key);
        if (t) {
            row.targetValue = t->value;
            row.targetUnit = t->unit;
        }
        if (p) {
            row.predictedValue = p->value;
            row.predictedUnit = p->unit;
        }

        if (!t || !t->isValid()) {
            row.status = RowStatus::MissingTarget;
            row.note = t ? t->error : QStringLiteral("No target value.");
        } else if (!p) {
            row.status = RowStatus::MissingPrediction;
            row.note = QStringLiteral("Not predicted.");
        } else if (!p->isValid()) {
            row.status = RowStatus::PredictionFailed;
            row.note = p->error.isEmpty() ? QStringLiteral("No value.") : p->error;
        } else {
            const auto targetValue = convertUnit(t->value, t->unit, unit);
            const auto predictedValue = convertUnit(p->value, p->unit, unit);
            if (!targetValue || !predictedValue) {
                row.status = RowStatus::UnitMismatch;
                row.note = QStringLiteral("Cannot compare target '%1' and prediction '%2' in '%3'.")
                               .arg(t->unit, p->unit, unit);
            } else {
                row.status = RowStatus::Compared;
                row.target = *targetValue;
                row.predicted = *predictedValue;
                row.absoluteError = std::abs(row.predicted - row.target);
                if (row.target != 0.0) {
                    row.relativeErrorPercent = 100.0 * row.absoluteError / std::abs(row.target);
                    relativeSum += row.relativeErrorPercent;
                    ++relativeCount;
                } else {
                    row.note = QStringLiteral("Relative error undefined: target is 0.");
                }
                QStringList converted;
                if (t->unit != unit)
                    converted << QStringLiteral("target %1→%2").arg(t->unit, unit);
                if (p->unit != unit)
                    converted << QStringLiteral("prediction %1→%2").arg(p->unit, unit);
                if (!converted.isEmpty())
                    row.note = (row.note.isEmpty() ? QString() : row.note + QLatin1Char(' '))
                               + QStringLiteral("Converted ") + converted.join(QStringLiteral(", "))
                               + QLatin1Char('.');
                absoluteSum += row.absoluteError;
                ++result.comparedCount;
            }
        }
        result.rows.append(row);
    }

    if (result.comparedCount > 0)
        result.meanAbsoluteError = absoluteSum / result.comparedCount;
    if (relativeCount > 0)
        result.meanRelativeErrorPercent = relativeSum / relativeCount;
    return result;
}

} // namespace measure
