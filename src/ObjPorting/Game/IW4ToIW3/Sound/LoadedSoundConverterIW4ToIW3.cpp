#include "LoadedSoundConverterIW4ToIW3.h"

#include "Game/IW3IW4/LoadedSoundTransfer.h"

namespace porting::iw4_to_iw3
{
    std::expected<XAssetInfo<IW3::LoadedSound>*, std::string> LoadedSoundConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::LoadedSound>& sourceAsset,
                                                                                                         ConversionContext& conversion) const
    {
        const auto sound = iw3_iw4::RecoverPcmSound(sourceAsset.Asset()->sound);
        if (!sound)
            return std::unexpected(sound.error());

        const auto& destinationName = conversion.GetDestinationName();
        auto& memory = conversion.GetDestinationZone().Memory();
        auto* loadedSound = memory.Alloc<IW3::LoadedSound>();
        loadedSound->name = memory.Dup(destinationName.c_str());
        iw3_iw4::BuildPcmSound(memory, *sound, loadedSound->sound);

        return conversion.GetCreationContext().AddAsset<IW3::AssetLoadedSound>(destinationName, loadedSound);
    }
} // namespace porting::iw4_to_iw3
