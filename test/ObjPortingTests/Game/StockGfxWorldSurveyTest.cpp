#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/GfxWorldTransfer.h"
#include "Game/IW4/IW4.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

using namespace stock_test;

namespace
{
    void Line(const std::string& game, const std::string& map, const std::string& key, const std::string& value)
    {
        std::cout << std::format("GFXWORLD\t{}\t{}\t{}\t{}\n", game, map, key, value);
    }

    std::vector<std::string> MapNames(const fs::path& directory)
    {
        std::vector<std::string> maps;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            const auto stem = entry.path().stem().string();
            if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
                maps.emplace_back(stem);
        }
        std::ranges::sort(maps);
        return maps;
    }

    template<typename World_t> constexpr bool IS_IW3 = std::is_same_v<World_t, IW3::GfxWorld>;

    template<typename World_t> auto& Indices(const World_t& world)
    {
        if constexpr (IS_IW3<World_t>)
            return world.indices;
        else
            return world.draw.indices;
    }

    template<typename World_t> unsigned IndexCount(const World_t& world)
    {
        if constexpr (IS_IW3<World_t>)
            return static_cast<unsigned>(world.indexCount);
        else
            return world.draw.indexCount;
    }

    template<typename World_t> unsigned VertexCount(const World_t& world)
    {
        if constexpr (IS_IW3<World_t>)
            return world.vertexCount;
        else
            return world.draw.vertexCount;
    }

    template<typename World_t> unsigned LayerSize(const World_t& world)
    {
        if constexpr (IS_IW3<World_t>)
            return world.vertexLayerDataSize;
        else
            return world.draw.vertexLayerDataSize;
    }

    template<typename World_t> unsigned ProbeCount(const World_t& world)
    {
        if constexpr (IS_IW3<World_t>)
            return world.reflectionProbeCount;
        else
            return world.draw.reflectionProbeCount;
    }

    template<typename World_t> int LightmapCount(const World_t& world)
    {
        if constexpr (IS_IW3<World_t>)
            return world.lightmapCount;
        else
            return world.draw.lightmapCount;
    }

    template<typename Surface_t> unsigned Lightmap(const Surface_t& surface)
    {
        if constexpr (requires { surface.laf; })
            return static_cast<unsigned char>(surface.laf.fields.lightmapIndex);
        else
            return static_cast<unsigned char>(surface.lightmapIndex);
    }

    template<typename Surface_t> unsigned Probe(const Surface_t& surface)
    {
        if constexpr (requires { surface.laf; })
            return static_cast<unsigned char>(surface.laf.fields.reflectionProbeIndex);
        else
            return static_cast<unsigned char>(surface.reflectionProbeIndex);
    }

    template<typename Surface_t> unsigned Light(const Surface_t& surface)
    {
        if constexpr (requires { surface.laf; })
            return static_cast<unsigned char>(surface.laf.fields.primaryLightIndex);
        else
            return static_cast<unsigned char>(surface.primaryLightIndex);
    }

    template<typename Surface_t> unsigned Flags(const Surface_t& surface)
    {
        if constexpr (requires { surface.laf; })
            return static_cast<unsigned char>(surface.laf.fields.flags);
        else
            return static_cast<unsigned char>(surface.flags);
    }

    template<typename World_t> void SurfaceBounds(const World_t& world, unsigned index, float (&mins)[3], float (&maxs)[3])
    {
        if constexpr (IS_IW3<World_t>)
        {
            for (auto a = 0; a < 3; a++)
            {
                mins[a] = world.dpvs.surfaces[index].bounds[0][a];
                maxs[a] = world.dpvs.surfaces[index].bounds[1][a];
            }
        }
        else
        {
            for (auto a = 0; a < 3; a++)
            {
                mins[a] = world.dpvs.surfacesBounds[index].bounds.midPoint.v[a] - world.dpvs.surfacesBounds[index].bounds.halfSize.v[a];
                maxs[a] = world.dpvs.surfacesBounds[index].bounds.midPoint.v[a] + world.dpvs.surfacesBounds[index].bounds.halfSize.v[a];
            }
        }
    }

    std::string Histogram(const std::map<long long, unsigned>& values, std::size_t limit = 12)
    {
        std::string text;
        auto shown = 0u;
        for (const auto& [value, count] : values)
        {
            if (shown++ == limit)
            {
                text += std::format(" ... ({} values)", values.size());
                break;
            }
            text += std::format("{}{}:{}", text.empty() ? "" : " ", value, count);
        }
        return text.empty() ? "-" : text;
    }

    template<typename Tree_t> constexpr int NodeSize()
    {
        if constexpr (std::is_same_v<Tree_t, IW3::GfxAabbTree>)
            return 44;
        else
            return static_cast<int>(sizeof(IW4::GfxAabbTree));
    }

    std::string Histogram(const std::map<std::string, unsigned>& values)
    {
        std::string text;
        for (const auto& [value, count] : values)
            text += std::format("{}{}:{}", text.empty() ? "" : " ", value, count);
        return text.empty() ? "-" : text;
    }

    template<typename World_t> void SurveyGeometry(const std::string& game, const std::string& map, const World_t& world)
    {
        const auto& dpvs = world.dpvs;
        const auto vertexCount = VertexCount(world);
        const auto indexCount = IndexCount(world);
        const auto* indices = Indices(world);
        Line(game,
             map,
             "counts",
             std::format("surfaces={} static={} staticNoDecal={} models={} smodels={} cells={} vertices={} indices={} layerBytes={} probes={} "
                         "lightmaps={} primaryLights={} planes={} nodes={} materialMemory={}",
                         world.surfaceCount,
                         dpvs.staticSurfaceCount,
                         dpvs.staticSurfaceCountNoDecal,
                         world.modelCount,
                         dpvs.smodelCount,
                         world.dpvsPlanes.cellCount,
                         vertexCount,
                         indexCount,
                         LayerSize(world),
                         ProbeCount(world),
                         LightmapCount(world),
                         world.primaryLightCount,
                         world.planeCount,
                         world.nodeCount,
                         world.materialMemoryCount));

        auto badTris = 0u, badIndex = 0u, maxRelative = 0u, layered = 0u, badLayer = 0u, badBounds = 0u, noMaterial = 0u;
        auto sharedVertexRanges = 0u;
        std::map<long long, unsigned> flags, layerStrides;
        std::set<std::pair<unsigned, unsigned>> ranges;
        for (auto s = 0u; s < world.surfaceCount; s++)
        {
            const auto& surface = dpvs.surfaces[s];
            const auto& tris = surface.tris;
            flags[Flags(surface)]++;
            if (!surface.material)
                noMaterial++;
            if (tris.firstVertex + tris.vertexCount > vertexCount || tris.baseIndex + 3u * tris.triCount > indexCount)
            {
                badTris++;
                continue;
            }
            if (!ranges.emplace(tris.firstVertex, tris.vertexCount).second)
                sharedVertexRanges++;
            float mins[3]{1e30f, 1e30f, 1e30f}, maxs[3]{-1e30f, -1e30f, -1e30f};
            for (auto i = 0u; i < 3u * tris.triCount; i++)
            {
                const auto index = indices[tris.baseIndex + i];
                maxRelative = std::max<unsigned>(maxRelative, index);
                if (index >= tris.vertexCount)
                {
                    badIndex++;
                    continue;
                }
                const float* xyz = nullptr;
                if constexpr (IS_IW3<World_t>)
                    xyz = world.vd.vertices[tris.firstVertex + index].xyz;
                else
                    xyz = world.draw.vd.vertices[tris.firstVertex + index].xyz;
                for (auto a = 0; a < 3; a++)
                {
                    mins[a] = std::min(mins[a], xyz[a]);
                    maxs[a] = std::max(maxs[a], xyz[a]);
                }
            }
            float bmins[3], bmaxs[3];
            SurfaceBounds(world, s, bmins, bmaxs);
            for (auto a = 0; a < 3 && tris.triCount; a++)
            {
                if (mins[a] < bmins[a] - 0.01f || maxs[a] > bmaxs[a] + 0.01f || std::fabs(mins[a] - bmins[a]) > 0.01f || std::fabs(maxs[a] - bmaxs[a]) > 0.01f)
                {
                    badBounds++;
                    break;
                }
            }
            if (tris.vertexLayerData != 0)
                layered++;
            if (tris.vertexLayerData > LayerSize(world))
                badLayer++;
        }
        Line(game,
             map,
             "surfaces",
             std::format("badTris={} indexBeyondSurfaceVertices={} maxIndex={} sharedVertexRanges={} layered={} badLayerOffset={} boundsNotTight={} "
                         "noMaterial={} flags={}",
                         badTris,
                         badIndex,
                         maxRelative,
                         sharedVertexRanges,
                         layered,
                         badLayer,
                         badBounds,
                         noMaterial,
                         Histogram(flags)));
        (void)layerStrides;

        std::map<long long, unsigned> layerUse;
        for (auto s = 0u; s < world.surfaceCount; s++)
        {
            const auto& tris = dpvs.surfaces[s].tris;
            if (tris.vertexLayerData == 0 && LayerSize(world) == 0)
                continue;
            layerUse[static_cast<long long>(tris.vertexLayerData) - static_cast<long long>(tris.firstVertex) * 4]++;
        }
        Line(game, map, "layerOffsetMinusFourFirstVertex", Histogram(layerUse, 6));

        std::map<std::string, unsigned> lightmapUse;
        for (auto s = 0u; s < world.surfaceCount; s++)
        {
            const auto& surface = dpvs.surfaces[s];
            const auto index = Lightmap(surface);
            const auto lit = surface.material && surface.material->techniqueSet && surface.material->techniqueSet->name
                             && std::string(surface.material->techniqueSet->name).find("_l") != std::string::npos;
            lightmapUse[std::format("lm{}_{}",
                                    index,
                                    surface.material && surface.material->info.name
                                        ? (std::string(surface.material->info.name).find("sky") != std::string::npos ? "sky" : (lit ? "litset" : "other"))
                                        : "-")]++;
        }
        Line(game, map, "lightmapUse", Histogram(lightmapUse));
        std::map<std::string, unsigned> noLightmapSamplers;
        for (auto s = 0u; s < static_cast<unsigned>(world.surfaceCount); s++)
        {
            const auto& surface = dpvs.surfaces[s];
            if (Lightmap(surface) < static_cast<unsigned>(LightmapCount(world)))
                continue;
            const auto samplers = surface.material ? porting::iw3_iw4::CustomSamplers(surface.material->techniqueSet) : 0u;
            if (samplers & porting::iw3_iw4::CUSTOM_SAMPLER_LIGHTMAPS)
                noLightmapSamplers[std::format("{}:{}", surface.material->info.name, samplers)]++;
        }
        Line(game, map, "noLightmapSamplers", noLightmapSamplers.empty() ? std::string("-") : Histogram(noLightmapSamplers));
        auto adjacent = 0u, sameVertexAdjacent = 0u, sameVertexPairs = 0u, overlapping = 0u;
        for (auto s = 1u; s < static_cast<unsigned>(world.surfaceCount); s++)
        {
            const auto& previous = dpvs.surfaces[s - 1u].tris;
            const auto& current = dpvs.surfaces[s].tris;
            const auto end = static_cast<unsigned>(previous.baseIndex) + 3u * previous.triCount;
            adjacent += static_cast<unsigned>(current.baseIndex) == end ? 1u : 0u;
            overlapping += static_cast<unsigned>(current.baseIndex) < end ? 1u : 0u;
            if (previous.firstVertex == current.firstVertex)
            {
                sameVertexPairs++;
                sameVertexAdjacent += static_cast<unsigned>(current.baseIndex) == end ? 1u : 0u;
            }
        }
        Line(game,
             map,
             "indexLayout",
             std::format("surfaces={} adjacent={} behind={} sameVertexPairs={} sameVertexAdjacent={} indexCount={} firstBase={}",
                         world.surfaceCount,
                         adjacent,
                         overlapping,
                         sameVertexPairs,
                         sameVertexAdjacent,
                         IndexCount(world),
                         world.surfaceCount ? static_cast<unsigned>(dpvs.surfaces[0].tris.baseIndex) : 0u));
        std::map<std::string, unsigned> correlation;
        for (auto s = 0u; s < world.surfaceCount; s++)
        {
            const auto& surface = dpvs.surfaces[s];
            if (!surface.material)
                continue;
            const auto flag = Flags(surface);
            correlation[std::format("f{}_cast{}_lit{}_opaque{}",
                                    flag,
                                    (surface.material->info.gameFlags & 0x40) ? 1 : 0,
                                    (surface.material->info.gameFlags & 0x02) ? 1 : 0,
                                    surface.material->info.sortKey <= (IS_IW3<World_t> ? 5 : 2) ? 1 : 0)]++;
        }
        std::string text;
        for (const auto& [key, value] : correlation)
            text += std::format("{}{}={}", text.empty() ? "" : " ", key, value);
        Line(game, map, "flagCorrelation", text);
    }

    template<typename World_t> void SurveyOrdering(const std::string& game, const std::string& map, const World_t& world)
    {
        const auto& dpvs = world.dpvs;
        const auto count = dpvs.staticSurfaceCount;
        const auto noDecal = dpvs.staticSurfaceCountNoDecal;
        auto identity = 0u, keyMonotone = 0u, keyBreaks = 0u;
        auto permutation = true, noDecalSubset = true, noDecalAscending = true;
        std::vector<unsigned> seen(count, 0u);
        for (auto i = 0u; i < count; i++)
        {
            const auto index = dpvs.sortedSurfIndex[i];
            identity += index == i ? 1u : 0u;
            if (index >= count || seen[index]++)
                permutation = false;
        }
        for (auto i = 0u; i < noDecal; i++)
        {
            const auto index = dpvs.sortedSurfIndex[count + i];
            if (index >= count)
                noDecalSubset = false;
            if (i && index <= dpvs.sortedSurfIndex[count + i - 1u])
                noDecalAscending = false;
        }
        std::map<long long, unsigned> noDecalSorts;
        for (auto i = 0u; i < noDecal; i++)
        {
            const auto index = dpvs.sortedSurfIndex[count + i];
            if (index < count && dpvs.surfaces[index].material)
                noDecalSorts[dpvs.surfaces[index].material->info.sortKey]++;
        }
        std::map<long long, unsigned> decalSorts;
        std::vector<bool> inNoDecal(count, false);
        for (auto i = 0u; i < noDecal; i++)
        {
            const auto index = dpvs.sortedSurfIndex[count + i];
            if (index < count)
                inNoDecal[index] = true;
        }
        for (auto s = 0u; s < count; s++)
        {
            if (!inNoDecal[s] && dpvs.surfaces[s].material)
                decalSorts[dpvs.surfaces[s].material->info.sortKey]++;
        }
        for (auto s = 1u; s < count; s++)
        {
            const auto* a = dpvs.surfaces[s - 1u].material;
            const auto* b = dpvs.surfaces[s].material;
            if (!a || !b)
                continue;
            if (a->info.sortKey <= b->info.sortKey)
                keyMonotone++;
            else
                keyBreaks++;
        }
        Line(game,
             map,
             "sortedSurfIndex",
             std::format("identity={} of {} permutation={} noDecal={} noDecalSubset={} noDecalAscending={} surfaceSortMonotone={} breaks={}",
                         identity,
                         count,
                         permutation,
                         noDecal,
                         noDecalSubset,
                         noDecalAscending,
                         keyMonotone,
                         keyBreaks));
        Line(game, map, "noDecalSorts", Histogram(noDecalSorts, 40));
        Line(game, map, "decalSorts", Histogram(decalSorts, 40));

        auto sameMaterialRuns = 0u;
        for (auto s = 1u; s < count; s++)
            sameMaterialRuns += dpvs.surfaces[s].material != dpvs.surfaces[s - 1u].material ? 1u : 0u;
        Line(game, map, "materialRuns", std::format("{}", sameMaterialRuns + (count ? 1u : 0u)));

        std::vector<std::pair<std::string, std::pair<unsigned, unsigned>>> named;
        if constexpr (IS_IW3<World_t>)
        {
            named = {
                {"lit",      {dpvs.litSurfsBegin, dpvs.litSurfsEnd}          },
                {"decal",    {dpvs.decalSurfsBegin, dpvs.decalSurfsEnd}      },
                {"emissive", {dpvs.emissiveSurfsBegin, dpvs.emissiveSurfsEnd}}
            };
        }
        else
        {
            named = {
                {"litOpaque",    {dpvs.litOpaqueSurfsBegin, dpvs.litOpaqueSurfsEnd}      },
                {"litTrans",     {dpvs.litTransSurfsBegin, dpvs.litTransSurfsEnd}        },
                {"shadowCaster", {dpvs.shadowCasterSurfsBegin, dpvs.shadowCasterSurfsEnd}},
                {"emissive",     {dpvs.emissiveSurfsBegin, dpvs.emissiveSurfsEnd}        }
            };
        }
        std::string text;
        for (const auto& [name, range] : named)
        {
            std::map<long long, unsigned> sorts;
            for (auto s = range.first; s < range.second && s < count; s++)
            {
                if (dpvs.surfaces[s].material)
                    sorts[dpvs.surfaces[s].material->info.sortKey]++;
            }
            text += std::format("{}{}=[{},{}) sorts {}", text.empty() ? "" : "; ", name, range.first, range.second, Histogram(sorts, 20));
        }
        Line(game, map, "ranges", text);

        std::string gaps;
        std::vector<std::pair<unsigned, unsigned>> covered;
        for (const auto& [name, range] : named)
        {
            if (range.second > range.first)
                covered.emplace_back(range);
        }
        std::ranges::sort(covered);
        auto at = 0u;
        for (const auto& [begin, end] : covered)
        {
            if (begin > at)
                gaps += std::format(" [{},{})", at, begin);
            at = std::max(at, end);
        }
        if (at < count)
            gaps += std::format(" [{},{})", at, count);
        Line(game, map, "rangeGaps", gaps.empty() ? "-" : gaps);
    }

    template<typename World_t> void SurveyModels(const std::string& game, const std::string& map, const World_t& world)
    {
        const auto& dpvs = world.dpvs;
        std::string first;
        auto beyondStatic = 0u, inStatic = 0u, badRange = 0u, noDecalLess = 0u, empty = 0u, contiguous = 0u;
        auto expectedStart = dpvs.staticSurfaceCount;
        std::map<std::string, unsigned> radius;
        for (auto i = 0; i < world.modelCount; i++)
        {
            const auto& model = world.models[i];
            if constexpr (!IS_IW3<World_t>)
            {
                auto half = 0.0f, extent = 0.0f;
                for (auto a = 0; a < 3; a++)
                {
                    half += model.bounds.halfSize.v[a] * model.bounds.halfSize.v[a];
                    extent = std::max(extent,
                                      std::max(std::abs(model.bounds.midPoint.v[a] - model.bounds.halfSize.v[a]),
                                               std::abs(model.bounds.midPoint.v[a] + model.bounds.halfSize.v[a])));
                }
                const auto r = model.radius;
                const auto key = std::abs(r - std::sqrt(half)) < 0.01f ? "halfDiagonal" : std::abs(r - extent) < 0.01f ? "maxAbsCoord" : "other";
                radius[key]++;
                if (std::string(key) == "other" && radius[key] < 4)
                    Line(game,
                         map,
                         "radiusSample",
                         std::format("{} r={} mid={},{},{} half={},{},{} wmid={},{},{} whalf={},{},{}",
                                     i,
                                     r,
                                     model.bounds.midPoint.v[0],
                                     model.bounds.midPoint.v[1],
                                     model.bounds.midPoint.v[2],
                                     model.bounds.halfSize.v[0],
                                     model.bounds.halfSize.v[1],
                                     model.bounds.halfSize.v[2],
                                     model.writable.bounds.midPoint.v[0],
                                     model.writable.bounds.midPoint.v[1],
                                     model.writable.bounds.midPoint.v[2],
                                     model.writable.bounds.halfSize.v[0],
                                     model.writable.bounds.halfSize.v[1],
                                     model.writable.bounds.halfSize.v[2]));
            }
            if (i == 0)
                first = std::format("start={} count={} noDecal={}", model.startSurfIndex, model.surfaceCount, model.surfaceCountNoDecal);
            if (!model.surfaceCount)
            {
                empty++;
                continue;
            }
            if (model.startSurfIndex + model.surfaceCount > world.surfaceCount)
                badRange++;
            else if (model.startSurfIndex >= dpvs.staticSurfaceCount)
                beyondStatic++;
            else
                inStatic++;
            if (model.surfaceCountNoDecal <= model.surfaceCount)
                noDecalLess++;
            if (i > 0)
            {
                if (model.startSurfIndex == expectedStart)
                    contiguous++;
                expectedStart = model.startSurfIndex + model.surfaceCount;
            }
        }
        Line(game,
             map,
             "brushModels",
             std::format("count={} model0 {} beyondStatic={} inStatic={} empty={} badRange={} noDecalAtMostCount={} contiguous={}",
                         world.modelCount,
                         first,
                         beyondStatic,
                         inStatic,
                         empty,
                         badRange,
                         noDecalLess,
                         contiguous));
        if (!radius.empty())
            Line(game, map, "brushRadius", Histogram(radius));

        auto decalFirst = 0u, decalLast = 0u, mixed = 0u;
        for (auto i = 1; i < world.modelCount; i++)
        {
            const auto& model = world.models[i];
            if (model.surfaceCount == model.surfaceCountNoDecal)
                continue;
            mixed++;
            (void)decalFirst, (void)decalLast;
        }
        Line(game, map, "brushModelDecals", std::format("modelsWithDecals={}", mixed));
    }

    template<typename World_t, typename Tree_t>
    void WalkTree(const World_t& world, const Tree_t* tree, const unsigned count, std::map<std::string, unsigned>& stats)
    {
        const auto& dpvs = world.dpvs;
        const auto total = dpvs.staticSurfaceCount;
        for (auto n = 0u; n < count; n++)
        {
            const auto& node = tree[n];
            stats["nodes"]++;
            const auto empty = !node.surfaceCount && !node.smodelIndexCount && !node.childCount;
            if constexpr (std::is_same_v<Tree_t, IW3::GfxAabbTree>)
            {
                if (node.mins[0] > node.maxs[0] || node.mins[1] > node.maxs[1] || node.mins[2] > node.maxs[2])
                {
                    stats[empty ? "invertedEmpty" : "invertedNonEmpty"]++;
                    if (n != 0)
                        stats["invertedNotRoot"]++;
                }
                else if (empty)
                    stats["emptyNotInverted"]++;
            }
            else
            {
                const auto& half = node.bounds.halfSize.v;
                if (half[0] < 0 || half[1] < 0 || half[2] < 0)
                {
                    stats[empty ? "negativeEmpty" : "negativeNonEmpty"]++;
                    stats[std::format("negativeSample_{}_{}_{}_{}_{}_{}_n{}",
                                      node.bounds.midPoint.v[0],
                                      node.bounds.midPoint.v[1],
                                      node.bounds.midPoint.v[2],
                                      half[0],
                                      half[1],
                                      half[2],
                                      n)] = 1;
                }
                else if (empty)
                    stats[std::format("emptySample_{}_{}_{}", node.bounds.midPoint.v[0], half[0], n)] = 1;
            }
            if (node.childCount)
            {
                stats["interior"]++;
                const auto child = static_cast<int>(n) + node.childrenOffset / NodeSize<Tree_t>();
                if (node.childrenOffset % NodeSize<Tree_t>() || child <= static_cast<int>(n) || child + node.childCount > static_cast<int>(count))
                    stats["badChildOffset"]++;
                else
                {
                    auto first = tree[child].startSurfIndex, last = first;
                    for (auto c = 0; c < node.childCount; c++)
                    {
                        const auto& childNode = tree[child + c];
                        if (childNode.startSurfIndex != last)
                            stats["childSurfsNotContiguous"]++;
                        last = childNode.startSurfIndex + childNode.surfaceCount;
                    }
                    if (first != node.startSurfIndex || last != node.startSurfIndex + node.surfaceCount)
                        stats["childSurfsNotParent"]++;
                }
            }
            else
                stats["leaves"]++;
            if (node.startSurfIndex + node.surfaceCount > total)
                stats["surfBeyondStatic"]++;
            if (node.surfaceCountNoDecal
                && (node.startSurfIndexNoDecal < total || node.startSurfIndexNoDecal + node.surfaceCountNoDecal > total + dpvs.staticSurfaceCountNoDecal))
                stats["noDecalOutsideSecondHalf"]++;
            for (auto s = 0u; s < node.smodelIndexCount; s++)
            {
                if (node.smodelIndexes[s] >= dpvs.smodelCount)
                    stats["badSmodel"]++;
                stats["smodelRefs"]++;
            }
            if (node.smodelIndexCount && node.childCount)
                stats["interiorWithSmodels"]++;
            float mins[3], maxs[3];
            if constexpr (requires { node.bounds; })
            {
                for (auto a = 0; a < 3; a++)
                {
                    mins[a] = node.bounds.midPoint.v[a] - node.bounds.halfSize.v[a];
                    maxs[a] = node.bounds.midPoint.v[a] + node.bounds.halfSize.v[a];
                }
            }
            else
            {
                for (auto a = 0; a < 3; a++)
                {
                    mins[a] = node.mins[a];
                    maxs[a] = node.maxs[a];
                }
            }
            for (auto s = 0u; s < node.surfaceCount && node.startSurfIndex + s < total; s++)
            {
                const auto surface = dpvs.sortedSurfIndex[node.startSurfIndex + s];
                if (surface >= world.surfaceCount)
                {
                    stats["badSortedIndex"]++;
                    continue;
                }
                float smins[3], smaxs[3];
                SurfaceBounds(world, surface, smins, smaxs);
                for (auto a = 0; a < 3; a++)
                {
                    if (smins[a] < mins[a] - 0.5f || smaxs[a] > maxs[a] + 0.5f)
                    {
                        stats["surfOutsideNode"]++;
                        break;
                    }
                }
            }
            for (auto s = 0u; s < node.surfaceCountNoDecal && node.startSurfIndexNoDecal + s < total + dpvs.staticSurfaceCountNoDecal; s++)
            {
                const auto surface = dpvs.sortedSurfIndex[node.startSurfIndexNoDecal + s];
                if (surface >= world.surfaceCount)
                    stats["badNoDecalIndex"]++;
            }
        }
    }

    template<typename World_t> void SurveyVisibility(const std::string& game, const std::string& map, const World_t& world)
    {
        if (world.dpvsPlanes.cellCount)
        {
            std::string offsets;
            if constexpr (IS_IW3<World_t>)
            {
                for (auto n = 0; n < std::min(world.cells[0].aabbTreeCount, 12); n++)
                    offsets += std::format("{}:{}/{} ", n, world.cells[0].aabbTree[n].childrenOffset, world.cells[0].aabbTree[n].childCount);
            }
            else
            {
                for (auto n = 0; n < std::min(world.aabbTreeCounts[0], 12); n++)
                    offsets += std::format("{}:{}/{} ", n, world.aabbTrees[0].aabbTree[n].childrenOffset, world.aabbTrees[0].aabbTree[n].childCount);
            }
            Line(game, map, "childOffsets", offsets);
        }
        const auto cellCount = static_cast<unsigned>(world.dpvsPlanes.cellCount);
        std::map<std::string, unsigned> stats;
        std::vector<unsigned> surfaceCells(world.dpvs.staticSurfaceCount, 0u);
        auto portals = 0u, badPortalCell = 0u, portalVerts = 0u, sidesMatch = 0u, sidesDiffer = 0u, probes = 0u, badProbe = 0u;
        std::map<long long, unsigned> portalVertexCounts;
        for (auto c = 0u; c < cellCount; c++)
        {
            const auto& cell = world.cells[c];
            if constexpr (IS_IW3<World_t>)
            {
                stats["trees"] += cell.aabbTreeCount ? 1u : 0u;
                WalkTree(world, cell.aabbTree, static_cast<unsigned>(cell.aabbTreeCount), stats);
                if (cell.aabbTreeCount)
                {
                    const auto& root = cell.aabbTree[0];
                    for (auto s = 0u; s < root.surfaceCount; s++)
                    {
                        const auto index = world.dpvs.sortedSurfIndex[root.startSurfIndex + s];
                        if (index < surfaceCells.size())
                            surfaceCells[index]++;
                    }
                }
                stats["cullGroupRefs"] += static_cast<unsigned>(cell.cullGroupCount);
            }
            else
            {
                const auto count = static_cast<unsigned>(world.aabbTreeCounts[c]);
                stats["trees"] += count ? 1u : 0u;
                WalkTree(world, world.aabbTrees[c].aabbTree, count, stats);
                if (count)
                {
                    const auto& root = world.aabbTrees[c].aabbTree[0];
                    for (auto s = 0u; s < root.surfaceCount; s++)
                    {
                        const auto index = world.dpvs.sortedSurfIndex[root.startSurfIndex + s];
                        if (index < surfaceCells.size())
                            surfaceCells[index]++;
                    }
                }
            }
            for (auto p = 0; p < cell.portalCount; p++)
            {
                const auto& portal = cell.portals[p];
                portals++;
                portalVertexCounts[portal.vertexCount]++;
                portalVerts += static_cast<unsigned char>(portal.vertexCount);
                unsigned target;
                if constexpr (IS_IW3<World_t>)
                {
                    target = portal.cell ? static_cast<unsigned>(portal.cell - world.cells) : ~0u;
                    auto match = true;
                    for (auto a = 0; a < 3; a++)
                    {
                        const auto expected = portal.plane.coeffs[a] <= 0.0f ? 0 : 12;
                        if (portal.plane.side[a] != expected)
                            match = false;
                    }
                    (match ? sidesMatch : sidesDiffer)++;
                    if (!match && sidesDiffer < 3)
                        Line(game,
                             map,
                             "portalSideSample",
                             std::format("coeffs {} {} {} sides {} {} {} pad {}",
                                         portal.plane.coeffs[0],
                                         portal.plane.coeffs[1],
                                         portal.plane.coeffs[2],
                                         static_cast<int>(portal.plane.side[0]),
                                         static_cast<int>(portal.plane.side[1]),
                                         static_cast<int>(portal.plane.side[2]),
                                         static_cast<int>(portal.plane.pad)));
                }
                else
                    target = portal.cellIndex;
                if (target >= cellCount)
                    badPortalCell++;
            }
            for (auto r = 0; r < static_cast<unsigned char>(cell.reflectionProbeCount); r++)
            {
                probes++;
                if (static_cast<unsigned char>(cell.reflectionProbes[r]) >= ProbeCount(world))
                    badProbe++;
            }
        }
        std::string text;
        for (const auto& [key, value] : stats)
            text += std::format("{}{}={}", text.empty() ? "" : " ", key, value);
        Line(game, map, "aabbTrees", text);
        std::map<long long, unsigned> cellsPerSurface;
        for (const auto count : surfaceCells)
            cellsPerSurface[count]++;
        Line(game, map, "cellsPerStaticSurface", Histogram(cellsPerSurface, 8));
        Line(game,
             map,
             "portals",
             std::format("portals={} badTargetCell={} vertices={} vertexCounts {} sidesMatchSignRule={} differ={} cellProbes={} badCellProbe={}",
                         portals,
                         badPortalCell,
                         portalVerts,
                         Histogram(portalVertexCounts, 8),
                         sidesMatch,
                         sidesDiffer,
                         probes,
                         badProbe));

        if constexpr (IS_IW3<World_t>)
        {
            auto bad = 0u;
            for (auto g = 0; g < world.cullGroupCount; g++)
            {
                const auto& group = world.dpvs.cullGroups[g];
                if (group.startSurfIndex + group.surfaceCount > static_cast<int>(world.dpvs.staticSurfaceCount))
                    bad++;
            }
            Line(game, map, "cullGroups", std::format("count={} bad={}", world.cullGroupCount, bad));
        }

        Line(game,
             map,
             "visData",
             std::format("smodelVisDataCount={} surfaceVisDataCount={} smodels={} staticSurfaces={}",
                         world.dpvs.smodelVisDataCount,
                         world.dpvs.surfaceVisDataCount,
                         world.dpvs.smodelCount,
                         world.dpvs.staticSurfaceCount));
        Line(game,
             map,
             "dynEnts",
             std::format("clientCount={},{} wordCount={},{}",
                         world.dpvsDyn.dynEntClientCount[0],
                         world.dpvsDyn.dynEntClientCount[1],
                         world.dpvsDyn.dynEntClientWordCount[0],
                         world.dpvsDyn.dynEntClientWordCount[1]));
    }

    template<typename World_t> void SurveySky(const std::string& game, const std::string& map, const World_t& world)
    {
        std::string text;
        const auto describe = [&](const int count, const int* starts, const auto* image, const char sampler)
        {
            std::map<long long, unsigned> sorts;
            auto bad = 0u, inStatic = 0u;
            for (auto i = 0; i < count; i++)
            {
                const auto s = static_cast<unsigned>(starts[i]);
                if (s >= world.surfaceCount)
                {
                    bad++;
                    continue;
                }
                inStatic += s < world.dpvs.staticSurfaceCount ? 1u : 0u;
                if (world.dpvs.surfaces[s].material)
                    sorts[world.dpvs.surfaces[s].material->info.sortKey]++;
            }
            return std::format("surfs={} bad={} inStatic={} sorts {} image={} sampler={:#x}",
                               count,
                               bad,
                               inStatic,
                               Histogram(sorts),
                               image && image->name ? image->name : "-",
                               static_cast<unsigned char>(sampler));
        };
        if constexpr (IS_IW3<World_t>)
            text = describe(world.skySurfCount, world.skyStartSurfs, world.skyImage, world.skySamplerState);
        else
        {
            text = std::format("skies={}", world.skyCount);
            for (auto i = 0; i < world.skyCount; i++)
                text += "; " + describe(world.skies[i].skySurfCount, world.skies[i].skyStartSurfs, world.skies[i].skyImage, world.skies[i].skySamplerState);
        }
        std::map<long long, unsigned> skySorted;
        auto skyMaterials = 0u;
        for (auto s = 0u; s < world.surfaceCount; s++)
        {
            const auto* material = world.dpvs.surfaces[s].material;
            if (material && material->info.sortKey == 5)
                skyMaterials++;
        }
        Line(game, map, "sky", std::format("{}; surfacesWithSortKey5={}", text, skyMaterials));
        const auto skyCheck = [&](const int count, const int* starts)
        {
            std::string line;
            for (auto i = 0; i < count; i++)
            {
                const auto s = static_cast<unsigned>(starts[i]);
                if (s >= world.dpvs.staticSurfaceCount)
                    continue;
                const auto sorted = world.dpvs.sortedSurfIndex[s];
                const auto* direct = world.dpvs.surfaces[s].material;
                const auto* viaSorted = world.dpvs.surfaces[sorted].material;
                line += std::format("start {} direct {} sort {} viaSorted {} sort {}; ",
                                    s,
                                    direct ? direct->info.name : "-",
                                    direct ? direct->info.sortKey : -1,
                                    viaSorted ? viaSorted->info.name : "-",
                                    viaSorted ? viaSorted->info.sortKey : -1);
            }
            for (auto t = 0u; t < world.surfaceCount; t++)
            {
                const auto* material = world.dpvs.surfaces[t].material;
                if (material && material->info.name && std::string(material->info.name).find("sky") != std::string::npos)
                    line += std::format(
                        "skyNamed {} at {} sort {} tris {}; ", material->info.name, t, material->info.sortKey, world.dpvs.surfaces[t].tris.triCount);
            }
            return line;
        };
        if constexpr (IS_IW3<World_t>)
            Line(game, map, "skyCheck", skyCheck(world.skySurfCount, world.skyStartSurfs));
        else if (world.skyCount)
            Line(game, map, "skyCheck", skyCheck(world.skies[0].skySurfCount, world.skies[0].skyStartSurfs));
    }

    template<typename World_t> void SurveyShadow(const std::string& game, const std::string& map, const World_t& world)
    {
        auto surfaces = 0u, models = 0u, badSurface = 0u, badModel = 0u, beyondStatic = 0u, nonEmptyLights = 0u;
        std::map<std::string, unsigned> shadowCasts;
        for (auto l = 0u; l < world.primaryLightCount; l++)
        {
            const auto& geometry = world.shadowGeom[l];
            if (geometry.surfaceCount || geometry.smodelCount)
                nonEmptyLights++;
            for (auto s = 0u; s < geometry.surfaceCount; s++)
            {
                surfaces++;
                if (geometry.sortedSurfIndex[s] >= world.surfaceCount)
                    badSurface++;
                else if (geometry.sortedSurfIndex[s] >= world.dpvs.staticSurfaceCount)
                    beyondStatic++;
                else
                {
                    const auto value = geometry.sortedSurfIndex[s];
                    const auto* direct = world.dpvs.surfaces[value].material;
                    const auto* viaSorted = world.dpvs.surfaces[world.dpvs.sortedSurfIndex[value]].material;
                    shadowCasts[std::format("direct{}", direct && (direct->info.gameFlags & 0x40) ? 1 : 0)]++;
                    shadowCasts[std::format("viaSorted{}", viaSorted && (viaSorted->info.gameFlags & 0x40) ? 1 : 0)]++;
                    if (s > 0 && geometry.sortedSurfIndex[s - 1] >= value)
                        shadowCasts["notAscending"]++;
                }
            }
            for (auto s = 0u; s < geometry.smodelCount; s++)
            {
                models++;
                if (geometry.smodelIndex[s] >= world.dpvs.smodelCount)
                    badModel++;
            }
        }
        Line(game, map, "shadowCasts", Histogram(shadowCasts));
        auto hulls = 0u, axes = 0u;
        for (auto l = 0u; l < world.primaryLightCount; l++)
        {
            hulls += world.lightRegion[l].hullCount;
            for (auto h = 0u; h < world.lightRegion[l].hullCount; h++)
                axes += world.lightRegion[l].hulls[h].axisCount;
        }
        Line(game,
             map,
             "shadowGeometry",
             std::format("lightsWithGeometry={} surfaceRefs={} badSurface={} beyondStatic={} smodelRefs={} badSmodel={} regionHulls={} regionAxes={}",
                         nonEmptyLights,
                         surfaces,
                         badSurface,
                         beyondStatic,
                         models,
                         badModel,
                         hulls,
                         axes));

        std::map<long long, unsigned> lights;
        auto beyond = 0u;
        for (auto s = 0u; s < world.surfaceCount; s++)
        {
            const auto light = Light(world.dpvs.surfaces[s]);
            lights[light]++;
            if (light >= world.primaryLightCount)
                beyond++;
        }
        Line(game, map, "surfaceLights", std::format("beyondCount={} histogram {}", beyond, Histogram(lights, 8)));
    }

    template<typename World_t> void SurveyStaticModels(const std::string& game, const std::string& map, const World_t& world)
    {
        const auto& dpvs = world.dpvs;
        std::map<long long, unsigned> flags, cull, handles, probes, lights, cache, skin;
        auto noModel = 0u, badProbe = 0u, badLight = 0u, nonUnitAxis = 0u;
        std::set<const void*> distinct;
        std::map<std::string, unsigned> cullClass;
        for (auto i = 0u; i < dpvs.smodelCount; i++)
        {
            const auto& draw = dpvs.smodelDrawInsts[i];
            flags[static_cast<unsigned char>(draw.flags)]++;
            if constexpr (IS_IW3<World_t>)
            {
                if (draw.cullDist <= 0.0f)
                    cullClass["nonPositive"]++;
                else if (draw.cullDist >= 65535.5f)
                    cullClass["beyond16"]++;
                else if (std::abs(draw.cullDist - std::round(draw.cullDist)) > 0.01f)
                    cullClass["fractional"]++;
                else
                    cullClass["integral"]++;
                cull[static_cast<long long>(std::lround(draw.cullDist))]++;
                cache[draw.smodelCacheIndex[0]]++;
            }
            else
            {
                const auto& inst = dpvs.smodelInsts[i];
                auto offset = 0.0f;
                for (auto a = 0; a < 3; a++)
                    offset = std::max(offset, std::abs(inst.lightingOrigin[a] - (inst.bounds.midPoint.v[a])));
                cullClass[offset < 0.01f ? "originAtCentre" : offset < 1.0f ? "originNearCentre" : "originElsewhere"]++;
                cull[draw.cullDist]++;
                cache[draw.cacheId[0]]++;
                skin[static_cast<unsigned char>(draw.firstMtlSkinIndex)]++;
            }
            handles[draw.lightingHandle]++;
            const auto probe = static_cast<unsigned char>(draw.reflectionProbeIndex);
            const auto light = static_cast<unsigned char>(draw.primaryLightIndex);
            probes[probe]++;
            lights[light]++;
            if (probe >= ProbeCount(world))
                badProbe++;
            if (light >= world.primaryLightCount)
                badLight++;
            if (!draw.model)
                noModel++;
            distinct.emplace(draw.model);
            for (auto r = 0; r < 3; r++)
            {
                const auto length = std::sqrt(draw.placement.axis[r][0] * draw.placement.axis[r][0] + draw.placement.axis[r][1] * draw.placement.axis[r][1]
                                              + draw.placement.axis[r][2] * draw.placement.axis[r][2]);
                if (std::fabs(length - 1.0f) > 0.001f)
                {
                    nonUnitAxis++;
                    break;
                }
            }
        }
        if constexpr (!IS_IW3<World_t>)
        {
            std::map<std::string, unsigned> ground;
            for (auto i = 0u; i < dpvs.smodelCount; i++)
            {
                const auto& draw = dpvs.smodelDrawInsts[i];
                ground[std::format("flag20_{}_ground_{}", (draw.flags & 0x20) ? 1 : 0, draw.groundLighting.packed ? 1 : 0)]++;
            }
            Line(game, map, "groundFlag", Histogram(ground));
        }
        Line(
            game,
            map,
            "smodelDraw",
            std::format("count={} models={} noModel={} badProbe={} badLight={} nonUnitAxis={} flags {} cullDist {} lightingHandle {} cache0 {} firstMtlSkin {}",
                        dpvs.smodelCount,
                        distinct.size(),
                        noModel,
                        badProbe,
                        badLight,
                        nonUnitAxis,
                        Histogram(flags),
                        Histogram(cull, 8),
                        Histogram(handles, 4),
                        Histogram(cache, 4),
                        Histogram(skin, 4)));
        Line(game, map, "smodelCullClass", Histogram(cullClass));
        Line(game, map, "smodelLights", Histogram(lights, 8));

        auto boundsHoldOrigin = 0u;
        for (auto i = 0u; i < dpvs.smodelCount; i++)
        {
            const auto& inst = dpvs.smodelInsts[i];
            const auto& origin = dpvs.smodelDrawInsts[i].placement.origin;
            float mins[3], maxs[3];
            if constexpr (IS_IW3<World_t>)
            {
                for (auto a = 0; a < 3; a++)
                {
                    mins[a] = inst.mins[a];
                    maxs[a] = inst.maxs[a];
                }
            }
            else
            {
                for (auto a = 0; a < 3; a++)
                {
                    mins[a] = inst.bounds.midPoint.v[a] - inst.bounds.halfSize.v[a];
                    maxs[a] = inst.bounds.midPoint.v[a] + inst.bounds.halfSize.v[a];
                }
            }
            auto inside = true;
            for (auto a = 0; a < 3; a++)
                inside = inside && origin[a] >= mins[a] - 0.01f && origin[a] <= maxs[a] + 0.01f;
            boundsHoldOrigin += inside ? 1u : 0u;
        }
        Line(game, map, "smodelBounds", std::format("boundsHoldPlacementOrigin={} of {}", boundsHoldOrigin, dpvs.smodelCount));
    }

    template<typename World_t> void SurveyMisc(const std::string& game, const std::string& map, const World_t& world)
    {
        auto nullMaterial = 0u;
        std::map<long long, unsigned> memory;
        for (auto i = 0; i < world.materialMemoryCount; i++)
        {
            if (!world.materialMemory[i].material)
                nullMaterial++;
            memory[world.materialMemory[i].memory > 0 ? 1 : world.materialMemory[i].memory]++;
        }
        std::set<const void*> surfaceMaterials;
        for (auto s = 0u; s < world.surfaceCount; s++)
            surfaceMaterials.emplace(world.dpvs.surfaces[s].material);
        auto memoryCoversSurfaces = 0u;
        for (const auto* material : surfaceMaterials)
        {
            for (auto i = 0; i < world.materialMemoryCount; i++)
            {
                if (world.materialMemory[i].material == material)
                {
                    memoryCoversSurfaces++;
                    break;
                }
            }
        }
        Line(game,
             map,
             "materialMemory",
             std::format("entries={} null={} memory {} surfaceMaterials={} covered={}",
                         world.materialMemoryCount,
                         nullMaterial,
                         Histogram(memory),
                         surfaceMaterials.size(),
                         memoryCoversSurfaces));
        Line(game,
             map,
             "sun",
             std::format("valid={} sprite={} flare={} outdoorImage={} checksum={:#x}",
                         world.sun.hasValidData,
                         world.sun.spriteMaterial && world.sun.spriteMaterial->info.name ? world.sun.spriteMaterial->info.name : "-",
                         world.sun.flareMaterial && world.sun.flareMaterial->info.name ? world.sun.flareMaterial->info.name : "-",
                         world.outdoorImage && world.outdoorImage->name ? world.outdoorImage->name : "-",
                         world.checksum));
        if constexpr (IS_IW3<World_t>)
        {
            Line(game,
                 map,
                 "iw3Only",
                 std::format("sunPrimaryLightIndex={} sunParse.name={} sunLight={} cullGroupCount={} cellBitsCount={} sunColorFromBsp={} {} {}",
                             world.sunPrimaryLightIndex,
                             world.sunParse.name,
                             world.sunLight ? std::format("type {} def {}",
                                                          static_cast<int>(world.sunLight->type),
                                                          world.sunLight->def && world.sunLight->def->name ? world.sunLight->def->name : "-")
                                            : "-",
                             world.cullGroupCount,
                             world.cellBitsCount,
                             world.sunColorFromBsp[0],
                             world.sunColorFromBsp[1],
                             world.sunColorFromBsp[2]));
        }
        else
        {
            Line(game,
                 map,
                 "iw4Only",
                 std::format("lastSun={} sortKeyLitDecal={} sortKeyEffectDecal={} sortKeyEffectAuto={} sortKeyDistortion={} mapVtxChecksum={:#x} "
                             "heroOnlyLights={} fogTypesAllowed={} overridePrimary={} overrideSecondary={}",
                             world.lastSunPrimaryLightIndex,
                             world.sortKeyLitDecal,
                             world.sortKeyEffectDecal,
                             world.sortKeyEffectAuto,
                             world.sortKeyDistortion,
                             world.mapVtxChecksum,
                             world.heroOnlyLightCount,
                             static_cast<int>(world.fogTypesAllowed),
                             world.draw.lightmapOverridePrimary ? "set" : "-",
                             world.draw.lightmapOverrideSecondary ? "set" : "-"));
        }
    }

    template<typename World_t> void SurveyWorld(const std::string& game, const std::string& map, const World_t& world)
    {
        SurveyGeometry(game, map, world);
        SurveyOrdering(game, map, world);
        SurveyModels(game, map, world);
        SurveyVisibility(game, map, world);
        SurveySky(game, map, world);
        SurveyShadow(game, map, world);
        SurveyStaticModels(game, map, world);
        SurveyMisc(game, map, world);
    }
} // namespace

