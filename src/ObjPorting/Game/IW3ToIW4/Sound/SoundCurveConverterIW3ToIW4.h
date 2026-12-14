#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class SoundCurveConverterIW3ToIW4 final : public AssetConverter<IW3::AssetSoundCurve, IW4::AssetSoundCurve>
    {
    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::SndCurve>*, std::string> ConvertAsset(const XAssetInfo<IW3::SndCurve>& source,
                                                                                          ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
