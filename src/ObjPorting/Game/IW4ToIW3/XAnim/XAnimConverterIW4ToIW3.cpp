#include "XAnimConverterIW4ToIW3.h"

#include "Game/IW3IW4/XAnimPartsTransfer.h"

#include <format>

namespace porting::iw4_to_iw3
{
    std::expected<XAssetInfo<IW3::XAnimParts>*, std::string> XAnimConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::XAnimParts>& sourceAsset,
                                                                                                  ConversionContext& conversion) const
    {
        const auto& destinationName = conversion.GetDestinationName();
        auto& context = conversion.GetCreationContext();
        auto& destinationZone = conversion.GetDestinationZone();
        const auto& source = *sourceAsset.Asset();

        constexpr auto knownFlags = IW4::ANIM_LOOP | IW4::ANIM_DELTA | IW4::ANIM_DELTA_3D;
        if (source.flags & ~knownFlags)
            return std::unexpected(std::format("flags {:#x} has bits whose meaning is unknown", source.flags));

        if (source.flags & IW4::ANIM_DELTA_3D)
            return std::unexpected("ANIM_DELTA_3D is set, but IW3 delta rotations have no 3D representation");

        const auto hasDelta = static_cast<bool>(source.flags & IW4::ANIM_DELTA);
        if (static_cast<bool>(source.deltaPart) != hasDelta)
            return std::unexpected(hasDelta ? "ANIM_DELTA is set without a delta part" : "a delta part is present without ANIM_DELTA");

        if (source.deltaPart && source.deltaPart->quat)
            return std::unexpected("the delta part has a 3D rotation, which IW3 cannot represent");

        AssetRegistration<IW3::AssetXAnim> registration(destinationName);
        auto parts = iw3_iw4::TransferXAnimParts<IW3::XAnimParts>(sourceAsset, destinationName, destinationZone, registration);
        if (!parts)
            return std::unexpected(std::move(parts).error());

        auto& result = **parts;
        result.bLoop = static_cast<bool>(source.flags & IW4::ANIM_LOOP);
        result.bDelta = hasDelta;

        if (source.deltaPart)
        {
            auto& memory = destinationZone.Memory();
            const auto useByteIndices = source.numframes < 256;
            auto* deltaPart = memory.Alloc<IW3::XAnimDeltaPart>();

            if (source.deltaPart->trans)
            {
                auto trans = iw3_iw4::CopyDeltaTrans<IW3::XAnimPartTrans>(memory, *source.deltaPart->trans, useByteIndices);
                if (!trans)
                    return std::unexpected(std::move(trans).error());
                deltaPart->trans = *trans;
            }

            if (source.deltaPart->quat2)
            {
                auto quat = iw3_iw4::CopyDeltaQuat2<IW3::XAnimDeltaPartQuat>(memory, *source.deltaPart->quat2, useByteIndices);
                if (!quat)
                    return std::unexpected(std::move(quat).error());
                deltaPart->quat = *quat;
            }

            result.deltaPart = deltaPart;
        }

        registration.SetAsset(&result);
        return context.AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
