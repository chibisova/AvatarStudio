#include "meshmeasure/measurementprovider.h"

namespace measure {

void MeasurementProviderRegistry::add(std::shared_ptr<MeasurementProvider> provider)
{
    if (provider)
        m_providers.push_back(std::move(provider));
}

MeasurementProvider* MeasurementProviderRegistry::find(const human::HumanMesh& mesh,
                                                       QString* reason) const
{
    QStringList declined;
    for (const auto& provider : m_providers) {
        const Compatibility compatibility = provider->check(mesh);
        if (compatibility.compatible)
            return provider.get();
        declined << QStringLiteral("%1: %2").arg(provider->id(), compatibility.reason);
    }

    if (reason) {
        const QString representation = mesh.source.representationId.isEmpty()
                                           ? QStringLiteral("unknown")
                                           : mesh.source.representationId;
        const QString topology = mesh.topology ? mesh.topology->id : QStringLiteral("none");
        *reason = QStringLiteral("Unsupported: no measurement provider for representation '%1' "
                                 "(topology '%2').")
                      .arg(representation, topology);
        if (!declined.isEmpty())
            *reason += QLatin1Char(' ') + declined.join(QStringLiteral("; "));
        else
            *reason += QStringLiteral(" No providers are registered.");
    }
    return nullptr;
}

} // namespace measure
