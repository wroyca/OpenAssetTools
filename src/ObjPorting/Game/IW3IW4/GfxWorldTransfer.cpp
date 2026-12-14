#include "GfxWorldTransfer.h"

#include "ClipMapTransfer.h"
#include "WaterTransfer.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <numeric>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr auto MAX_SURFACES = 0x10000u;
        constexpr auto MAX_SMODELS = 0x10000u;

        std::optional<std::string> CheckFinite(const float* values, const std::size_t count)
        {
            for (auto i = 0uz; i < count; i++)
            {
                if (!std::isfinite(values[i]))
                    return std::format("it holds the non-finite value {}", values[i]);
            }
            return std::nullopt;
        }

        std::optional<std::string> CheckPlanes(const IW3::GfxWorld& world)
        {
            for (auto i = 0; i < world.planeCount; i++)
            {
                const auto& plane = world.dpvsPlanes.planes[i];
                if (static_cast<unsigned char>(plane.type) > 3u)
                    return std::format("its plane {} has type {}", i, static_cast<unsigned char>(plane.type));
                auto signBits = 0u;
                for (auto axis = 0u; axis < 3u; axis++)
                {
                    if (plane.normal[axis] < 0)
                        signBits |= 1u << axis;
                }
                if (signBits != static_cast<unsigned char>(plane.signbits))
                    return std::format(
                        "the sign bits {} of its plane {} don't follow its normal, and IW4 keeps no sign bits", static_cast<unsigned char>(plane.signbits), i);
            }
            return std::nullopt;
        }

    } // namespace

    bool IsWaterMaterial(const IW3::Material& material)
    {
        for (auto i = 0u; i < material.textureCount; i++)
        {
            if (material.textureTable[i].semantic == WATER_MAP_SEMANTIC)
                return true;
        }
        return false;
    }

    std::string MaterialName(const IW3::Material* material)
    {
        return material && material->info.name ? material->info.name : "";
    }

    std::optional<std::string> CheckGfxWorldGeometry(const IW3::GfxWorld& world)
    {
        const auto& dpvs = world.dpvs;
        if (world.surfaceCount < 0 || static_cast<unsigned>(world.surfaceCount) > MAX_SURFACES)
            return std::format("it has {} surfaces, and surface indices are 16 bits", world.surfaceCount);
        if (dpvs.staticSurfaceCount > static_cast<unsigned>(world.surfaceCount) || dpvs.staticSurfaceCountNoDecal > dpvs.staticSurfaceCount)
            return std::format("its {} static surfaces and {} without decals don't fit its {} surfaces",
                               dpvs.staticSurfaceCount,
                               dpvs.staticSurfaceCountNoDecal,
                               world.surfaceCount);
        if (world.indexCount < 0 || world.planeCount < 0 || world.nodeCount < 0 || world.dpvsPlanes.cellCount < 0 || world.modelCount < 0
            || world.lightmapCount < 0 || world.materialMemoryCount < 0)
            return "it has a negative element count";
        if (world.vertexLayerDataSize && !world.vld.data)
            return "it has vertex layer data without bytes";

        for (auto i = 0u; i < static_cast<unsigned>(world.surfaceCount); i++)
        {
            const auto& surface = dpvs.surfaces[i];
            const auto& tris = surface.tris;
            if (!surface.material)
                return std::format("its surface {} has no material", i);
            if (tris.firstVertex < 0 || static_cast<unsigned>(tris.firstVertex) + tris.vertexCount > world.vertexCount)
                return std::format(
                    "the vertices {}+{} of its surface {} are outside its {} vertices", tris.firstVertex, tris.vertexCount, i, world.vertexCount);
            if (tris.baseIndex < 0 || static_cast<long long>(tris.baseIndex) + 3ll * tris.triCount > world.indexCount)
                return std::format("the triangles of its surface {} are outside its {} indices", i, world.indexCount);
            if (tris.vertexLayerData < 0 || (tris.vertexLayerData && static_cast<unsigned>(tris.vertexLayerData) >= world.vertexLayerDataSize))
                return std::format(
                    "the vertex layer offset {} of its surface {} is outside its {} layer bytes", tris.vertexLayerData, i, world.vertexLayerDataSize);
            for (auto index = 0u; index < 3u * tris.triCount; index++)
            {
                if (world.indices[tris.baseIndex + index] >= tris.vertexCount)
                    return std::format("its surface {} has index {} beyond its {} vertices", i, world.indices[tris.baseIndex + index], tris.vertexCount);
            }
            if (auto error = CheckBounds(surface.bounds[0], surface.bounds[1]))
                return std::format("the bounds of its surface {}: {}", i, *error);
            if (static_cast<unsigned char>(surface.primaryLightIndex) >= world.primaryLightCount)
                return std::format(
                    "its surface {} names primary light {} of {}", i, static_cast<unsigned char>(surface.primaryLightIndex), world.primaryLightCount);
            if (const auto lightmap = static_cast<unsigned char>(surface.lightmapIndex);
                lightmap != NO_LIGHTMAP && lightmap >= static_cast<unsigned>(world.lightmapCount))
                return std::format("its surface {} names lightmap {} of {}", i, static_cast<unsigned char>(surface.lightmapIndex), world.lightmapCount);
            const auto probe = static_cast<unsigned char>(surface.reflectionProbeIndex);
            if (probe >= std::max(world.reflectionProbeCount, 1u))
                return std::format("its surface {} names reflection probe {} of {}", i, probe, world.reflectionProbeCount);
            if (IsWaterMaterial(*surface.material) && world.reflectionProbeCount == 0u)
                return std::format(R"(its surface {} draws the water material "{}" without a reflection probe)", i, MaterialName(surface.material));
            if (static_cast<unsigned char>(surface.flags) & ~3u)
                return std::format(
                    "its surface {} has the flags {:#x}, of which IW3 compiles only 0x1 and the decal flag 0x2", i, static_cast<unsigned char>(surface.flags));
        }

        for (auto i = 0u; i < dpvs.staticSurfaceCount + dpvs.staticSurfaceCountNoDecal; i++)
        {
            if (dpvs.sortedSurfIndex[i] >= dpvs.staticSurfaceCount)
                return std::format("its sorted surface {} names surface {}, which isn't static", i, dpvs.sortedSurfIndex[i]);
        }
        std::vector<bool> seen(dpvs.staticSurfaceCount);
        for (auto i = 0u; i < dpvs.staticSurfaceCount; i++)
        {
            if (seen[dpvs.sortedSurfIndex[i]])
                return std::format("its sorted surfaces name surface {} twice", dpvs.sortedSurfIndex[i]);
            seen[dpvs.sortedSurfIndex[i]] = true;
        }
        for (auto i = dpvs.staticSurfaceCount; i < dpvs.staticSurfaceCount + dpvs.staticSurfaceCountNoDecal; i++)
        {
            if (static_cast<unsigned char>(dpvs.surfaces[dpvs.sortedSurfIndex[i]].flags) & IW3_SURFACE_DECAL)
                return std::format("its sorted surfaces without decals name the decal surface {}", dpvs.sortedSurfIndex[i]);
        }

        for (auto i = 0; i < world.modelCount; i++)
        {
            const auto& model = world.models[i];
            if (auto error = CheckBounds(model.bounds[0], model.bounds[1]))
                return std::format("the bounds of its brush model {}: {}", i, *error);
            if (model.surfaceCountNoDecal > model.surfaceCount)
                return std::format("its brush model {} has more surfaces without decals than surfaces", i);
            if (!model.surfaceCount)
                continue;
            const auto end = static_cast<unsigned>(model.startSurfIndex) + model.surfaceCount;
            if (end > static_cast<unsigned>(world.surfaceCount))
                return std::format(
                    "the surfaces {}+{} of its brush model {} are outside its {} surfaces", model.startSurfIndex, model.surfaceCount, i, world.surfaceCount);
            const auto wholeStatic = model.startSurfIndex == 0u && model.surfaceCount == dpvs.staticSurfaceCount;
            if (!wholeStatic && model.startSurfIndex < dpvs.staticSurfaceCount)
                return std::format("its brush model {} draws the static surfaces {}+{}, which IW4's surface order doesn't keep together",
                                   i,
                                   model.startSurfIndex,
                                   model.surfaceCount);
        }

        if (auto error = CheckFinite(world.mins, 3))
            return std::format("its bounds: {}", *error);
        if (auto error = CheckBounds(world.mins, world.maxs))
            return std::format("its bounds: {}", *error);
        return CheckPlanes(world);
    }

    std::optional<std::string> CheckGfxWorldVisibility(const IW3::GfxWorld& world)
    {
        const auto& dpvs = world.dpvs;
        if (world.cullGroupCount)
            return std::format("it has {} cull groups, which IW4 doesn't have", world.cullGroupCount);
        if (dpvs.smodelVisDataCount * 32u < dpvs.smodelCount || dpvs.surfaceVisDataCount * 32u < dpvs.staticSurfaceCount)
            return "its visibility word counts don't cover its static models and surfaces";

        const auto cellCount = static_cast<unsigned>(world.dpvsPlanes.cellCount);
        for (auto c = 0u; c < cellCount; c++)
        {
            const auto& cell = world.cells[c];
            if (auto error = CheckBounds(cell.mins, cell.maxs))
                return std::format("the bounds of its cell {}: {}", c, *error);
            if (cell.cullGroupCount)
                return std::format("its cell {} has cull groups, which IW4 doesn't have", c);
            if (cell.aabbTreeCount < 0 || cell.portalCount < 0)
                return std::format("its cell {} has a negative count", c);
            for (auto p = 0; p < cell.portalCount; p++)
            {
                const auto& portal = cell.portals[p];
                if (!portal.cell || portal.cell < world.cells || portal.cell >= world.cells + cellCount)
                    return std::format("its portal {} of cell {} leads to no cell of the world", p, c);
                if (static_cast<unsigned char>(portal.vertexCount) && !portal.vertices)
                    return std::format("its portal {} of cell {} has no vertices", p, c);
            }
            for (auto p = 0; p < static_cast<unsigned char>(cell.reflectionProbeCount); p++)
            {
                if (static_cast<unsigned char>(cell.reflectionProbes[p]) >= world.reflectionProbeCount)
                    return std::format(
                        "its cell {} names reflection probe {} of {}", c, static_cast<unsigned char>(cell.reflectionProbes[p]), world.reflectionProbeCount);
            }
            const auto nodeCount = static_cast<unsigned>(cell.aabbTreeCount);
            for (auto n = 0u; n < nodeCount; n++)
            {
                const auto& node = cell.aabbTree[n];
                if (auto error = CheckBounds(node.mins, node.maxs); error && !IsEmptyTreeNode(node))
                    return std::format("the bounds of node {} of the tree of cell {}: {}", n, c, *error);
                if (static_cast<unsigned>(node.startSurfIndex) + node.surfaceCount > dpvs.staticSurfaceCount)
                    return std::format("node {} of the tree of cell {} names sorted surfaces outside the static ones", n, c);
                if (node.surfaceCountNoDecal
                    && (node.startSurfIndexNoDecal < dpvs.staticSurfaceCount
                        || static_cast<unsigned>(node.startSurfIndexNoDecal) + node.surfaceCountNoDecal
                               > dpvs.staticSurfaceCount + dpvs.staticSurfaceCountNoDecal))
                    return std::format("node {} of the tree of cell {} names sorted surfaces outside those without decals", n, c);
                for (auto s = 0u; s < node.smodelIndexCount; s++)
                {
                    if (node.smodelIndexes[s] >= dpvs.smodelCount)
                        return std::format("node {} of the tree of cell {} names static model {} of {}", n, c, node.smodelIndexes[s], dpvs.smodelCount);
                }
                if (auto offset = ConvertAabbChildrenOffset(node.childrenOffset, n, nodeCount, node.childCount); !offset)
                    return std::format("the tree of cell {}: {}", c, offset.error());
            }
        }

        for (auto i = 0; i < world.skySurfCount; i++)
        {
            if (world.skyStartSurfs[i] < 0 || static_cast<unsigned>(world.skyStartSurfs[i]) >= dpvs.staticSurfaceCount)
                return std::format("its sky start {} names sorted surface {} of {}", i, world.skyStartSurfs[i], dpvs.staticSurfaceCount);
        }

        for (auto l = 0u; l < world.primaryLightCount; l++)
        {
            const auto& geometry = world.shadowGeom[l];
            for (auto s = 0u; s < geometry.surfaceCount; s++)
            {
                if (geometry.sortedSurfIndex[s] >= dpvs.staticSurfaceCount)
                    return std::format("the shadow geometry of primary light {} names surface {}, which isn't static", l, geometry.sortedSurfIndex[s]);
            }
            for (auto s = 0u; s < geometry.smodelCount; s++)
            {
                if (geometry.smodelIndex[s] >= dpvs.smodelCount)
                    return std::format("the shadow geometry of primary light {} names static model {} of {}", l, geometry.smodelIndex[s], dpvs.smodelCount);
            }
        }
        return std::nullopt;
    }

    std::optional<std::string> CheckGfxWorldStaticModels(const IW3::GfxWorld& world)
    {
        const auto& dpvs = world.dpvs;
        if (dpvs.smodelCount > MAX_SMODELS)
            return std::format("it has {} static models, and static model indices are 16 bits", dpvs.smodelCount);
        for (auto i = 0u; i < dpvs.smodelCount; i++)
        {
            const auto& draw = dpvs.smodelDrawInsts[i];
            const auto& inst = dpvs.smodelInsts[i];
            if (!draw.model)
                return std::format("its static model {} has no model", i);
            if (auto error = CheckBounds(inst.mins, inst.maxs))
                return std::format("the bounds of its static model {}: {}", i, *error);
            if (auto error = CheckCullDistance(draw.cullDist))
                return std::format("its static model {}: {}", i, *error);
            if (auto error = CheckFinite(draw.placement.origin, 3); error || !std::isfinite(draw.placement.scale))
                return std::format("the placement of its static model {} isn't finite", i);
            if (static_cast<unsigned char>(draw.flags) & ~IW3_SMODEL_NO_SHADOW)
                return std::format("its static model {} has the flags {:#x}, of which IW3 compiles only 0x1", i, static_cast<unsigned char>(draw.flags));
            if (static_cast<unsigned char>(draw.primaryLightIndex) >= world.primaryLightCount)
                return std::format(
                    "its static model {} names primary light {} of {}", i, static_cast<unsigned char>(draw.primaryLightIndex), world.primaryLightCount);
            if (static_cast<unsigned char>(draw.reflectionProbeIndex) >= std::max(world.reflectionProbeCount, 1u))
                return std::format("its static model {} names reflection probe {} of {}",
                                   i,
                                   static_cast<unsigned char>(draw.reflectionProbeIndex),
                                   world.reflectionProbeCount);
            if (draw.lightingHandle)
                return std::format("its static model {} has the lighting handle {}, which IW3 assigns only at run time", i, draw.lightingHandle);
        }
        return std::nullopt;
    }

    std::expected<SurfaceRange, std::string> RangeOfMaterial(const IW4::Material& material)
    {
        switch (material.cameraRegion)
        {
        case IW4::CAMERA_REGION_LIT_OPAQUE:
            return SurfaceRange::LIT_OPAQUE;
        case IW4::CAMERA_REGION_LIT_TRANS:
            return SurfaceRange::LIT_TRANS;
        case IW4::CAMERA_REGION_NONE:
            return SurfaceRange::SHADOW_CASTER;
        case IW4::CAMERA_REGION_EMISSIVE:
            return SurfaceRange::EMISSIVE;
        default:
            return std::unexpected(std::format("its camera region {} belongs to no world surface range", material.cameraRegion));
        }
    }

    SurfaceOrder PlanSurfaceOrder(const std::span<const SurfacePlacement> staticSurfaces, const unsigned surfaceCount)
    {
        SurfaceOrder order;
        const auto staticCount = static_cast<unsigned>(staticSurfaces.size());
        order.m_old_of_new.resize(surfaceCount);
        std::iota(order.m_old_of_new.begin(), order.m_old_of_new.end(), static_cast<std::uint16_t>(0));
        std::ranges::stable_sort(order.m_old_of_new.begin(),
                                 order.m_old_of_new.begin() + staticCount,
                                 [&staticSurfaces](const std::uint16_t a, const std::uint16_t b)
                                 {
                                     const auto& first = staticSurfaces[a];
                                     const auto& second = staticSurfaces[b];
                                     if (first.m_range != second.m_range)
                                         return first.m_range < second.m_range;
                                     return first.m_sort_key < second.m_sort_key;
                                 });

        order.m_new_of_old.resize(surfaceCount);
        for (auto i = 0u; i < surfaceCount; i++)
            order.m_new_of_old[order.m_old_of_new[i]] = static_cast<std::uint16_t>(i);

        auto at = 0u;
        for (auto range = 0u; range < static_cast<unsigned>(SurfaceRange::COUNT); range++)
        {
            order.m_ranges[range][0] = at;
            while (at < staticCount && static_cast<unsigned>(staticSurfaces[order.m_old_of_new[at]].m_range) == range)
                at++;
            order.m_ranges[range][1] = at;
        }

        return order;
    }

    std::optional<std::string> CheckSurfaceSamplers(const unsigned surface, const unsigned samplers, const IW3::GfxSurface& source, const IW3::GfxWorld& world)
    {
        const auto lightmap = static_cast<unsigned char>(source.lightmapIndex);
        if ((samplers & CUSTOM_SAMPLER_LIGHTMAPS) && lightmap >= static_cast<unsigned>(world.lightmapCount))
            return std::format(R"(its surface {} samples a lightmap through "{}" but names lightmap {} of {})",
                               surface,
                               MaterialName(source.material),
                               lightmap,
                               world.lightmapCount);
        if ((samplers & CUSTOM_SAMPLER_PROBE) && world.reflectionProbeCount == 0u)
            return std::format(R"(its surface {} samples a reflection probe through "{}" but the world has none)", surface, MaterialName(source.material));
        return std::nullopt;
    }

    IndexLayout LayOutIndices(const IW3::GfxWorld& world, const SurfaceOrder& order)
    {
        IndexLayout layout;
        layout.m_base_of_new.reserve(order.m_old_of_new.size());
        for (const auto oldIndex : order.m_old_of_new)
        {
            const auto& tris = world.dpvs.surfaces[oldIndex].tris;
            layout.m_base_of_new.emplace_back(static_cast<unsigned>(layout.m_indices.size()));
            const auto* first = world.indices + tris.baseIndex;
            layout.m_indices.insert(layout.m_indices.end(), first, first + 3u * tris.triCount);
        }
        return layout;
    }

    std::expected<int, std::string>
        ConvertAabbChildrenOffset(const int childrenOffset, const unsigned node, const unsigned nodeCount, const unsigned childCount)
    {
        if (childCount == 0u)
            return 0;
        if (childrenOffset <= 0 || childrenOffset % IW3_AABB_TREE_NODE_SIZE)
            return std::unexpected(std::format("node {} has children at byte offset {}, which is no later node", node, childrenOffset));

        const auto first = static_cast<unsigned>(childrenOffset / IW3_AABB_TREE_NODE_SIZE);
        if (first > nodeCount - node - 1u || childCount > nodeCount - node - first)
            return std::unexpected(
                std::format("node {} has {} children from node {}, beyond the {} nodes of its tree", node, childCount, node + first, nodeCount));

        return static_cast<int>(first * sizeof(IW4::GfxAabbTree));
    }

    std::optional<std::string> CheckCullDistance(const float cullDist)
    {
        if (!std::isfinite(cullDist) || cullDist <= 0.0f)
            return std::format("its cull distance {} isn't a positive distance", cullDist);
        return std::nullopt;
    }

    std::uint16_t ConvertCullDistance(const float cullDist)
    {
        constexpr auto largest = static_cast<float>(std::numeric_limits<std::uint16_t>::max());
        if (cullDist > largest)
            return 0;
        return static_cast<std::uint16_t>(std::ceil(cullDist));
    }

    bool IsEmptyTreeNode(const IW3::GfxAabbTree& node)
    {
        const auto inverted = node.mins[0] > node.maxs[0] || node.mins[1] > node.maxs[1] || node.mins[2] > node.maxs[2];
        return inverted && !node.surfaceCount && !node.smodelIndexCount && !node.childCount;
    }

    IW4::Bounds TreeNodeBounds(const IW3::GfxAabbTree& node)
    {
        if (!IsEmptyTreeNode(node))
            return EnclosingBounds(node.mins, node.maxs);

        IW4::Bounds bounds{};
        for (auto axis = 0u; axis < 3u; axis++)
            bounds.halfSize.v[axis] = IW4_EMPTY_TREE_HALF_SIZE;
        return bounds;
    }

    float BrushModelRadius(const IW4::Bounds& bounds)
    {
        auto squared = 0.0f;
        for (const auto halfSize : bounds.halfSize.v)
            squared += halfSize * halfSize;
        return std::sqrt(squared);
    }

    void LightingOrigin(const IW3::GfxStaticModelInst& inst, float* origin)
    {
        for (auto axis = 0u; axis < 3u; axis++)
            origin[axis] = (inst.mins[axis] + inst.maxs[axis]) * 0.5f;
    }
} // namespace porting::iw3_iw4
