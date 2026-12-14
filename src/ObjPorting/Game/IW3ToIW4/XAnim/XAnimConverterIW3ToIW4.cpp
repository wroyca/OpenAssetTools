#include "XAnimConverterIW3ToIW4.h"

#include "Game/IW3IW4/XAnimPartsTransfer.h"

namespace porting::iw3_to_iw4
{
    std::expected<XAssetInfo<IW4::XAnimParts>*, std::string> XAnimConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::XAnimParts>& sourceAsset,
                                                                                                  ConversionContext& conversion) const
    {
        const auto& destinationName = conversion.GetDestinationName();
        auto& context = conversion.GetCreationContext();
        auto& destinationZone = conversion.GetDestinationZone();
        const auto& source = *sourceAsset.Asset();

        if (static_cast<bool>(source.deltaPart) != static_cast<bool>(source.bDelta))
            return std::unexpected(source.bDelta ? "bDelta is set without a delta part" : "a delta part is present without bDelta");

        AssetRegistration<IW4::AssetXAnim> registration(destinationName);
        auto parts = iw3_iw4::TransferXAnimParts<IW4::XAnimParts>(sourceAsset, destinationName, destinationZone, registration);
        if (!parts)
            return std::unexpected(std::move(parts).error());

        auto& result = **parts;
        result.flags = static_cast<unsigned char>((source.bLoop ? IW4::ANIM_LOOP : 0) | (source.bDelta ? IW4::ANIM_DELTA : 0));

        if (source.deltaPart)
        {
            auto& memory = destinationZone.Memory();
            const auto useByteIndices = source.numframes < 256;
            auto* deltaPart = memory.Alloc<IW4::XAnimDeltaPart>();

            if (source.deltaPart->trans)
            {
                auto trans = iw3_iw4::CopyDeltaTrans<IW4::XAnimPartTrans>(memory, *source.deltaPart->trans, useByteIndices);
                if (!trans)
                    return std::unexpected(std::move(trans).error());
                deltaPart->trans = *trans;
            }

            if (source.deltaPart->quat)
            {
                auto quat2 = iw3_iw4::CopyDeltaQuat2<IW4::XAnimDeltaPartQuat2>(memory, *source.deltaPart->quat, useByteIndices);
                if (!quat2)
                    return std::unexpected(std::move(quat2).error());
                deltaPart->quat2 = *quat2;
            }

            result.deltaPart = deltaPart;
        }

        registration.SetAsset(&result);
        return context.AddAsset(std::move(registration));
    }
} // namespace porting::iw3_to_iw4
