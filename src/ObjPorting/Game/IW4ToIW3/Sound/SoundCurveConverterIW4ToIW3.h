#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class SoundCurveConverterIW4ToIW3 final : public AssetConverter<IW4::AssetSoundCurve, IW3::AssetSoundCurve>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::SndCurve>*, std::string> ConvertAsset(const XAssetInfo<IW4::SndCurve>& source,
                                                                                          ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
