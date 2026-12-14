#include "GameWorldMpConverterIW3ToIW4.h"

#include <format>

namespace porting::iw3_to_iw4
{
    bool GameWorldMpConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::expected<XAssetInfo<IW4::GameWorldMp>*, std::string> GameWorldMpConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::GameWorldMp>&,
                                                                                                         ConversionContext& conversion) const
    {
        AssetRegistration<IW4::AssetGameWorldMp> registration(conversion.GetDestinationName());
        auto& memory = conversion.GetMemory();
        auto* world = memory.Alloc<IW4::GameWorldMp>();
        world->name = memory.Dup(conversion.GetDestinationName().c_str());
        world->g_glassData = memory.Alloc<IW4::G_GlassData>();

        const auto& name = conversion.GetDestinationName();
        if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_FXWORLD, name))
            return std::unexpected(std::format("its effects world can't be created: {}", *error));
        auto* effects = memory.Alloc<IW4::FxWorld>();
        effects->name = memory.Dup(name.c_str());
        effects->glassSys.firstFreePiece = 0xFFFFu;
        AssetRegistration<IW4::AssetFxWorld> effectsRegistration(name, effects);
        if (auto added = conversion.AddOutput(name, std::move(effectsRegistration)); !added)
            return std::unexpected(std::format("its effects world could not be added: {}", added.error()));

        registration.SetAsset(world);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw3_to_iw4
