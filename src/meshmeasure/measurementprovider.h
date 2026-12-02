#pragma once

#include "human/humanmesh.h"
#include "measure/measurements.h"

#include <memory>
#include <vector>

namespace measure {

struct Compatibility
{
    bool compatible = false;
    QString reason; // why not, when incompatible

    static Compatibility yes() { return { true, QString() }; }
    static Compatibility no(const QString& why) { return { false, why }; }
};

// Measures meshes it declares itself compatible with. Measurement
// definitions are model-specific (e.g. MHR planes), so every provider must
// check the mesh before measuring - never measure an incompatible mesh.
class MeasurementProvider
{
public:
    virtual ~MeasurementProvider() = default;

    virtual QString id() const = 0;
    virtual Compatibility check(const human::HumanMesh& mesh) const = 0;
    // Only called with meshes check() accepted. Returns false if measuring
    // could not run at all; individual failures go into Measurement::error.
    virtual bool measure(const human::HumanMesh& mesh, MeasurementSet& result,
                         QString& error) = 0;
};

class MeasurementProviderRegistry
{
public:
    void add(std::shared_ptr<MeasurementProvider> provider);
    const std::vector<std::shared_ptr<MeasurementProvider>>& providers() const
    {
        return m_providers;
    }

    // First compatible provider, or nullptr and an "Unsupported: ..." reason
    // listing why each provider declined.
    MeasurementProvider* find(const human::HumanMesh& mesh, QString* reason) const;

private:
    std::vector<std::shared_ptr<MeasurementProvider>> m_providers;
};

using ProviderRegistryPtr = std::shared_ptr<const MeasurementProviderRegistry>;

} // namespace measure
