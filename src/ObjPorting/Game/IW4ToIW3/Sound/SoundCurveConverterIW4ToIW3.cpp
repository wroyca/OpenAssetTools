#include "SoundCurveConverterIW4ToIW3.h"

#include "Game/IW3IW4/SoundCurveTransfer.h"

namespace porting::iw4_to_iw3
{
    std::expected<XAssetInfo<IW3::SndCurve>*, std::string> SoundCurveConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::SndCurve>& sourceAsset,
                                                                                                     ConversionContext& conversion) const
    {
        const auto curve = iw3_iw4::RecoverFalloffCurve(*sourceAsset.Asset());
        if (!curve)
            return std::unexpected(curve.error());

        const auto fitted = iw3_iw4::FitFalloffCurve(*curve, iw3_iw4::IW3_CURVE_KNOT_CAPACITY);
        if (!fitted)
            return std::unexpected(fitted.error());

        const auto& destinationName = conversion.GetDestinationName();
        auto& memory = conversion.GetMemory();
        auto* destination = memory.Alloc<IW3::SndCurve>();
        destination->filename = memory.Dup(destinationName.c_str());
        iw3_iw4::BuildFalloffCurve(*fitted, *destination);

        return conversion.GetCreationContext().AddAsset<IW3::AssetSoundCurve>(destinationName, destination);
    }
} // namespace porting::iw4_to_iw3
