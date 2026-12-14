#pragma once

#include "Asset/AssetRegistration.h"
#include "Pool/XAssetInfo.h"
#include "Porting/ScriptStringTranslation.h"
#include "Zone/Zone.h"

#include <cstddef>
#include <cstring>
#include <expected>
#include <format>
#include <string>
#include <type_traits>

namespace porting::iw3_iw4
{
    constexpr unsigned char ASSET_TYPES_OF_BOTH_GAMES[]{0, 1, 2, 6};

    inline bool IsAssetTypeOfBothGames(const unsigned char assetType)
    {
        for (const auto known : ASSET_TYPES_OF_BOTH_GAMES)
        {
            if (known == assetType)
                return true;
        }

        return false;
    }

    template<typename T> std::expected<T*, std::string> CopyArray(MemoryManager& memory, const T* source, const size_t count, const char* fieldName)
    {
        if (count == 0)
            return nullptr;

        if (!source)
            return std::unexpected(std::format("{} is null but its count is {}", fieldName, count));

        auto* result = memory.Alloc<T>(count);
        std::memcpy(result, source, count * sizeof(T));
        return result;
    }

    template<typename DestinationTrans, typename SourceTrans>
    std::expected<DestinationTrans*, std::string> CopyDeltaTrans(MemoryManager& memory, const SourceTrans& source, const bool useByteIndices)
    {
        using Data = decltype(DestinationTrans::u);
        using Frames = decltype(Data::frames);

        if (source.size == 0)
        {
            auto* result = static_cast<DestinationTrans*>(memory.AllocRaw(offsetof(DestinationTrans, u) + sizeof(Data::frame0)));
            result->size = 0;
            result->smallTrans = source.smallTrans;
            std::memcpy(&result->u.frame0, &source.u.frame0, sizeof(result->u.frame0));
            return result;
        }

        const auto frameCount = static_cast<size_t>(source.size) + 1u;
        const auto indexSize = useByteIndices ? sizeof(source.u.frames.indices._1[0]) : sizeof(source.u.frames.indices._2[0]);
        auto* result = static_cast<DestinationTrans*>(memory.AllocRaw(offsetof(DestinationTrans, u) + offsetof(Frames, indices) + frameCount * indexSize));

        result->size = source.size;
        result->smallTrans = source.smallTrans;
        std::memcpy(&result->u.frames.mins, &source.u.frames.mins, sizeof(result->u.frames.mins));
        std::memcpy(&result->u.frames.size, &source.u.frames.size, sizeof(result->u.frames.size));
        std::memcpy(&result->u.frames.indices, &source.u.frames.indices, frameCount * indexSize);

        if (source.smallTrans)
        {
            auto frames = CopyArray(memory, source.u.frames.frames._1, frameCount, "delta translation frames");
            if (!frames)
                return std::unexpected(std::move(frames).error());
            result->u.frames.frames._1 = *frames;
        }
        else
        {
            auto frames = CopyArray(memory, source.u.frames.frames._2, frameCount, "delta translation frames");
            if (!frames)
                return std::unexpected(std::move(frames).error());
            result->u.frames.frames._2 = *frames;
        }

        return result;
    }

    template<typename DestinationQuat2, typename SourceQuat2>
    std::expected<DestinationQuat2*, std::string> CopyDeltaQuat2(MemoryManager& memory, const SourceQuat2& source, const bool useByteIndices)
    {
        using Data = decltype(DestinationQuat2::u);
        using Frames = decltype(Data::frames);
        static_assert(sizeof(source.u.frame0) == sizeof(Data::frame0));

        if (source.size == 0)
        {
            auto* result = static_cast<DestinationQuat2*>(memory.AllocRaw(offsetof(DestinationQuat2, u) + sizeof(Data::frame0)));
            result->size = 0;
            std::memcpy(&result->u.frame0, &source.u.frame0, sizeof(result->u.frame0));
            return result;
        }

        const auto frameCount = static_cast<size_t>(source.size) + 1u;
        const auto indexSize = useByteIndices ? sizeof(source.u.frames.indices._1[0]) : sizeof(source.u.frames.indices._2[0]);
        auto* result = static_cast<DestinationQuat2*>(memory.AllocRaw(offsetof(DestinationQuat2, u) + offsetof(Frames, indices) + frameCount * indexSize));

        result->size = source.size;
        std::memcpy(&result->u.frames.indices, &source.u.frames.indices, frameCount * indexSize);

        if (!source.u.frames.frames)
            return std::unexpected("delta rotation frames are null");

        using Frame = std::remove_pointer_t<decltype(result->u.frames.frames)>;
        result->u.frames.frames = memory.Alloc<Frame>(frameCount);
        std::memcpy(result->u.frames.frames, source.u.frames.frames, frameCount * sizeof(Frame));

        return result;
    }

