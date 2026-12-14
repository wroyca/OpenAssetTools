#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class XAnimConverterIW4ToIW3 final : public AssetConverter<IW4::AssetXAnim, IW3::AssetXAnim>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::XAnimParts>*, std::string> ConvertAsset(const XAssetInfo<IW4::XAnimParts>& sourceAsset,
                                                                                            ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
