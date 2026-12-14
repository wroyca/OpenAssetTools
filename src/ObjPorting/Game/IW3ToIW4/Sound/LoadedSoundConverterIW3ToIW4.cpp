#include "LoadedSoundConverterIW3ToIW4.h"

#include "Game/IW3IW4/LoadedSoundTransfer.h"

namespace porting::iw3_to_iw4
{
    std::expected<XAssetInfo<IW4::LoadedSound>*, std::string> LoadedSoundConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::LoadedSound>& sourceAsset,
                                                                                                         ConversionContext& conversion) const
    {
        const auto sound = iw3_iw4::RecoverPcmSound(sourceAsset.Asset()->sound);
        if (!sound)
            return std::unexpected(sound.error());

        const auto& destinationName = conversion.GetDestinationName();
        auto& memory = conversion.GetDestinationZone().Memory();
        auto* loadedSound = memory.Alloc<IW4::LoadedSound>();
        loadedSound->name = memory.Dup(destinationName.c_str());
        iw3_iw4::BuildPcmSound(memory, *sound, loadedSound->sound);

        return conversion.GetCreationContext().AddAsset<IW4::AssetLoadedSound>(destinationName, loadedSound);
    }
} // namespace porting::iw3_to_iw4
