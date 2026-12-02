#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

#include <optional>

namespace measure {

// One named measurement. A measurement that could not be taken keeps its key
// and carries an error instead of a value, so "missing" is always explicit.
struct Measurement
{
    QString key;    // stable identifier, e.g. "waist"
    QString label;  // display name, e.g. "Waist circumference"
    double value = 0.0;
    QString unit;   // e.g. "cm"
    QString error;  // non-empty when the measurement failed

    bool isValid() const;
    bool operator==(const Measurement& other) const;
};

// Ordered collection of measurements, at most one per key.
// Small (a handful of entries), so carried by value on graph wires.
class MeasurementSet
{
public:
    const QList<Measurement>& items() const { return m_items; }
    bool isEmpty() const { return m_items.isEmpty(); }
    int size() const { return int(m_items.size()); }

    const Measurement* find(const QString& key) const;
    // Adds `measurement`, replacing any entry with the same key.
    void set(const Measurement& measurement);

    bool operator==(const MeasurementSet& other) const { return m_items == other.m_items; }

private:
    QList<Measurement> m_items;
};

// Measurements the application knows by name. Extend this list (and the
// definitions file for the mesh measurement) to add measurements.
struct MeasurementInfo
{
    QString key;
    QString label;
    QString unit;
};
const QList<MeasurementInfo>& standardMeasurements();
const MeasurementInfo* findStandardMeasurement(const QString& key);

// ---- Units -----------------------------------------------------------------
// Only lengths are supported: mm, cm, m, in. Anything else is unknown and
// never converted implicitly.
QStringList knownUnits();
bool isKnownUnit(const QString& unit);
// Converts between known length units; nullopt if either unit is unknown.
std::optional<double> convertUnit(double value, const QString& from, const QString& to);

// ---- Comparison ------------------------------------------------------------

enum class RowStatus
{
    Compared,          // both values present and in compatible units
    MissingTarget,     // no (valid) target for this key
    MissingPrediction, // no predicted value for this key
    PredictionFailed,  // prediction present but carries an error
    UnitMismatch       // units cannot be converted into the report unit
};
QString rowStatusName(RowStatus status);

struct ComparisonRow
{
    QString key;
    QString label;
    RowStatus status = RowStatus::Compared;
    QString note;              // why a row was not compared, or what was converted

    // Original values and units as received (NaN when absent).
    double targetValue;
    QString targetUnit;
    double predictedValue;
    QString predictedUnit;

    // In the report unit; only meaningful when status == Compared.
    double target;
    double predicted;
    double absoluteError;
    double relativeErrorPercent; // NaN when the target is 0

    ComparisonRow();
};

struct ComparisonResult
{
    QString unit;                    // report unit for target/predicted/errors
    QList<ComparisonRow> rows;
    int comparedCount = 0;
    double meanAbsoluteError;        // NaN when nothing was compared
    double meanRelativeErrorPercent; // NaN when no row has a relative error

    ComparisonResult();
    bool hasMeanAbsoluteError() const;
    // Tab-separated table with a header line, for copying into a spreadsheet.
    QString toTsv() const;
};

// Compares `predicted` against `target`. Rows follow the target order, then
// predicted-only keys. Values are converted into `unit`; rows that cannot be
// compared are kept with an explicit status and excluded from the means.
ComparisonResult compareMeasurements(const MeasurementSet& target,
                                     const MeasurementSet& predicted, const QString& unit);

} // namespace measure

Q_DECLARE_METATYPE(measure::MeasurementSet)
Q_DECLARE_METATYPE(measure::ComparisonResult)
