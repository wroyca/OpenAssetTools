#include "SoundCurveConverterIW3ToIW4.h"

#include "Game/IW3IW4/SoundCurveTransfer.h"

namespace porting::iw3_to_iw4
{
    std::expected<XAssetInfo<IW4::SndCurve>*, std::string> SoundCurveConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::SndCurve>& sourceAsset,
                                                                                                     ConversionContext& conversion) const
    {
        const auto curve = iw3_iw4::RecoverFalloffCurve(*sourceAsset.Asset());
        if (!curve)
            return std::unexpected(curve.error());

        const auto fitted = iw3_iw4::FitFalloffCurve(*curve, iw3_iw4::IW4_CURVE_KNOT_CAPACITY);
        if (!fitted)
            return std::unexpected(fitted.error());

        const auto& destinationName = conversion.GetDestinationName();
        auto& memory = conversion.GetMemory();
        auto* destination = memory.Alloc<IW4::SndCurve>();
        destination->filename = memory.Dup(destinationName.c_str());
        iw3_iw4::BuildFalloffCurve(*fitted, *destination);

        return conversion.GetCreationContext().AddAsset<IW4::AssetSoundCurve>(destinationName, destination);
    }
} // namespace porting::iw3_to_iw4
