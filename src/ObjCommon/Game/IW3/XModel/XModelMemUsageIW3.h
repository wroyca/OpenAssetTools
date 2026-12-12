#pragma once

#include "Game/IW3/IW3.h"

#include <cstddef>
#include <cstdint>

namespace IW3::xmodel_mem_usage
{
    constexpr size_t MODEL_SIZE = 220u;
    constexpr size_t BONE_INFO_SIZE = 40u;
    constexpr size_t PARTS_SIZE = 28u;
    constexpr size_t SURFACE_SIZE = 56u;
    constexpr size_t SURFS_HEADER_SIZE = 20u;

    inline size_t ModelMemUsage(const unsigned numBones)
    {
        return MODEL_SIZE + BONE_INFO_SIZE * numBones;
    }

    inline size_t PartsMemUsage(const unsigned numBones, const unsigned numRootBones)
    {
        const auto nonRootBoneCount = numBones - numRootBones;

        size_t result = sizeof(ScriptString) * numBones + nonRootBoneCount + PARTS_SIZE + sizeof(DObjAnimMat) * numBones + numBones;
        if (nonRootBoneCount > 0)
            result += sizeof(XModelQuat) * nonRootBoneCount + sizeof(float) * 4u * nonRootBoneCount;

        return result;
    }

    inline size_t SurfsMemUsage(const XSurface* surfs, const unsigned surfCount)
    {
        auto result = SURFACE_SIZE * surfCount + SURFS_HEADER_SIZE;
        for (auto surfIndex = 0u; surfIndex < surfCount; surfIndex++)
        {
            const auto& surf = surfs[surfIndex];
            const auto& vertCount = surf.vertInfo.vertCount;
            result += sizeof(GfxPackedVertex) * surf.vertCount;
            result += sizeof(uint16_t) * (vertCount[0] + 3u * vertCount[1] + 5u * vertCount[2] + 7u * vertCount[3]);
        }

        return result;
    }
} // namespace IW3::xmodel_mem_usage
