#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::uint32_t SHARED_CONTENTS = 0x00000001u | 0x00000002u | 0x00000010u | 0x00000020u | 0x00000040u | 0x00000080u | 0x00000200u | 0x00000400u
                                              | 0x00000800u | 0x00001000u | 0x00002000u | 0x00010000u | 0x00020000u | 0x01000000u | 0x08000000u | 0x10000000u
                                              | 0x80000000u;

    constexpr std::uint32_t SHARED_SURFACE_FLAGS = 0x00000001u | 0x00000002u | 0x00000004u | 0x00000008u | 0x00000010u | 0x00000020u | 0x00000040u | 0x00000080u
                                                   | 0x00000100u | 0x00000400u | 0x00002000u | 0x00004000u | 0x00020000u | 0x00040000u | 0x02000000u
                                                   | 0x04000000u | 0x80000000u;

    constexpr std::uint32_t SURFACE_TYPE_MASK = 0x01F00000u;
    constexpr std::uint32_t SURFACE_TYPE_SHIFT = 20u;
    constexpr std::uint32_t LAST_SHARED_SURFACE_TYPE = 28u;

    [[nodiscard]] std::optional<std::string> CheckContents(std::uint32_t contents);
    [[nodiscard]] std::optional<std::string> CheckSurfaceFlags(std::uint32_t surfaceFlags);

    [[nodiscard]] std::optional<std::string> CheckBounds(const float* mins, const float* maxs);
    [[nodiscard]] IW4::Bounds EnclosingBounds(const float* mins, const float* maxs);

    struct StaticModelBox
    {
        float m_mins[3];
        float m_maxs[3];
    };

    constexpr unsigned STATIC_MODEL_NODE_CHILDREN = 16u;

    [[nodiscard]] std::optional<std::string> CheckStaticModelTree(std::size_t modelCount);
    [[nodiscard]] std::vector<IW4::SModelAabbNode> BuildStaticModelTree(const std::vector<StaticModelBox>& models);

    [[nodiscard]] bool HasBoxLeafBrushNode(const IW3::clipMap_t& cm);
    [[nodiscard]] unsigned ConvertedLeafBrushNodeCount(const IW3::clipMap_t& cm);
    [[nodiscard]] std::optional<std::string> CheckCollision(const IW3::clipMap_t& cm);
} // namespace porting::iw3_iw4
