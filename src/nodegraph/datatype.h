#pragma once

#include <QList>
#include <QString>
#include <QVariant>

#include <optional>

namespace ng {

// Data that can travel along a wire between two pins.
//
// To add a new type (Image, Mask, Mesh, MHRParameters, ...):
//   1. add an enumerator here,
//   2. add a row to the type table in datatype.cpp (id, name, conversions),
//   3. give it a pin colour in nodeeditor/editorstyle.cpp.
// Values are carried as QVariant. Heavy payloads (images, meshes) should be
// wrapped in a cheap-to-copy handle, e.g. a std::shared_ptr<const T> declared
// with Q_DECLARE_METATYPE, so that caching outputs never deep-copies data.
enum class DataType
{
    Number,         // double
    Integer,        // qlonglong
    Boolean,        // bool
    String,         // QString

    // Payload types: domain objects the core only transports. The library
    // that defines the C++ type registers its QMetaType (see below).
    MHRParameters,  // mhr::IdentityParameters
    Mesh,           // human::HumanMeshPtr (any representation)
    Measurements,   // measure::MeasurementSet
    MeasurementComparison // measure::ComparisonResult
};

QList<DataType> allDataTypes();

// Stable identifier used in saved graphs, e.g. "number". Never rename.
QString dataTypeId(DataType type);

// Human-readable name for the UI, e.g. "Number".
QString dataTypeName(DataType type);

std::optional<DataType> dataTypeFromId(const QString& id);

// Whether a value produced by a `from` output may feed a `to` input.
// Identical types are always compatible; implicit conversions are listed
// explicitly (currently only Integer -> Number).
bool isConvertible(DataType from, DataType to);

// Converts `value` into the canonical QVariant representation of `type`.
// Returns an invalid QVariant when the value cannot be represented.
QVariant coerceValue(const QVariant& value, DataType type);

QVariant defaultValueFor(DataType type);

// True for types whose values are opaque domain objects (no editor, no
// conversion, not usable as node properties).
bool isPayloadType(DataType type);

// Declares which QMetaType a payload type carries, so values of the wrong
// C++ type are rejected at runtime. Called once by the owning library.
void registerPayloadMetaType(DataType type, QMetaType metaType);

// Short textual representation for display on nodes and in the log.
QString formatValue(const QVariant& value, DataType type);

} // namespace ng
