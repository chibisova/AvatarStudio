#include "nodegraph/noderegistry.h"

namespace ng {

void NodeRegistry::registerType(std::function<std::unique_ptr<Node>()> factory,
                                const QString& category, const QString& description)
{
    const std::unique_ptr<Node> prototype = factory();
    Q_ASSERT(prototype);
    Q_ASSERT_X(!find(prototype->typeId()), "NodeRegistry", "duplicate node type id");

    NodeTypeInfo info;
    info.typeId = prototype->typeId();
    info.displayName = prototype->displayName();
    info.category = category;
    info.description = description;
    info.create = std::move(factory);
    m_types.append(info);
}

const NodeTypeInfo* NodeRegistry::find(const QString& typeId) const
{
    for (const auto& info : m_types) {
        if (info.typeId == typeId)
            return &info;
    }
    return nullptr;
}

QStringList NodeRegistry::categories() const
{
    QStringList result;
    for (const auto& info : m_types) {
        if (!result.contains(info.category))
            result.append(info.category);
    }
    return result;
}

std::unique_ptr<Node> NodeRegistry::create(const QString& typeId) const
{
    const NodeTypeInfo* info = find(typeId);
    return info ? info->create() : nullptr;
}

} // namespace ng
