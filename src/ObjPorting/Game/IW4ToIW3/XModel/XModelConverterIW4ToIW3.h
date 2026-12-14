#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class XModelConverterIW4ToIW3 final : public AssetConverter<IW4::AssetXModel, IW3::AssetXModel>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::XModel>*, std::string> ConvertAsset(const XAssetInfo<IW4::XModel>& sourceAsset,
                                                                                        ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
