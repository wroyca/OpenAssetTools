#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class XAnimConverterIW3ToIW4 final : public AssetConverter<IW3::AssetXAnim, IW4::AssetXAnim>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::XAnimParts>*, std::string> ConvertAsset(const XAssetInfo<IW3::XAnimParts>& sourceAsset,
                                                                                            ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
