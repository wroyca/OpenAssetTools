#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class ImageConverterIW4ToIW3 final : public AssetConverter<IW4::AssetImage, IW3::AssetImage>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::GfxImage>*, std::string> ConvertAsset(const XAssetInfo<IW4::GfxImage>& sourceAsset,
                                                                                          ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
