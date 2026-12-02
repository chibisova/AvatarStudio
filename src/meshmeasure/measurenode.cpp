#include "meshmeasure/measurenode.h"

#include "measure/measurementnodes.h"
#include "nodegraph/noderegistry.h"

namespace measure {

MeshMeasureNode::MeshMeasureNode(ProviderRegistryPtr providers)
    : ng::Node(NodeTypes::MeshMeasure, QStringLiteral("Anthropometric Measurement"))
    , m_providers(std::move(providers))
{
    addInput(QStringLiteral("mesh"), QStringLiteral("Mesh"), ng::DataType::Mesh);
    addOutput(QStringLiteral("measurements"), QStringLiteral("Measurements"),
              ng::DataType::Measurements);
}

bool MeshMeasureNode::execute(ng::ExecutionContext& context, QString& error)
{
    const human::HumanMeshPtr mesh =
        context.inputs.value(QStringLiteral("mesh")).value<human::HumanMeshPtr>();
    if (!mesh) {
        error = QStringLiteral("Received an empty mesh.");
        return false;
    }
    if (!mesh->validate(&error))
        return false;
    if (!m_providers) {
        error = QStringLiteral("No measurement providers configured.");
        return false;
    }

    MeasurementProvider* provider = m_providers->find(*mesh, &error);
    if (!provider)
        return false;

    MeasurementSet result;
    if (!provider->measure(*mesh, result, error))
        return false;

    QStringList parts;
    QStringList failures;
    for (const Measurement& m : result.items()) {
        if (m.isValid())
            parts << QStringLiteral("%1 %2").arg(m.key).arg(m.value, 0, 'f', 2);
        else
            failures << QStringLiteral("%1 (%2)").arg(m.key, m.error);
    }
    if (parts.isEmpty()) {
        error = failures.isEmpty() ? QStringLiteral("The provider returned no measurements.")
                                   : QStringLiteral("All measurements failed: ") + failures.join("; ");
        return false;
    }

    context.outputs.insert(QStringLiteral("measurements"), QVariant::fromValue(result));
    context.summary = parts.join(QStringLiteral(", ")) + QLatin1Char(' ')
                      + result.items().constFirst().unit;
    if (!failures.isEmpty())
        context.summary += QStringLiteral("\nFailed: ") + failures.join(QStringLiteral("; "));
    return true;
}

void registerMeshMeasureNode(ng::NodeRegistry& registry, ProviderRegistryPtr providers)
{
    registerMeasurementDataTypes();
    registry.registerType(
        [providers] { return std::make_unique<MeshMeasureNode>(providers); },
        QStringLiteral("Measurement"),
        QStringLiteral("Circumferences of a mesh, using a measurement provider compatible with "
                       "its representation."));
}

} // namespace measure
