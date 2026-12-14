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
} // namespace porting::iw3_to_iw4
