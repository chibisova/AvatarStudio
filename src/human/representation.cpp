#include "human/representation.h"

#include <cmath>

namespace human {

ParameterSpace::ParameterSpace(QString spaceId, std::vector<ParameterDefinition> parameters)
    : m_spaceId(std::move(spaceId))
    , m_parameters(std::move(parameters))
{
}

std::vector<float> ParameterSpace::defaults() const
{
    std::vector<float> values;
    values.reserve(m_parameters.size());
    for (const ParameterDefinition& p : m_parameters)
        values.push_back(p.defaultValue);
    return values;
}

bool ParameterSpace::validate(const std::vector<float>& values, QString* error) const
{
    if (int(values.size()) != size()) {
        if (error)
            *error = QStringLiteral("Expected %1 %2 parameters, got %3.")
                         .arg(size())
                         .arg(m_spaceId)
                         .arg(values.size());
        return false;
    }
    for (float v : values) {
        if (!std::isfinite(v)) {
            if (error)
                *error = QStringLiteral("Non-finite %1 parameter.").arg(m_spaceId);
            return false;
        }
    }
    return true;
}

const ParameterVector* ModelState::find(const QString& space) const
{
    for (const ParameterVector& vector : parameters) {
        if (vector.space == space)
            return &vector;
    }
    return nullptr;
}

QString unsupportedCapabilityError(const HumanRepresentation& representation,
                                   const QString& capability)
{
    return QStringLiteral("Representation '%1' does not support %2.")
        .arg(representation.displayName(), capability);
}

} // namespace human
