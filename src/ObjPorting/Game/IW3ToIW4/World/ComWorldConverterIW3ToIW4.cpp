#include "ComWorldConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/PrimaryLightTransfer.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <map>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    bool ComWorldConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::vector<std::pair<asset_type_t, std::string>> ComWorldConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& world = *static_cast<const IW3::ComWorld*>(sourceAsset.m_ptr);
        for (auto i = 0u; i < world.primaryLightCount; i++)
        {
            if (!world.primaryLights[i].defName)
                continue;
            std::pair<asset_type_t, std::string> dependency(IW3::ASSET_TYPE_LIGHT_DEF, world.primaryLights[i].defName);
            if (std::ranges::find(dependencies, dependency) == dependencies.end())
                dependencies.emplace_back(std::move(dependency));
        }
        return dependencies;
    }

    std::expected<XAssetInfo<IW4::ComWorld>*, std::string> ComWorldConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::ComWorld>& sourceAsset,
                                                                                                   ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        if (auto error = CheckPrimaryLights(source))
            return std::unexpected(std::move(*error));

        AssetRegistration<IW4::AssetComWorld> registration(conversion.GetDestinationName());
        auto& memory = conversion.GetMemory();
        auto* world = memory.Alloc<IW4::ComWorld>();
        world->name = memory.Dup(conversion.GetDestinationName().c_str());
        world->primaryLightCount = source.primaryLightCount;
        world->primaryLights = memory.Alloc<IW4::ComPrimaryLight>(source.primaryLightCount);

        std::map<std::string, const char*> definitions;
        for (auto i = 0u; i < source.primaryLightCount; i++)
        {
            const auto& from = source.primaryLights[i];
            auto& to = world->primaryLights[i];
            to.type = from.type;
            to.canUseShadowMap = from.canUseShadowMap;
            to.exponent = from.exponent;
            to.unused = from.unused;
            std::memcpy(to.color, from.color, sizeof(to.color));
            std::memcpy(to.dir, from.dir, sizeof(to.dir));
            std::memcpy(to.origin, from.origin, sizeof(to.origin));
            to.radius = from.radius;
            to.cosHalfFovOuter = from.cosHalfFovOuter;
            to.cosHalfFovInner = from.cosHalfFovInner;
            to.cosHalfFovExpanded = from.cosHalfFovExpanded;
            to.rotationLimit = from.rotationLimit;
            to.translationLimit = from.translationLimit;
            if (!from.defName)
                continue;

            auto definition = definitions.find(from.defName);
            if (definition == definitions.end())
            {
                auto name = conversion.PortIsolatedNamedDependency<IW3::AssetLightDef, IW4::AssetLightDef>(from.defName, LightDefIsolation(), registration);
                if (!name)
                    return std::unexpected(
                        std::format(R"(the light definition "{}" of its primary light {} could not be ported: {})", from.defName, i, name.error()));
                definition = definitions.emplace(from.defName, memory.Dup(name->c_str())).first;
            }
            to.defName = definition->second;
        }

        registration.SetAsset(world);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> ComWorldConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_LIGHT_DEF)
            return {Isolated(LightDefNaming())};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
