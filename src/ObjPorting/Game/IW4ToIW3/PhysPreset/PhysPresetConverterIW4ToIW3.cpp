#include "PhysPresetConverterIW4ToIW3.h"

#include "Game/IW3IW4/PhysicsSoundTransfer.h"

namespace porting::iw4_to_iw3
{
    std::expected<XAssetInfo<IW3::PhysPreset>*, std::string> PhysPresetConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::PhysPreset>& sourceAsset,
                                                                                                       ConversionContext& conversion) const
    {
        const auto& destinationName = conversion.GetDestinationName();
        auto& context = conversion.GetCreationContext();
        auto& destinationZone = conversion.GetDestinationZone();
        const auto& source = *sourceAsset.Asset();
        auto& memory = destinationZone.Memory();

        if (!source.sndAliasPrefix)
            return std::unexpected("sndAliasPrefix is null");

        AssetRegistration<IW3::AssetPhysPreset> registration(destinationName);
        const auto sound = iw3_iw4::TransferPhysicsSoundIW4ToIW3(conversion, source.sndAliasPrefix, source.perSurfaceSndAlias, registration);
        if (!sound)
            return std::unexpected(sound.error());

        auto* preset = memory.Alloc<IW3::PhysPreset>();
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

        registration.SetAsset(preset);
        return context.AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
