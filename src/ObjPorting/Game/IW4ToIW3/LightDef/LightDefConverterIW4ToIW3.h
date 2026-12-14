#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class LightDefConverterIW4ToIW3 final : public AssetConverter<IW4::AssetLightDef, IW3::AssetLightDef>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::GfxLightDef>*, std::string> ConvertAsset(const XAssetInfo<IW4::GfxLightDef>& sourceAsset,
                                                                                             ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
