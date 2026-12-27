#include "PhysPresetConverterIW3ToIW4.h"

#include "Game/IW3IW4/PhysicsSoundTransfer.h"

namespace porting::iw3_to_iw4
{
    std::expected<XAssetInfo<IW4::PhysPreset>*, std::string> PhysPresetConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::PhysPreset>& sourceAsset,
                                                                                                       ConversionContext& conversion) const
    {
        const auto& destinationName = conversion.GetDestinationName();
        auto& context = conversion.GetCreationContext();
        auto& destinationZone = conversion.GetDestinationZone();
        const auto& source = *sourceAsset.Asset();
        auto& memory = destinationZone.Memory();

        if (!source.sndAliasPrefix)
            return std::unexpected("sndAliasPrefix is null");

        AssetRegistration<IW4::AssetPhysPreset> registration(destinationName);
        const auto sound = iw3_iw4::TransferPhysicsSoundIW3ToIW4(conversion, source.sndAliasPrefix, registration);
        if (!sound)
            return std::unexpected(sound.error());

        auto* preset = memory.Alloc<IW4::PhysPreset>();
        preset->name = memory.Dup(destinationName.c_str());
        preset->type = 0;
        preset->mass = source.mass;
        preset->bounce = source.bounce;
        preset->friction = source.friction;
        preset->bulletForceScale = source.bulletForceScale;
        preset->explosiveForceScale = source.explosiveForceScale;
        preset->sndAliasPrefix = sound->m_prefix;
        preset->piecesSpreadFraction = source.piecesSpreadFraction;
        preset->piecesUpwardVelocity = source.piecesUpwardVelocity;
        preset->tempDefaultToCylinder = source.tempDefaultToCylinder;
        preset->perSurfaceSndAlias = sound->m_per_surface;

        registration.SetAsset(preset);
        return context.AddAsset(std::move(registration));
    }

    std::vector<std::pair<asset_type_t, std::string>> PhysPresetConverterIW3ToIW4::ScopedNamedDependencies(const XAssetInfoGeneric& sourceAsset,
                                                                                                         const IdentityQuery& query) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& preset = *static_cast<const IW3::PhysPreset*>(sourceAsset.m_ptr);
        if (!preset.sndAliasPrefix)
            return dependencies;
        for (const auto& [name, destinationName] : iw3_iw4::PlannedPhysicsSoundsIW3ToIW4(query, preset.sndAliasPrefix))
            dependencies.emplace_back(IW3::ASSET_TYPE_SOUND, name);
        return dependencies;
    }

    std::vector<DependencyIdentity> PhysPresetConverterIW3ToIW4::IdentitiesOf(const XAssetInfoGeneric& sourceAsset,
                                                                            const asset_type_t dependencyType,
                                                                            const std::string& dependencyName,
                                                                            const IdentityQuery& query) const
    {
        const auto& preset = *static_cast<const IW3::PhysPreset*>(sourceAsset.m_ptr);
        if (dependencyType != IW3::ASSET_TYPE_SOUND || !preset.sndAliasPrefix)
            return {Dependency()};
        for (const auto& [name, destinationName] : iw3_iw4::PlannedPhysicsSoundsIW3ToIW4(query, preset.sndAliasPrefix))
        {
            if (XAssetInfoGeneric::NormalizeAssetName(name) == dependencyName)
                return {Mapped(destinationName)};
        }
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
