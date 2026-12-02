#include "nodegraph/datatype.h"

#include <QHash>

#include <cmath>

namespace ng {

namespace {

struct DataTypeInfo
{
    DataType type;
    const char* id;
    const char* name;
};

// Single source of truth for type identifiers. Order defines allDataTypes().
const DataTypeInfo kTypeTable[] = {
    { DataType::Number,  "number",  "Number"  },
    { DataType::Integer, "integer", "Integer" },
    { DataType::Boolean, "boolean", "Boolean" },
    { DataType::String,  "string",  "String"  },
    { DataType::MHRParameters, "mhr_parameters", "MHR Parameters" },
    { DataType::Mesh,    "mesh",    "Mesh"    },
    { DataType::Measurements, "measurements", "Measurements" },
    { DataType::MeasurementComparison, "measurement_comparison", "Measurement Comparison" },
};

QHash<int, QMetaType>& payloadMetaTypes()
{
    static QHash<int, QMetaType> registry;
    return registry;
}

const DataTypeInfo* findInfo(DataType type)
{
    for (const auto& info : kTypeTable) {
        if (info.type == type)
            return &info;
    }
    return nullptr;
}

} // namespace

QList<DataType> allDataTypes()
{
    QList<DataType> result;
    for (const auto& info : kTypeTable)
        result.append(info.type);
    return result;
}

QString dataTypeId(DataType type)
{
    const auto* info = findInfo(type);
    return info ? QString::fromLatin1(info->id) : QString();
}

QString dataTypeName(DataType type)
{
    const auto* info = findInfo(type);
    return info ? QString::fromLatin1(info->name) : QStringLiteral("Unknown");
}

std::optional<DataType> dataTypeFromId(const QString& id)
{
    for (const auto& info : kTypeTable) {
        if (id == QLatin1String(info.id))
            return info.type;
    }
    return std::nullopt;
}

bool isConvertible(DataType from, DataType to)
{
    if (from == to)
        return true;

    // Widening integer -> floating point is lossless for practical values.
    if (from == DataType::Integer && to == DataType::Number)
        return true;

    return false;
}

QVariant coerceValue(const QVariant& value, DataType type)
{
    if (!value.isValid())
        return {};

    bool ok = false;

    switch (type) {
    case DataType::Number: {
        const double number = value.toDouble(&ok);
        if (!ok || !std::isfinite(number))
            return {};
        return QVariant(number);
    }
    case DataType::Integer: {
        // Accept whole-valued doubles (JSON stores every number as double),
        // reject fractional values instead of silently truncating them.
        if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Float) {
            const double number = value.toDouble();
            if (!std::isfinite(number) || std::floor(number) != number)
                return {};
            return QVariant(static_cast<qlonglong>(number));
        }
        const qlonglong integer = value.toLongLong(&ok);
        if (!ok)
            return {};
        return QVariant(integer);
    }
    case DataType::Boolean: {
        if (value.typeId() == QMetaType::Bool)
            return value;
        if (value.typeId() == QMetaType::QString) {
            const QString text = value.toString().trimmed().toLower();
            if (text == QLatin1String("true") || text == QLatin1String("1"))
                return QVariant(true);
            if (text == QLatin1String("false") || text == QLatin1String("0"))
                return QVariant(false);
            return {};
        }
        if (value.canConvert<bool>())
            return QVariant(value.toBool());
        return {};
    }
    case DataType::String:
        if (!value.canConvert<QString>())
            return {};
        return QVariant(value.toString());
    case DataType::MHRParameters:
    case DataType::Mesh:
    case DataType::Measurements:
    case DataType::MeasurementComparison: {
        const QMetaType expected = payloadMetaTypes().value(int(type));
        if (expected.isValid() && value.metaType() != expected)
            return {};
        return value;
    }
    }

    return {};
}

bool isPayloadType(DataType type)
{
    switch (type) {
    case DataType::MHRParameters:
    case DataType::Mesh:
    case DataType::Measurements:
    case DataType::MeasurementComparison:
        return true;
    default:
        return false;
    }
}

void registerPayloadMetaType(DataType type, QMetaType metaType)
{
    Q_ASSERT(isPayloadType(type));
    payloadMetaTypes().insert(int(type), metaType);
}

QVariant defaultValueFor(DataType type)
{
    switch (type) {
    case DataType::Number:  return QVariant(0.0);
    case DataType::Integer: return QVariant(qlonglong(0));
    case DataType::Boolean: return QVariant(false);
    case DataType::String:  return QVariant(QString());
    case DataType::MHRParameters:
    case DataType::Mesh:
    case DataType::Measurements:
    case DataType::MeasurementComparison: return {};
    }
    return {};
}

QString formatValue(const QVariant& value, DataType type)
{
    if (!value.isValid())
        return QStringLiteral("—");

    switch (type) {
    case DataType::Number:
        return QString::number(value.toDouble(), 'g', 10);
    case DataType::Integer:
        return QString::number(value.toLongLong());
    case DataType::Boolean:
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case DataType::String:
        return QStringLiteral("\"%1\"").arg(value.toString());
    case DataType::MHRParameters:
    case DataType::Mesh:
    case DataType::Measurements:
    case DataType::MeasurementComparison:
        return dataTypeName(type);
    }
    return value.toString();
}

} // namespace ng