template<typename World_t, typename ClipMap_t>
void SurveyDynamicEntities(const std::string& game, const std::string& map, const World_t& world, const ClipMap_t* clipMap)
{
    if (!clipMap)
        return;
    std::string text;
    for (auto i = 0u; i < 2u; i++)
    {
        const auto count = static_cast<unsigned>(clipMap->dynEntCount[i]);
        text += std::format("list{}: clip={} gfxClients={} gfxWords={} wordsOfClip={} ",
                            i,
                            count,
                            world.dpvsDyn.dynEntClientCount[i],
                            world.dpvsDyn.dynEntClientWordCount[i],
                            (count + 31u) / 32u);
    }
    std::cout << std::format("GFXWORLD\t{}\t{}\tdynEntRelation\t{}\n", game, map, text);
}

void SurveyFxWorld(const std::string& map, const IW4::FxWorld& fxWorld, const IW4::GfxWorld* world, const IW4::clipMap_t* clipMap)
{
    const auto& glass = fxWorld.glassSys;
    auto glassBrushes = 0u;
    if (clipMap)
    {
        for (auto i = 0u; i < clipMap->numBrushes; i++)
            glassBrushes += clipMap->brushes[i].glassPieceIndex ? 1u : 0u;
    }
    std::set<std::string> materials;
    for (auto i = 0u; i < glass.defCount; i++)
    {
        if (glass.defs[i].material)
            materials.emplace(glass.defs[i].material->info.name);
    }
    auto lightingHandles = 0u;
    for (auto i = 0u; i < glass.initPieceCount; i++)
        lightingHandles += glass.lightingHandles[i] ? 1u : 0u;
    std::cout << std::format(
        "GFXWORLD\tiw4\t{}\tfxWorld\tdefs={} pieceLimit={} pieceWords={} initPieces={} cellCount={} gfxCells={} geoDataLimit={} geoDataCount={} "
        "initGeoData={} initCount={} materials={} nonZeroLightingHandles={} glassBrushes={} time={} activePieces={}\n",
        map,
        glass.defCount,
        glass.pieceLimit,
        glass.pieceWordCount,
        glass.initPieceCount,
        glass.cellCount,
        world ? world->dpvsPlanes.cellCount : -1,
        glass.geoDataLimit,
        glass.geoDataCount,
        glass.initGeoDataCount,
        static_cast<int>(glass.initCount),
        materials.size(),
        lightingHandles,
        glassBrushes,
        glass.time,
        glass.activePieceCount);
}

