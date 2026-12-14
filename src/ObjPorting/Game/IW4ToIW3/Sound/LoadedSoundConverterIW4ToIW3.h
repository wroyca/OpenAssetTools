#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class LoadedSoundConverterIW4ToIW3 final : public AssetConverter<IW4::AssetLoadedSound, IW3::AssetLoadedSound>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::LoadedSound>*, std::string> ConvertAsset(const XAssetInfo<IW4::LoadedSound>& source,
                                                                                             ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