    template<typename DestinationParts, typename SourceParts>
    std::expected<DestinationParts*, std::string> TransferXAnimParts(const XAssetInfo<SourceParts>& sourceAsset,
                                                                     const std::string& destinationName,
                                                                     Zone& destinationZone,
                                                                     GenericAssetRegistration& registration)
    {
        const auto& source = *sourceAsset.Asset();
        auto& memory = destinationZone.Memory();

        if (!IsAssetTypeOfBothGames(source.assetType))
            return std::unexpected(std::format("assetType {} is not used by both games", source.assetType));

        if (source.isDefault)
            return std::unexpected("isDefault is set");

        auto* parts = memory.Alloc<DestinationParts>();
        parts->name = memory.Dup(destinationName.c_str());
        parts->dataByteCount = source.dataByteCount;
        parts->dataShortCount = source.dataShortCount;
        parts->dataIntCount = source.dataIntCount;
        parts->randomDataByteCount = source.randomDataByteCount;
        parts->randomDataIntCount = source.randomDataIntCount;
        parts->numframes = source.numframes;
        static_assert(sizeof(parts->boneCount) == sizeof(source.boneCount));
        std::memcpy(parts->boneCount, source.boneCount, sizeof(parts->boneCount));
        parts->notifyCount = source.notifyCount;
        parts->assetType = source.assetType;
        parts->isDefault = false;
        parts->randomDataShortCount = source.randomDataShortCount;
        parts->indexCount = source.indexCount;
        parts->framerate = source.framerate;
        parts->frequency = source.frequency;

        const ScriptStringTranslation scriptStrings(*sourceAsset.m_zone, destinationZone);

        const auto boneCount = static_cast<size_t>(source.boneCount[9]);
        if (boneCount > 0)
        {
            if (!source.names)
                return std::unexpected(std::format("names is null but there are {} bones", boneCount));

            parts->names = memory.Alloc<std::remove_pointer_t<decltype(parts->names)>>(boneCount);
            for (auto i = 0uz; i < boneCount; i++)
            {
                const auto name = scriptStrings.Translate(source.names[i]);
                if (!name)
                    return std::unexpected(std::format("bone {}: {}", i, name.error()));

                parts->names[i] = *name;
                registration.AddScriptString(*name);
            }
        }

        if (source.notifyCount > 0)
        {
            if (!source.notify)
                return std::unexpected(std::format("notify is null but there are {} notifies", source.notifyCount));

            parts->notify = memory.Alloc<std::remove_pointer_t<decltype(parts->notify)>>(source.notifyCount);
            for (auto i = 0u; i < source.notifyCount; i++)
            {
                const auto name = scriptStrings.Translate(source.notify[i].name);
                if (!name)
                    return std::unexpected(std::format("notify {}: {}", i, name.error()));

                parts->notify[i].name = *name;
                parts->notify[i].time = source.notify[i].time;
                registration.AddScriptString(*name);
            }
        }

#define COPY_ARRAY(member, count)                                                                                                                              \
    if (auto copy = CopyArray(memory, source.member, count, #member))                                                                                          \
        parts->member = *copy;                                                                                                                                 \
    else                                                                                                                                                       \
        return std::unexpected(std::move(copy).error());

        COPY_ARRAY(dataByte, source.dataByteCount)
        COPY_ARRAY(dataShort, source.dataShortCount)
        COPY_ARRAY(dataInt, source.dataIntCount)
        COPY_ARRAY(randomDataShort, source.randomDataShortCount)
        COPY_ARRAY(randomDataByte, source.randomDataByteCount)
        COPY_ARRAY(randomDataInt, source.randomDataIntCount)

        if (source.numframes < 256)
        {
            COPY_ARRAY(indices._1, source.indexCount)
        }
        else
        {
            COPY_ARRAY(indices._2, source.indexCount)
        }

#undef COPY_ARRAY

        return parts;
    }
} // namespace porting::iw3_iw4
