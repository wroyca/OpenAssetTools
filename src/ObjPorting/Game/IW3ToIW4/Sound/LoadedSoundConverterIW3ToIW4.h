#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class LoadedSoundConverterIW3ToIW4 final : public AssetConverter<IW3::AssetLoadedSound, IW4::AssetLoadedSound>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::LoadedSound>*, std::string> ConvertAsset(const XAssetInfo<IW3::LoadedSound>& source,
                                                                                             ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