TEST_CASE("Stock world render structures", "[.stock][survey][world][gfxworld]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    for (const auto& [game, root] : {
             std::pair{"iw3", root3},
             std::pair{"iw4", root4}
    })
    {
        const auto directory = fs::path(root) / "zone" / "english";
        for (const auto& map : MapNames(directory))
        {
            const auto zone = LoadStockZone(directory, map);
            if (std::string(game) == "iw3")
            {
                const IW3::clipMap_t* clipMap = nullptr;
                for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
                    clipMap = asset->IsReference() ? clipMap : asset->Asset();
                for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetGfxWorld>())
                {
                    if (asset->IsReference())
                        continue;
                    SurveyWorld(game, map, *asset->Asset());
                    SurveyDynamicEntities(game, map, *asset->Asset(), clipMap);
                }
            }
            else
            {
                const IW4::clipMap_t* clipMap = nullptr;
                for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetClipMapMp>())
                    clipMap = asset->IsReference() ? clipMap : asset->Asset();
                const IW4::GfxWorld* gfxWorld = nullptr;
                for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGfxWorld>())
                {
                    if (asset->IsReference())
                        continue;
                    gfxWorld = asset->Asset();
                    SurveyWorld(game, map, *asset->Asset());
                    SurveyDynamicEntities(game, map, *asset->Asset(), clipMap);
                }
                for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetFxWorld>())
                {
                    if (!asset->IsReference())
                        SurveyFxWorld(map, *asset->Asset(), gfxWorld, clipMap);
                }
            }
        }
    }
}
