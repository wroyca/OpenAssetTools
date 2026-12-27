#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class ImageConverterIW3ToIW4 final : public AssetConverter<IW3::AssetImage, IW4::AssetImage>
    {
    public:
        [[nodiscard]] std::vector<std::string> ResourceDependencies(const XAssetInfoGeneric& sourceAsset) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::GfxImage>*, std::string> ConvertAsset(const XAssetInfo<IW3::GfxImage>& sourceAsset,
                                                                                          ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
