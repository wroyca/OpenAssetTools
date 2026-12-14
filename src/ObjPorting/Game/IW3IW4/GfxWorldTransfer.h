#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr auto IW3_AABB_TREE_NODE_SIZE = 44;
    constexpr auto IW4_SORT_KEY_LIT_DECAL = 6u;
    constexpr auto IW4_SORT_KEY_EFFECT_DECAL = 39u;
    constexpr auto IW4_SORT_KEY_EFFECT_AUTO = 48u;
    constexpr auto IW4_SORT_KEY_DISTORTION = 43u;
    constexpr auto NO_LIGHTMAP = 31u;
    constexpr auto IW3_SURFACE_DECAL = 0x2u;
    constexpr auto IW3_SMODEL_NO_SHADOW = 0x1u;
    constexpr auto IW4_SMODEL_NO_SHADOW = 0x10u;
    constexpr auto IW4_SMODEL_GROUND_LIGHTING = 0x20u;

    enum class SurfaceRange : std::uint8_t
    {
        LIT_OPAQUE,
        LIT_TRANS,
        SHADOW_CASTER,
        EMISSIVE,

        COUNT
    };

    struct SurfacePlacement
    {
        SurfaceRange m_range;
        unsigned char m_sort_key;
    };

    struct SurfaceOrder
    {
        std::vector<std::uint16_t> m_new_of_old;
        std::vector<std::uint16_t> m_old_of_new;
        std::array<std::array<unsigned, 2>, static_cast<std::size_t>(SurfaceRange::COUNT)> m_ranges;
    };

    [[nodiscard]] bool IsWaterMaterial(const IW3::Material& material);
    [[nodiscard]] std::string MaterialName(const IW3::Material* material);
    [[nodiscard]] std::optional<std::string> CheckGfxWorldGeometry(const IW3::GfxWorld& world);
    [[nodiscard]] std::optional<std::string> CheckGfxWorldVisibility(const IW3::GfxWorld& world);
    [[nodiscard]] std::optional<std::string> CheckGfxWorldStaticModels(const IW3::GfxWorld& world);

    [[nodiscard]] std::expected<SurfaceRange, std::string> RangeOfMaterial(const IW4::Material& material);
    [[nodiscard]] SurfaceOrder PlanSurfaceOrder(std::span<const SurfacePlacement> staticSurfaces, unsigned surfaceCount);

    constexpr auto CUSTOM_SAMPLER_PROBE = 0x1u;
    constexpr auto CUSTOM_SAMPLER_LIGHTMAPS = 0x6u;

    template<typename Techset_t> unsigned CustomSamplers(const Techset_t* techset)
    {
        auto samplers = 0u;
        if (!techset)
            return samplers;
        for (const auto* technique : techset->techniques)
        {
            if (!technique)
                continue;
            for (auto p = 0u; p < technique->passCount; p++)
                samplers |= static_cast<unsigned char>(technique->passArray[p].customSamplerFlags);
        }
        return samplers;
    }

    [[nodiscard]] std::optional<std::string>
        CheckSurfaceSamplers(unsigned surface, unsigned samplers, const IW3::GfxSurface& source, const IW3::GfxWorld& world);

    struct IndexLayout
    {
        std::vector<std::uint16_t> m_indices;
        std::vector<unsigned> m_base_of_new;
    };

    [[nodiscard]] IndexLayout LayOutIndices(const IW3::GfxWorld& world, const SurfaceOrder& order);

    [[nodiscard]] std::expected<int, std::string> ConvertAabbChildrenOffset(int childrenOffset, unsigned node, unsigned nodeCount, unsigned childCount);
    [[nodiscard]] std::uint16_t ConvertCullDistance(float cullDist);
    [[nodiscard]] std::optional<std::string> CheckCullDistance(float cullDist);
    constexpr auto IW4_EMPTY_TREE_HALF_SIZE = -131072.0f;

    [[nodiscard]] bool IsEmptyTreeNode(const IW3::GfxAabbTree& node);
    [[nodiscard]] IW4::Bounds TreeNodeBounds(const IW3::GfxAabbTree& node);
    [[nodiscard]] float BrushModelRadius(const IW4::Bounds& bounds);
    void LightingOrigin(const IW3::GfxStaticModelInst& inst, float* origin);
} // namespace porting::iw3_iw4
