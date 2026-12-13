#include "D3DBspDumperIW3.h"

#include "Game/IW3/CommonIW3.h"
#include "Game/IW3/Maps/D3DBspCommonIW3.h"
#include "Game/IW3/Maps/D3DBspLeafBrushIW3.h"
#include "Game/IW3/Maps/D3DBspMathIW3.h"
#include "Game/IW3/Maps/SunIW3.h"
#include "Utils/Logging/Log.h"
#include "Utils/StreamUtils.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace IW3;

namespace
{
    using enum IW3::d3dbsp::LumpType;

    struct BspLump
    {
        IW3::d3dbsp::LumpType id;
        std::vector<std::byte> data;
    };

    struct IntBounds
    {
        int32_t mins[3];
        int32_t maxs[3];
    };

    constexpr auto REFLECTION_PROBE_PIXEL_SIZE = 4uz;
    constexpr auto REFLECTION_PROBE_RAW_DATA_SIZE = 0x1FFF8uz;
    constexpr auto REFLECTION_PROBE_NAME_SIZE = 64uz;
    constexpr auto LIGHTMAP_PRIMARY_RAW_PAGE_SIZE = 0x100000uz;
    constexpr auto LIGHTMAP_SECONDARY_RAW_PAGE_SIZE = 0x200000uz;
    constexpr auto LIGHTMAP_PRIMARY_RAW_WIDTH = 1024u;
    constexpr auto LIGHTMAP_PRIMARY_RAW_HEIGHT = 1024u;
    constexpr auto LIGHTMAP_SECONDARY_RAW_WIDTH = 512u;
    constexpr auto LIGHTMAP_SECONDARY_RAW_HEIGHT = 1024u;
    constexpr auto LIGHTMAP_SECONDARY_HALF_HEIGHT = LIGHTMAP_SECONDARY_RAW_HEIGHT / 2u;
    constexpr auto LIGHTMAP_SECONDARY_PIXEL_SIZE = 4u;
    constexpr auto SKY_LIGHTMAP_INDEX = 31u;
    constexpr auto PI = 3.14159265358979323846;
    constexpr auto INVALID_STATIC_MODEL_INDEX = std::numeric_limits<size_t>::max();

    struct LightmapPageLayout
    {
        std::vector<unsigned> firstRawPage;
        std::vector<unsigned> pageCount;
        std::vector<unsigned> wideCount;
        std::vector<unsigned> highCount;
        std::vector<std::vector<unsigned>> rawPageForPackedSlot;
        std::vector<std::vector<unsigned>> packedSlotForRawPage;
        unsigned rawPageCount;
    };

    struct SurfaceLightmapRemap
    {
        uint8_t rawLightmapIndex;
        unsigned lightmapIndex;
        unsigned packedSlot;
        unsigned wideCount;
        unsigned highCount;
    };

    struct VertexLightmapRemap
    {
        unsigned packedSlot;
        unsigned wideCount;
        unsigned highCount;
        bool valid;
    };

    [[nodiscard]] size_t PositiveCount(const int value)
    {
        return value > 0 ? static_cast<size_t>(value) : 0uz;
    }

    [[nodiscard]] size_t PositiveCount(const unsigned value)
    {
        return static_cast<size_t>(value);
    }

    [[nodiscard]] std::string_view BaseName(const char* value)
    {
        if (!value)
            return {};

        auto result = std::string_view(value);
        const auto lastSlash = result.find_last_of("/\\");
        if (lastSlash != std::string_view::npos)
            result.remove_prefix(lastSlash + 1uz);

        // A leading comma marks a fastfile reference asset. Raw BSP material
        // names store the target name, so ",$default" must match "$default".
        if (result.starts_with(','))
            result.remove_prefix(1uz);

        return result;
    }

    [[nodiscard]] bool MaterialNameMatches(const std::string_view rawName, const std::string_view assetName)
    {
        if (rawName == assetName)
            return true;

        // Runtime default material assets use explicit names, but raw d3dbsp stores the shared "$default" material.
        return rawName == "$default" && (assetName == "$default2d" || assetName == "$default3d");
    }

    template<typename T> void Append(std::vector<std::byte>& out, const T& value)
    {
        const auto* bytes = reinterpret_cast<const std::byte*>(&value);
        out.insert(out.end(), bytes, bytes + sizeof(T));
    }

    [[nodiscard]] uint8_t ClampToByte(const int value)
    {
        return static_cast<uint8_t>(std::clamp(value, 0, 255));
    }

    [[nodiscard]] uint8_t Byte(const char value)
    {
        return static_cast<uint8_t>(static_cast<unsigned char>(value));
    }

    void AppendBytes(std::vector<std::byte>& out, const void* data, const size_t size)
    {
        if (!data || size == 0)
            return;

        const auto* bytes = static_cast<const std::byte*>(data);
        out.insert(out.end(), bytes, bytes + size);
    }

    [[nodiscard]] std::vector<std::byte> RawBytes(const void* data, const size_t size)
    {
        std::vector<std::byte> out;
        if (data && size > 0)
            out.reserve(size);

        AppendBytes(out, data, size);
        return out;
    }

    void WriteBytesAt(std::vector<std::byte>& out, const size_t offset, const void* data, const size_t size)
    {
        if (!data || size == 0)
            return;

        assert(offset + size <= out.size());
        const auto* bytes = static_cast<const std::byte*>(data);
        std::copy_n(bytes, size, out.data() + offset);
    }

    template<typename T> void WriteAt(std::vector<std::byte>& out, const size_t offset, const T& value)
    {
        WriteBytesAt(out, offset, &value, sizeof(T));
    }

    void MarkMaterialUsedByBrush(std::vector<uint8_t>& usedMaterials, const unsigned materialIndex)
    {
        if (materialIndex < usedMaterials.size())
            usedMaterials[materialIndex] = 1u;
    }

    void MarkMaterialUsedByBrush(std::vector<uint8_t>& usedMaterials, const int materialIndex)
    {
        if (materialIndex >= 0)
            MarkMaterialUsedByBrush(usedMaterials, static_cast<unsigned>(materialIndex));
    }

    [[nodiscard]] std::vector<uint8_t> BuildBrushMaterialUsage(const clipMap_t& clipMap)
    {
        std::vector<uint8_t> usedMaterials(PositiveCount(clipMap.numMaterials), 0u);

        for (auto brushIndex = 0uz; brushIndex < clipMap.numBrushes; brushIndex++)
        {
            const auto& brush = clipMap.brushes[brushIndex];

            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                for (auto side = 0uz; side < 2uz; side++)
                    MarkMaterialUsedByBrush(usedMaterials, brush.axialMaterialNum[side][axis]);
            }

            for (auto sideIndex = 0uz; sideIndex < brush.numsides; sideIndex++)
                MarkMaterialUsedByBrush(usedMaterials, brush.sides[sideIndex].materialNum);
        }

        return usedMaterials;
    }

    [[nodiscard]] int ReconstructRawMaterialContents(const int contents, const bool usedByBrush)
    {
        if (!usedByBrush || contents == 0)
            return contents;

        // linker_pc loads BSP material contents as rawContents & 0xdffffffb.
        // That also strips a raw decal bit (0x4), but the important collision
        // bit here is the raw-only 0x20000000 brush marker. If we write the
        // already-masked runtime value back out, relinking the dumped BSP loses
        // solid/clip contents because brush contents are recomputed from this
        // material table.
        return static_cast<int>(static_cast<unsigned>(contents) | IW3::d3dbsp::RAW_BSP_BRUSH_CONTENT_MARKER);
    }

    [[nodiscard]] const GfxImageLoadDef* LoadDefForTexture(const GfxTexture* textures, const size_t index)
    {
        return textures ? textures[index].loadDef : nullptr;
    }

    [[nodiscard]] const GfxImageLoadDef* LoadDefForImage(const GfxImage* image)
    {
        return image ? image->texture.loadDef : nullptr;
    }

    [[nodiscard]] const char* NameOf(const XModel* value)
    {
        if (!value || !value->name)
            return nullptr;

        // A leading comma marks a fastfile reference asset. Raw map entity text
        // needs the real xmodel name, otherwise Radiant looks for ",model".
        return value->name[0] == ',' ? &value->name[1] : value->name;
    }

    [[nodiscard]] const char* NameOf(const FxEffectDef* value)
    {
        if (!value || !value->name)
            return nullptr;

        return value->name[0] == ',' ? &value->name[1] : value->name;
    }

    [[nodiscard]] const char* NameOf(const PhysPreset* value)
    {
        if (!value || !value->name)
            return nullptr;

        return value->name[0] == ',' ? &value->name[1] : value->name;
    }

    template<typename T> [[nodiscard]] bool TryPointerIndex(const T* base, const size_t count, const T* value, size_t& index)
    {
        if (!base || !value || count == 0)
            return false;

        const auto baseAddress = reinterpret_cast<uintptr_t>(base);
        const auto valueAddress = reinterpret_cast<uintptr_t>(value);
        const auto endAddress = baseAddress + count * sizeof(T);

        if (valueAddress < baseAddress || valueAddress >= endAddress)
            return false;

        const auto offset = valueAddress - baseAddress;
        if (offset % sizeof(T) != 0)
            return false;

        index = offset / sizeof(T);
        return true;
    }

    template<typename T> [[nodiscard]] size_t PointerIndex(const T* base, const size_t count, const T* value)
    {
        auto index = 0uz;
        return TryPointerIndex(base, count, value, index) ? index : 0uz;
    }

    [[nodiscard]] size_t FindLeafBrushRange(
        const LeafBrush* leafBrushes, const size_t leafBrushCount, const LeafBrush* nodeBrushes, const size_t nodeBrushCount, const size_t searchStart)
    {
        if (!leafBrushes || !nodeBrushes || nodeBrushCount == 0 || nodeBrushCount > leafBrushCount)
            return leafBrushCount;

        const auto matchAt = [leafBrushes, nodeBrushes, nodeBrushCount](const size_t index)
        {
            return std::equal(nodeBrushes, nodeBrushes + nodeBrushCount, leafBrushes + index);
        };

        for (auto i = std::min(searchStart, leafBrushCount); i + nodeBrushCount <= leafBrushCount; i++)
        {
            if (matchAt(i))
                return i;
        }

        // Fall back to a full scan for unusual cases where the raw leafbrush
        // ranges are not monotonic. The normal linker layout is monotonic, so
        // starting at the running cursor avoids picking earlier duplicate
        // one-brush ranges when OAT-built fastfiles contain copied node arrays.
        for (auto i = 0uz; i < std::min(searchStart, leafBrushCount); i++)
        {
            if (i + nodeBrushCount <= leafBrushCount && matchAt(i))
                return i;
        }

        return leafBrushCount;
    }

    struct LeafBrushRange
    {
        size_t first = std::numeric_limits<size_t>::max();
        size_t end = 0uz;
        bool valid = false;
    };

    void IncludeLeafBrushRange(LeafBrushRange& range, const size_t first, const size_t count)
    {
        if (count == 0uz)
            return;

        range.first = std::min(range.first, first);
        range.end = std::max(range.end, first + count);
        range.valid = true;
    }

    [[nodiscard]] bool CollectLeafBrushRange_r(const clipMap_t& clipMap, const size_t nodeIndex, LeafBrushRange& range, const size_t depth = 0uz)
    {
        if (!clipMap.leafbrushNodes || nodeIndex >= clipMap.leafbrushNodesCount || depth > clipMap.leafbrushNodesCount)
            return false;

        const auto& node = clipMap.leafbrushNodes[nodeIndex];
        if (node.leafBrushCount > 0)
        {
            auto brushesIndex = 0uz;
            if (!TryPointerIndex(clipMap.leafbrushes, clipMap.numLeafBrushes, node.data.leaf.brushes, brushesIndex))
                return false;

            IncludeLeafBrushRange(range, brushesIndex, static_cast<size_t>(node.leafBrushCount));
            return true;
        }

        if (node.leafBrushCount < 0 && !CollectLeafBrushRange_r(clipMap, nodeIndex + 1uz, range, depth + 1uz))
            return false;

        for (auto side = 0uz; side < 2uz; side++)
        {
            const auto childOffset = node.data.children.childOffset[side];
            if (childOffset == 0u || !CollectLeafBrushRange_r(clipMap, nodeIndex + childOffset, range, depth + 1uz))
                return false;
        }

        return true;
    }

    [[nodiscard]] bool CollectLeafBrushes_r(const clipMap_t& clipMap, const size_t nodeIndex, std::vector<LeafBrush>& brushes, const size_t depth = 0uz)
    {
        if (!clipMap.leafbrushNodes || nodeIndex >= clipMap.leafbrushNodesCount || depth > clipMap.leafbrushNodesCount)
            return false;

        const auto& node = clipMap.leafbrushNodes[nodeIndex];
        if (node.leafBrushCount > 0)
        {
            if (!node.data.leaf.brushes)
                return false;

            brushes.insert(brushes.end(), node.data.leaf.brushes, node.data.leaf.brushes + node.leafBrushCount);
            return true;
        }

        if (node.leafBrushCount < 0 && !CollectLeafBrushes_r(clipMap, nodeIndex + 1uz, brushes, depth + 1uz))
            return false;

        for (auto side = 0uz; side < 2uz; side++)
        {
            const auto childOffset = node.data.children.childOffset[side];
            if (childOffset == 0u || !CollectLeafBrushes_r(clipMap, nodeIndex + childOffset, brushes, depth + 1uz))
                return false;
        }

        return true;
    }

    [[nodiscard]] std::vector<std::byte> BuildMaterials(const clipMap_t& clipMap)
    {
        std::vector<std::byte> out;
        out.reserve(static_cast<size_t>(clipMap.numMaterials) * 72uz);
        const auto brushMaterialUsage = BuildBrushMaterialUsage(clipMap);

        for (auto i = 0uz; i < clipMap.numMaterials; i++)
        {
            const auto& material = clipMap.materials[i];
            const auto contentFlags = ReconstructRawMaterialContents(material.contentFlags, brushMaterialUsage[i] != 0u);
            AppendBytes(out, material.material, sizeof(material.material));
            Append(out, material.surfaceFlags);
            Append(out, contentFlags);
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildPlanes(const clipMap_t& clipMap)
    {
        std::vector<std::byte> out;
        out.reserve(PositiveCount(clipMap.planeCount) * 16uz);

        for (auto i = 0uz; i < PositiveCount(clipMap.planeCount); i++)
        {
            const auto& plane = clipMap.planes[i];
            AppendBytes(out, plane.normal, sizeof(plane.normal));
            Append(out, plane.dist);
        }

        return out;
    }

    [[nodiscard]] uint32_t PlaneIndex(const clipMap_t& clipMap, const cplane_s* plane)
    {
        return static_cast<uint32_t>(PointerIndex(clipMap.planes, PositiveCount(clipMap.planeCount), plane));
    }

    [[nodiscard]] std::vector<std::byte> BuildBrushSideData(const clipMap_t& clipMap)
    {
        std::vector<std::byte> out;

        for (auto brushIndex = 0uz; brushIndex < clipMap.numBrushes; brushIndex++)
        {
            const auto& brush = clipMap.brushes[brushIndex];

            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                for (auto side = 0uz; side < 2uz; side++)
                {
                    const auto dist = side == 0uz ? brush.mins[axis] : brush.maxs[axis];
                    const auto materialIndex = static_cast<uint32_t>(brush.axialMaterialNum[side][axis]);
                    Append(out, dist);
                    Append(out, materialIndex);
                }
            }

            for (auto sideIndex = 0uz; sideIndex < brush.numsides; sideIndex++)
            {
                const auto& side = brush.sides[sideIndex];
                Append(out, PlaneIndex(clipMap, side.plane));
                Append(out, side.materialNum);
            }
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildBrushEdgeCounts(const clipMap_t& clipMap)
    {
        std::vector<std::byte> out;

        for (auto brushIndex = 0uz; brushIndex < clipMap.numBrushes; brushIndex++)
        {
            const auto& brush = clipMap.brushes[brushIndex];

            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                for (auto side = 0uz; side < 2uz; side++)
                    Append(out, brush.edgeCount[side][axis]);
            }

            for (auto sideIndex = 0uz; sideIndex < brush.numsides; sideIndex++)
                Append(out, brush.sides[sideIndex].edgeCount);
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildBrushEdges(const clipMap_t& clipMap)
    {
        return RawBytes(clipMap.brushEdges, static_cast<size_t>(clipMap.numBrushEdges) * sizeof(cbrushedge_t));
    }

    [[nodiscard]] std::vector<std::byte> BuildBrushHeaders(const clipMap_t& clipMap)
    {
        std::vector<std::byte> out;
        out.reserve(static_cast<size_t>(clipMap.numBrushes) * 4uz);

        for (auto brushIndex = 0uz; brushIndex < clipMap.numBrushes; brushIndex++)
        {
            const auto& brush = clipMap.brushes[brushIndex];
            const auto sideCount = static_cast<uint16_t>(brush.numsides + 6u);
            const auto materialIndex = static_cast<uint16_t>(brush.axialMaterialNum[0][0]);
            Append(out, sideCount);
            Append(out, materialIndex);
        }

        return out;
    }

    void AssignSubtreeLeafCells_r(const clipMap_t& clipMap, const int child, const int32_t cellIndex, std::vector<int32_t>& cells, const size_t depth)
    {
        if (child < 0)
        {
            const auto leafIndex = static_cast<size_t>(-1 - child);
            if (leafIndex < cells.size())
                cells[leafIndex] = cellIndex;
            return;
        }

        if (static_cast<size_t>(child) >= PositiveCount(clipMap.numNodes) || depth > PositiveCount(clipMap.numNodes))
            return;

        const auto& node = clipMap.nodes[child];
        AssignSubtreeLeafCells_r(clipMap, node.children[0], cellIndex, cells, depth + 1uz);
        AssignSubtreeLeafCells_r(clipMap, node.children[1], cellIndex, cells, depth + 1uz);
    }

    void AssignLeafCells_r(
        const clipMap_t& clipMap, const GfxWorld& world, const int child, const size_t streamIndex, std::vector<int32_t>& cells, const size_t depth)
    {
        if (streamIndex >= PositiveCount(world.nodeCount) || depth > PositiveCount(clipMap.numNodes))
            return;

        const auto value = static_cast<int>(world.dpvsPlanes.nodes[streamIndex]);
        if (value <= world.dpvsPlanes.cellCount)
        {
            AssignSubtreeLeafCells_r(clipMap, child, value - 1, cells, 0uz);
            return;
        }

        if (child < 0 || static_cast<size_t>(child) >= PositiveCount(clipMap.numNodes) || streamIndex + 1uz >= PositiveCount(world.nodeCount))
            return;

        const auto& node = clipMap.nodes[child];
        AssignLeafCells_r(clipMap, world, node.children[0], streamIndex + 2uz, cells, depth + 1uz);
        AssignLeafCells_r(clipMap, world, node.children[1], streamIndex + world.dpvsPlanes.nodes[streamIndex + 1uz], cells, depth + 1uz);
    }

    [[nodiscard]] std::vector<std::optional<int32_t>> LeafCellIndices(const clipMap_t& clipMap, const GfxWorld* world)
    {
        std::vector<std::optional<int32_t>> result(clipMap.numLeafs);
        if (!world || !world->dpvsPlanes.nodes || world->nodeCount <= 0 || clipMap.numNodes <= 0)
            return result;

        constexpr auto UNKNOWN = std::numeric_limits<int32_t>::min();
        std::vector<int32_t> cells(clipMap.numLeafs, UNKNOWN);
        AssignLeafCells_r(clipMap, *world, 0, 0uz, cells, 0uz);
        for (auto leafIndex = 0uz; leafIndex < cells.size(); leafIndex++)
        {
            if (cells[leafIndex] != UNKNOWN)
                result[leafIndex] = cells[leafIndex];
        }

        return result;
    }

    [[nodiscard]] std::vector<std::byte> BuildClipLeafs(const clipMap_t& clipMap, const GfxWorld* world)
    {
        const auto leafCells = LeafCellIndices(clipMap, world);

        std::vector<std::byte> out;
        out.reserve(static_cast<size_t>(clipMap.numLeafs) * 24uz);

        auto runningFirstLeafBrush = 0;

        for (auto leafIndex = 0uz; leafIndex < clipMap.numLeafs; leafIndex++)
        {
            const auto& leaf = clipMap.leafs[leafIndex];
            const auto* leafBrushNode = leaf.leafBrushNode >= 0 && static_cast<unsigned>(leaf.leafBrushNode) < clipMap.leafbrushNodesCount
                                            ? &clipMap.leafbrushNodes[leaf.leafBrushNode]
                                            : nullptr;
            auto leafBrushCount = 0;
            auto firstLeafBrush = runningFirstLeafBrush;
            if (leafBrushNode)
            {
                auto recoveredRange = LeafBrushRange{};

                // linker_pc partitions each raw leaf brush range into a small
                // runtime tree. The raw BSP still wants the original contiguous
                // range, so flatten terminal leaf nodes back to their min/max
                // span inside clipMap.leafbrushes.
                if (CollectLeafBrushRange_r(clipMap, static_cast<size_t>(leaf.leafBrushNode), recoveredRange) && recoveredRange.valid)
                {
                    firstLeafBrush = static_cast<int32_t>(recoveredRange.first);
                    leafBrushCount = static_cast<int32_t>(recoveredRange.end - recoveredRange.first);
                }
                else
                {
                    std::vector<LeafBrush> recoveredBrushes;
                    if (CollectLeafBrushes_r(clipMap, static_cast<size_t>(leaf.leafBrushNode), recoveredBrushes) && !recoveredBrushes.empty())
                    {
                        const auto brushesIndex = FindLeafBrushRange(clipMap.leafbrushes,
                                                                     clipMap.numLeafBrushes,
                                                                     recoveredBrushes.data(),
                                                                     recoveredBrushes.size(),
                                                                     static_cast<size_t>(runningFirstLeafBrush));

                        if (brushesIndex < clipMap.numLeafBrushes)
                        {
                            firstLeafBrush = static_cast<int32_t>(brushesIndex);
                            leafBrushCount = static_cast<int32_t>(recoveredBrushes.size());
                        }
                    }
                }
            }

            // The raw leaf record carries the cluster/cell assignment even for
            // leaves that also reference brushes. Recomputing this from brush
            // count makes valid source leaves look solid to Radiant.
            const auto cluster = static_cast<int32_t>(leaf.cluster);
            const auto cellIndex = leafCells[leafIndex].value_or(cluster >= 0 ? 0 : -1);

            Append(out, cluster);
            Append(out, static_cast<int32_t>(leaf.firstCollAabbIndex));
            Append(out, static_cast<int32_t>(leaf.collAabbCount));
            Append(out, firstLeafBrush);
            Append(out, leafBrushCount);
            Append(out, cellIndex);

            runningFirstLeafBrush = firstLeafBrush + leafBrushCount;
        }

        return out;
    }

    [[nodiscard]] int32_t BoundsMinToInt(const float value)
    {
        return static_cast<int32_t>(std::floor(value)) - 8;
    }

    [[nodiscard]] int32_t BoundsMaxToInt(const float value)
    {
        return static_cast<int32_t>(std::ceil(value)) + 8;
    }

    [[nodiscard]] IntBounds RootClipNodeBounds(const clipMap_t& clipMap, const GfxWorld& world)
    {
        const auto* mins = world.modelCount > 0 && world.models          ? world.models[0].bounds[0]
                           : clipMap.numSubModels > 0 && clipMap.cmodels ? clipMap.cmodels[0].mins
                                                                         : nullptr;
        const auto* maxs = world.modelCount > 0 && world.models          ? world.models[0].bounds[1]
                           : clipMap.numSubModels > 0 && clipMap.cmodels ? clipMap.cmodels[0].maxs
                                                                         : nullptr;

        IntBounds result{};
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            result.mins[axis] = mins ? BoundsMinToInt(mins[axis]) : 0;
            result.maxs[axis] = maxs ? BoundsMaxToInt(maxs[axis]) : 0;
        }

        return result;
    }

    [[nodiscard]] unsigned PlaneAxis(const cplane_s& plane)
    {
        if (plane.type <= 2)
            return plane.type;

        auto axis = 0u;
        auto largestComponent = std::abs(plane.normal[0]);
        for (auto i = 1u; i < 3u; i++)
        {
            const auto component = std::abs(plane.normal[i]);
            if (component > largestComponent)
            {
                largestComponent = component;
                axis = i;
            }
        }

        return axis;
    }

    void AssignClipNodeBounds(
        const clipMap_t& clipMap, std::vector<IntBounds>& bounds, std::vector<bool>& visited, const int nodeIndex, const IntBounds& nodeBounds)
    {
        if (nodeIndex < 0 || static_cast<size_t>(nodeIndex) >= bounds.size() || visited[nodeIndex])
            return;

        visited[nodeIndex] = true;
        bounds[nodeIndex] = nodeBounds;

        const auto& node = clipMap.nodes[nodeIndex];
        const auto planeIndex = PointerIndex(clipMap.planes, PositiveCount(clipMap.planeCount), node.plane);
        if (planeIndex >= PositiveCount(clipMap.planeCount))
            return;

        const auto& plane = clipMap.planes[planeIndex];
        const auto axis = PlaneAxis(plane);
        const auto dist = static_cast<int32_t>(std::lround(plane.dist));

        auto frontBounds = nodeBounds;
        auto backBounds = nodeBounds;
        frontBounds.mins[axis] = dist;
        backBounds.maxs[axis] = dist;

        AssignClipNodeBounds(clipMap, bounds, visited, node.children[0], frontBounds);
        AssignClipNodeBounds(clipMap, bounds, visited, node.children[1], backBounds);
    }

    [[nodiscard]] std::vector<std::byte> BuildClipNodes(const clipMap_t& clipMap, const GfxWorld& world)
    {
        const auto nodeCount = PositiveCount(clipMap.numNodes);
        std::vector<IntBounds> bounds(nodeCount);
        std::vector<bool> visited(nodeCount);

        if (nodeCount > 0)
            AssignClipNodeBounds(clipMap, bounds, visited, 0, RootClipNodeBounds(clipMap, world));

        std::vector<std::byte> out;
        out.reserve(nodeCount * 36uz);

        for (auto nodeIndex = 0uz; nodeIndex < nodeCount; nodeIndex++)
        {
            const auto& node = clipMap.nodes[nodeIndex];
            const auto planeIndex = static_cast<int32_t>(PointerIndex(clipMap.planes, PositiveCount(clipMap.planeCount), node.plane));
            Append(out, planeIndex);
            Append(out, static_cast<int32_t>(node.children[0]));
            Append(out, static_cast<int32_t>(node.children[1]));
            AppendBytes(out, bounds[nodeIndex].mins, sizeof(bounds[nodeIndex].mins));
            AppendBytes(out, bounds[nodeIndex].maxs, sizeof(bounds[nodeIndex].maxs));
        }

        return out;
    }

    bool CollectLeafBrushSubtree_r(const clipMap_t& clipMap, const size_t nodeIndex, std::vector<LeafBrush>& out, const size_t depth = 0uz)
    {
        if (nodeIndex >= clipMap.leafbrushNodesCount || depth > clipMap.leafbrushNodesCount)
            return false;

        const auto& node = clipMap.leafbrushNodes[nodeIndex];
        if (node.leafBrushCount > 0)
        {
            if (!node.data.leaf.brushes)
                return false;

            out.insert(out.end(), node.data.leaf.brushes, node.data.leaf.brushes + node.leafBrushCount);
            return true;
        }

        if (node.leafBrushCount < 0 && !CollectLeafBrushSubtree_r(clipMap, nodeIndex + 1uz, out, depth + 1uz))
            return false;

        for (const auto childOffset : node.data.children.childOffset)
        {
            if (childOffset == 0u || !CollectLeafBrushSubtree_r(clipMap, nodeIndex + childOffset, out, depth + 1uz))
                return false;
        }

        return true;
    }

    [[nodiscard]] std::optional<LeafBrush> SplitGeneratorBrush(const clipMap_t& clipMap, const cLeafBrushNode_s& node, const std::vector<LeafBrush>& brushes)
    {
        const auto axis = static_cast<size_t>(node.axis);
        for (const auto brushIndex : brushes)
        {
            const auto& brush = clipMap.brushes[brushIndex];
            if (brush.mins[axis] == node.data.children.dist || brush.maxs[axis] == node.data.children.dist)
                return brushIndex;
        }

        return std::nullopt;
    }

    bool AppendGeneratorFirstOrder_r(
        const clipMap_t& clipMap, const size_t nodeIndex, std::vector<LeafBrush>& out, std::vector<bool>& used, const size_t depth = 0uz)
    {
        if (nodeIndex >= clipMap.leafbrushNodesCount || depth > clipMap.leafbrushNodesCount)
            return false;

        const auto& node = clipMap.leafbrushNodes[nodeIndex];
        const auto append = [&out, &used](const LeafBrush brushIndex)
        {
            if (!used[brushIndex])
            {
                used[brushIndex] = true;
                out.emplace_back(brushIndex);
            }
        };

        if (node.leafBrushCount > 0)
        {
            for (auto i = 0; i < node.leafBrushCount; i++)
                append(node.data.leaf.brushes[i]);

            return true;
        }

        std::vector<LeafBrush> subtree;
        if (!CollectLeafBrushSubtree_r(clipMap, nodeIndex, subtree, depth))
            return false;

        if (const auto generator = SplitGeneratorBrush(clipMap, node, subtree))
            append(*generator);

        if (node.leafBrushCount < 0 && !AppendGeneratorFirstOrder_r(clipMap, nodeIndex + 1uz, out, used, depth + 1uz))
            return false;

        for (const auto childOffset : node.data.children.childOffset)
        {
            if (childOffset == 0u || !AppendGeneratorFirstOrder_r(clipMap, nodeIndex + childOffset, out, used, depth + 1uz))
                return false;
        }

        return true;
    }

    [[nodiscard]] bool
        LeafBrushOrderRebuildsTree(const clipMap_t& clipMap, const size_t rootNode, const size_t firstLeafBrush, const std::vector<LeafBrush>& rawOrder)
    {
        float mins[3]{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        float maxs[3]{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
        for (const auto brushIndex : rawOrder)
        {
            const auto& brush = clipMap.brushes[brushIndex];
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                mins[axis] = std::min(mins[axis], brush.mins[axis]);
                maxs[axis] = std::max(maxs[axis], brush.maxs[axis]);
            }
        }

        auto brushes = rawOrder;
        std::vector<cLeafBrushNode_s> nodes;
        const auto built = d3dbsp::PartitionLeafBrushes_r(clipMap, nodes, brushes.data(), static_cast<int>(brushes.size()), mins, maxs);
        if (!built || *built != 0uz || rootNode + nodes.size() > clipMap.leafbrushNodesCount)
            return false;

        if (!std::equal(brushes.begin(), brushes.end(), clipMap.leafbrushes + firstLeafBrush))
            return false;

        for (auto i = 0uz; i < nodes.size(); i++)
        {
            const auto& expected = clipMap.leafbrushNodes[rootNode + i];
            const auto& actual = nodes[i];
            if (expected.axis != actual.axis || expected.leafBrushCount != actual.leafBrushCount || expected.contents != actual.contents)
                return false;

            if (actual.leafBrushCount > 0)
            {
                const auto expectedOffset = expected.data.leaf.brushes - (clipMap.leafbrushes + firstLeafBrush);
                const auto actualOffset = actual.data.leaf.brushes - brushes.data();
                if (expectedOffset != actualOffset)
                    return false;
            }
            else if (expected.data.children.dist != actual.data.children.dist || expected.data.children.range != actual.data.children.range
                     || expected.data.children.childOffset[0] != actual.data.children.childOffset[0]
                     || expected.data.children.childOffset[1] != actual.data.children.childOffset[1])
            {
                return false;
            }
        }

        return true;
    }

    bool CollectLeafBrushOrderConstraints_r(const clipMap_t& clipMap,
                                            const size_t nodeIndex,
                                            const float (&mins)[3],
                                            const float (&maxs)[3],
                                            std::vector<std::vector<LeafBrush>>& chains,
                                            std::vector<std::pair<std::vector<LeafBrush>, std::vector<LeafBrush>>>& splits,
                                            const size_t depth = 0uz)
    {
        if (nodeIndex >= clipMap.leafbrushNodesCount || depth > clipMap.leafbrushNodesCount)
            return false;

        const auto& node = clipMap.leafbrushNodes[nodeIndex];
        if (node.leafBrushCount > 0)
        {
            chains.emplace_back(node.data.leaf.brushes, node.data.leaf.brushes + node.leafBrushCount);
            return true;
        }

        std::vector<LeafBrush> subtree;
        if (!CollectLeafBrushSubtree_r(clipMap, nodeIndex, subtree, depth))
            return false;

        const auto count = static_cast<int>(subtree.size());
        auto bestScore = 0.0f;
        auto bestAxis = -1;
        for (auto axis = 0; axis < 3; axis++)
        {
            for (const auto brushIndex : subtree)
            {
                for (const auto bound : {clipMap.brushes[brushIndex].mins[axis], clipMap.brushes[brushIndex].maxs[axis]})
                {
                    auto dist = bound;
                    const auto score = d3dbsp::LeafBrushPartitionScore(clipMap, subtree.data(), count, axis, mins, maxs, dist);
                    if (bestScore < score)
                    {
                        bestScore = score;
                        bestAxis = axis;
                    }
                }
            }
        }

        if (bestAxis != static_cast<int>(node.axis))
            return false;

        std::vector<LeafBrush> good;
        std::vector<LeafBrush> bad;
        for (const auto brushIndex : subtree)
        {
            for (const auto bound : {clipMap.brushes[brushIndex].mins[bestAxis], clipMap.brushes[brushIndex].maxs[bestAxis]})
            {
                auto dist = bound;
                if (d3dbsp::LeafBrushPartitionScore(clipMap, subtree.data(), count, bestAxis, mins, maxs, dist) != bestScore)
                    continue;

                (dist == node.data.children.dist ? good : bad).emplace_back(brushIndex);
                break;
            }
        }

        if (good.empty())
            return false;

        if (!bad.empty())
            splits.emplace_back(std::move(good), std::move(bad));

        const auto dist = node.data.children.dist;
        auto range = std::numeric_limits<float>::max();
        for (const auto brushIndex : subtree)
        {
            const auto& brush = clipMap.brushes[brushIndex];
            if (dist <= brush.mins[bestAxis])
                range = std::min(range, brush.mins[bestAxis] - dist);
        }

        if (node.leafBrushCount < 0 && !CollectLeafBrushOrderConstraints_r(clipMap, nodeIndex + 1uz, mins, maxs, chains, splits, depth + 1uz))
            return false;

        for (auto side = 0uz; side < 2uz; side++)
        {
            float childMins[3]{mins[0], mins[1], mins[2]};
            float childMaxs[3]{maxs[0], maxs[1], maxs[2]};
            if (side != 0uz)
                childMaxs[bestAxis] = dist - node.data.children.range;
            else
                childMins[bestAxis] = dist + range;

            const auto childOffset = node.data.children.childOffset[side];
            if (childOffset == 0u || !CollectLeafBrushOrderConstraints_r(clipMap, nodeIndex + childOffset, childMins, childMaxs, chains, splits, depth + 1uz))
                return false;
        }

        return true;
    }

    [[nodiscard]] std::optional<std::vector<LeafBrush>>
        ConstrainedLeafBrushOrder(const clipMap_t& clipMap, const size_t rootNode, const std::vector<LeafBrush>& runtimeOrder)
    {
        float mins[3]{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        float maxs[3]{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
        for (const auto brushIndex : runtimeOrder)
        {
            const auto& brush = clipMap.brushes[brushIndex];
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                mins[axis] = std::min(mins[axis], brush.mins[axis]);
                maxs[axis] = std::max(maxs[axis], brush.maxs[axis]);
            }
        }

        std::vector<std::vector<LeafBrush>> chains;
        std::vector<std::pair<std::vector<LeafBrush>, std::vector<LeafBrush>>> splits;
        if (!CollectLeafBrushOrderConstraints_r(clipMap, rootNode, mins, maxs, chains, splits))
            return std::nullopt;

        std::unordered_map<LeafBrush, size_t> position;
        for (auto i = 0uz; i < runtimeOrder.size(); i++)
            position.emplace(runtimeOrder[i], i);

        std::unordered_map<LeafBrush, std::vector<size_t>> goodFor;
        std::unordered_map<LeafBrush, std::vector<size_t>> badFor;
        for (auto split = 0uz; split < splits.size(); split++)
        {
            for (const auto brushIndex : splits[split].first)
                goodFor[brushIndex].emplace_back(split);

            for (const auto brushIndex : splits[split].second)
                badFor[brushIndex].emplace_back(split);
        }

        std::vector<size_t> heads(chains.size());
        std::vector<size_t> satisfiedBy(splits.size(), std::numeric_limits<size_t>::max());
        std::vector<LeafBrush> order;
        order.reserve(runtimeOrder.size());
        auto budget = 100000;

        const auto place = [&](const auto& self) -> bool
        {
            if (order.size() == runtimeOrder.size())
                return true;

            if (--budget < 0)
                return false;

            std::vector<std::pair<std::pair<bool, size_t>, size_t>> candidates;
            for (auto chain = 0uz; chain < chains.size(); chain++)
            {
                if (heads[chain] >= chains[chain].size())
                    continue;

                const auto brushIndex = chains[chain][heads[chain]];
                auto blocked = false;
                if (const auto it = badFor.find(brushIndex); it != badFor.end())
                {
                    for (const auto split : it->second)
                        blocked = blocked || satisfiedBy[split] == std::numeric_limits<size_t>::max();
                }

                if (blocked)
                    continue;

                auto helps = false;
                if (const auto it = goodFor.find(brushIndex); it != goodFor.end())
                {
                    for (const auto split : it->second)
                        helps = helps || satisfiedBy[split] == std::numeric_limits<size_t>::max();
                }

                candidates.emplace_back(std::pair{!helps, position.at(brushIndex)}, chain);
            }

            std::ranges::sort(candidates);
            for (const auto& [rank, chain] : candidates)
            {
                const auto brushIndex = chains[chain][heads[chain]];
                const auto depth = order.size();
                order.emplace_back(brushIndex);
                heads[chain]++;
                if (const auto it = goodFor.find(brushIndex); it != goodFor.end())
                {
                    for (const auto split : it->second)
                    {
                        if (satisfiedBy[split] == std::numeric_limits<size_t>::max())
                            satisfiedBy[split] = depth;
                    }
                }

                if (self(self))
                    return true;

                if (const auto it = goodFor.find(brushIndex); it != goodFor.end())
                {
                    for (const auto split : it->second)
                    {
                        if (satisfiedBy[split] == depth)
                            satisfiedBy[split] = std::numeric_limits<size_t>::max();
                    }
                }

                heads[chain]--;
                order.pop_back();
                if (budget < 0)
                    return false;
            }

            return false;
        };

        if (!place(place))
            return std::nullopt;

        return order;
    }

    [[nodiscard]] std::vector<LeafBrush> RawLeafBrushOrder(const clipMap_t& clipMap, const size_t rootNode, const size_t firstLeafBrush, const size_t count)
    {
        std::vector<LeafBrush> runtimeOrder(clipMap.leafbrushes + firstLeafBrush, clipMap.leafbrushes + firstLeafBrush + count);
        if (LeafBrushOrderRebuildsTree(clipMap, rootNode, firstLeafBrush, runtimeOrder))
            return runtimeOrder;

        if (const auto constrained = ConstrainedLeafBrushOrder(clipMap, rootNode, runtimeOrder);
            constrained && LeafBrushOrderRebuildsTree(clipMap, rootNode, firstLeafBrush, *constrained))
            return *constrained;

        std::vector<bool> used(clipMap.numBrushes);
        std::vector<LeafBrush> generatorFirst;
        if (AppendGeneratorFirstOrder_r(clipMap, rootNode, generatorFirst, used) && generatorFirst.size() == count
            && LeafBrushOrderRebuildsTree(clipMap, rootNode, firstLeafBrush, generatorFirst))
            return generatorFirst;

        std::vector<LeafBrush> preorder;
        std::fill(used.begin(), used.end(), false);
        std::vector<size_t> stack{rootNode};
        while (!stack.empty())
        {
            const auto nodeIndex = stack.back();
            stack.pop_back();
            if (nodeIndex >= clipMap.leafbrushNodesCount)
                break;

            const auto& node = clipMap.leafbrushNodes[nodeIndex];
            if (node.leafBrushCount > 0)
                continue;

            std::vector<LeafBrush> subtree;
            if (CollectLeafBrushSubtree_r(clipMap, nodeIndex, subtree))
            {
                if (const auto generator = SplitGeneratorBrush(clipMap, node, subtree); generator && !used[*generator])
                {
                    used[*generator] = true;
                    preorder.emplace_back(*generator);
                }
            }

            for (auto side = 2; side-- > 0;)
            {
                if (node.data.children.childOffset[side] != 0u)
                    stack.emplace_back(nodeIndex + node.data.children.childOffset[side]);
            }

            if (node.leafBrushCount < 0)
                stack.emplace_back(nodeIndex + 1uz);
        }

        for (const auto brushIndex : runtimeOrder)
        {
            if (!used[brushIndex])
            {
                used[brushIndex] = true;
                preorder.emplace_back(brushIndex);
            }
        }

        if (preorder.size() == count && LeafBrushOrderRebuildsTree(clipMap, rootNode, firstLeafBrush, preorder))
            return preorder;

        auto ascending = runtimeOrder;
        std::sort(ascending.begin(), ascending.end());
        return ascending;
    }

    [[nodiscard]] std::vector<std::byte> BuildLeafBrushes(const clipMap_t& clipMap)
    {
        std::vector<LeafBrush> leafBrushes(clipMap.leafbrushes, clipMap.leafbrushes + clipMap.numLeafBrushes);

        std::vector<bool> rewritten(leafBrushes.size());
        for (auto leafIndex = 0uz; leafIndex < clipMap.numLeafs; leafIndex++)
        {
            const auto& leaf = clipMap.leafs[leafIndex];
            if (leaf.leafBrushNode < 0 || static_cast<unsigned>(leaf.leafBrushNode) >= clipMap.leafbrushNodesCount)
                continue;

            auto range = LeafBrushRange{};
            if (!CollectLeafBrushRange_r(clipMap, static_cast<size_t>(leaf.leafBrushNode), range) || !range.valid || range.end <= range.first
                || range.end > leafBrushes.size())
                continue;

            if (std::any_of(rewritten.begin() + static_cast<ptrdiff_t>(range.first),
                            rewritten.begin() + static_cast<ptrdiff_t>(range.end),
                            [](const bool value)
                            {
                                return value;
                            }))
                continue;

            const auto rawOrder = RawLeafBrushOrder(clipMap, static_cast<size_t>(leaf.leafBrushNode), range.first, range.end - range.first);
            std::copy(rawOrder.begin(), rawOrder.end(), leafBrushes.begin() + static_cast<ptrdiff_t>(range.first));
            std::fill(rewritten.begin() + static_cast<ptrdiff_t>(range.first), rewritten.begin() + static_cast<ptrdiff_t>(range.end), true);
        }

        std::vector<std::byte> out;
        out.reserve(leafBrushes.size() * sizeof(uint32_t));
        for (const auto brushIndex : leafBrushes)
            Append(out, static_cast<uint32_t>(brushIndex));

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildCollisionVerts(const clipMap_t& clipMap)
    {
        return RawBytes(clipMap.verts, static_cast<size_t>(clipMap.vertCount) * sizeof(vec3_t));
    }

    [[nodiscard]] std::vector<std::byte> BuildCollisionTriIndices(const clipMap_t& clipMap)
    {
        return RawBytes(clipMap.triIndices, PositiveCount(clipMap.triCount) * 3uz * sizeof(uint16_t));
    }

    [[nodiscard]] std::vector<std::byte> BuildCollisionTriEdgeIsWalkable(const clipMap_t& clipMap)
    {
        const auto size = ((PositiveCount(clipMap.triCount) * 3uz + 31uz) / 32uz) * sizeof(uint32_t);
        return RawBytes(clipMap.triEdgeIsWalkable, size);
    }

    [[nodiscard]] std::vector<std::byte> BuildCollisionBorders(const clipMap_t& clipMap)
    {
        return RawBytes(clipMap.borders, PositiveCount(clipMap.borderCount) * sizeof(CollisionBorder));
    }

    [[nodiscard]] std::vector<std::byte> BuildCollisionPartitions(const clipMap_t& clipMap)
    {
        std::vector<std::byte> out;
        out.reserve(PositiveCount(clipMap.partitionCount) * 12uz);

        for (auto i = 0uz; i < PositiveCount(clipMap.partitionCount); i++)
        {
            const auto& partition = clipMap.partitions[i];
            const uint8_t padding[2]{};
            const auto firstTri = partition.firstTri;
            const auto borderCount = PositiveCount(clipMap.borderCount);
            const auto pastLast = clipMap.borders && partition.borders == clipMap.borders + borderCount;
            const auto borderIndex = static_cast<uint32_t>(pastLast ? borderCount : PointerIndex(clipMap.borders, borderCount, partition.borders));

            AppendBytes(out, padding, sizeof(padding));
            Append(out, partition.triCount);
            Append(out, partition.borderCount);
            Append(out, firstTri);
            Append(out, borderIndex);
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildCollisionAabbTrees(const clipMap_t& clipMap)
    {
        return RawBytes(clipMap.aabbTrees, PositiveCount(clipMap.aabbTreeCount) * sizeof(CollisionAabbTree));
    }

    [[nodiscard]] size_t LightGridRowCount(const GfxLightGrid& lightGrid)
    {
        if (lightGrid.rowAxis >= 3u || lightGrid.maxs[lightGrid.rowAxis] < lightGrid.mins[lightGrid.rowAxis])
            return 0uz;

        return static_cast<size_t>(lightGrid.maxs[lightGrid.rowAxis] - lightGrid.mins[lightGrid.rowAxis] + 1u);
    }

    [[nodiscard]] std::vector<std::byte> BuildLightGridHeader(const GfxWorld& world)
    {
        const auto& lightGrid = world.lightGrid;
        std::vector<std::byte> out;

        AppendBytes(out, lightGrid.mins, sizeof(lightGrid.mins));
        AppendBytes(out, lightGrid.maxs, sizeof(lightGrid.maxs));
        Append(out, lightGrid.rowAxis);
        Append(out, lightGrid.colAxis);
        AppendBytes(out, lightGrid.rowDataStart, LightGridRowCount(lightGrid) * sizeof(uint16_t));

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildLightGridEntries(const GfxWorld& world)
    {
        return RawBytes(world.lightGrid.entries, static_cast<size_t>(world.lightGrid.entryCount) * sizeof(GfxLightGridEntry));
    }

    [[nodiscard]] std::vector<std::byte> BuildLightGridColors(const GfxWorld& world)
    {
        std::vector<std::byte> out;
        auto colorCount = static_cast<size_t>(world.lightGrid.colorCount);

        // The linker appends a runtime fallback color set. It is not present in stock test.d3dbsp.
        if (colorCount > 0)
            colorCount--;

        AppendBytes(out, world.lightGrid.colors, colorCount * sizeof(GfxLightGridColors));
        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildLightGridRawRows(const GfxWorld& world)
    {
        return RawBytes(world.lightGrid.rawRowData, world.lightGrid.rawRowDataSize);
    }

    [[nodiscard]] uint16_t SurfaceMaterialIndex(const clipMap_t* clipMap, const GfxSurface& surface)
    {
        const auto* materialName = surface.material && surface.material->info.name ? surface.material->info.name : nullptr;
        const auto materialBaseName = BaseName(materialName);

        if (!clipMap || !clipMap->materials)
            return 0u;

        for (auto i = 0uz; i < clipMap->numMaterials; i++)
        {
            const auto rawName = BaseName(clipMap->materials[i].material);
            if (MaterialNameMatches(rawName, materialBaseName))
                return static_cast<uint16_t>(i);
        }

        return 0u;
    }

    [[nodiscard]] uint8_t RawPrimaryLightIndex(const GfxSurface& surface)
    {
        // Sky surfaces in test.d3dbsp store 0 here; the linker normalizes them to the sun primary light at runtime.
        if (static_cast<unsigned char>(surface.lightmapIndex) == SKY_LIGHTMAP_INDEX)
            return 0u;

        return static_cast<uint8_t>(surface.primaryLightIndex);
    }

    [[nodiscard]] unsigned LightmapRawPageCount(const GfxImageLoadDef* primary, const GfxImageLoadDef* secondary)
    {
        if (!primary || !secondary || primary->resourceSize == 0u || secondary->resourceSize == 0u)
            return 1u;

        const auto primaryPages = (primary->resourceSize + LIGHTMAP_PRIMARY_RAW_PAGE_SIZE - 1uz) / LIGHTMAP_PRIMARY_RAW_PAGE_SIZE;
        const auto secondaryPages = (secondary->resourceSize + LIGHTMAP_SECONDARY_RAW_PAGE_SIZE - 1uz) / LIGHTMAP_SECONDARY_RAW_PAGE_SIZE;
        return static_cast<unsigned>(std::max(1uz, std::max(primaryPages, secondaryPages)));
    }

    [[nodiscard]] std::pair<unsigned, unsigned> LightmapAtlasGrid(const GfxImageLoadDef* primary, const GfxImageLoadDef* secondary)
    {
        const auto resourcePageCount = LightmapRawPageCount(primary, secondary);
        auto wideCount = primary && primary->dimensions[0] >= LIGHTMAP_PRIMARY_RAW_WIDTH ? primary->dimensions[0] / LIGHTMAP_PRIMARY_RAW_WIDTH : 1u;
        auto highCount =
            primary && primary->dimensions[1] >= LIGHTMAP_PRIMARY_RAW_HEIGHT ? primary->dimensions[1] / LIGHTMAP_PRIMARY_RAW_HEIGHT : resourcePageCount;

        wideCount = std::max(1u, wideCount);
        highCount = std::max(1u, highCount);

        if (wideCount * highCount != resourcePageCount)
        {
            wideCount = 1u;
            highCount = resourcePageCount;
        }

        return std::make_pair(wideCount, highCount);
    }

    [[nodiscard]] std::vector<unsigned> LinkerRawPageOrder(const unsigned pageCount)
    {
        std::vector<unsigned> result;
        result.reserve(pageCount);

        if (pageCount >= 2u)
        {
            // The linker's packing pass seeds each multi-page group with the selected pair in this order.
            // For a two-page runtime lightmap that means raw page 1 is packed into the first atlas slot and raw page 0 into the second.
            result.emplace_back(1u);
            result.emplace_back(0u);
        }
        else if (pageCount == 1u)
        {
            result.emplace_back(0u);
        }

        for (auto pageIndex = 2u; pageIndex < pageCount; pageIndex++)
            result.emplace_back(pageIndex);

        return result;
    }

    [[nodiscard]] std::vector<unsigned> InvertRawPageOrder(const std::vector<unsigned>& rawPageForPackedSlot)
    {
        std::vector<unsigned> result(rawPageForPackedSlot.size());

        for (auto packedSlot = 0uz; packedSlot < rawPageForPackedSlot.size(); packedSlot++)
        {
            const auto rawPage = rawPageForPackedSlot[packedSlot];
            if (rawPage < result.size())
                result[rawPage] = static_cast<unsigned>(packedSlot);
        }

        return result;
    }

    void AppendZeros(std::vector<std::byte>& out, const size_t size)
    {
        out.resize(out.size() + size, std::byte{});
    }

    void PadToSize(std::vector<std::byte>& out, const size_t size)
    {
        if (out.size() < size)
            AppendZeros(out, size - out.size());
    }

    void AppendPrimaryLightmapRawPage(
        std::vector<std::byte>& out, const GfxImageLoadDef& primary, const unsigned wideCount, const unsigned highCount, const unsigned packedSlot)
    {
        const auto sourceWidth = static_cast<unsigned>(primary.dimensions[0]);
        const auto sourceHeight = static_cast<unsigned>(primary.dimensions[1]);
        const auto slotX = packedSlot % wideCount;
        const auto slotY = packedSlot / wideCount;

        if (sourceWidth < wideCount * LIGHTMAP_PRIMARY_RAW_WIDTH || sourceHeight < highCount * LIGHTMAP_PRIMARY_RAW_HEIGHT)
        {
            AppendZeros(out, LIGHTMAP_PRIMARY_RAW_PAGE_SIZE);
            return;
        }

        const auto sourceStride = static_cast<size_t>(sourceWidth);
        const auto sourceX = static_cast<size_t>(slotX) * LIGHTMAP_PRIMARY_RAW_WIDTH;
        const auto sourceY = static_cast<size_t>(slotY) * LIGHTMAP_PRIMARY_RAW_HEIGHT;

        for (auto row = 0u; row < LIGHTMAP_PRIMARY_RAW_HEIGHT; row++)
        {
            const auto sourceOffset = (sourceY + row) * sourceStride + sourceX;
            if (sourceOffset + LIGHTMAP_PRIMARY_RAW_WIDTH <= primary.resourceSize)
                AppendBytes(out, primary.data + sourceOffset, LIGHTMAP_PRIMARY_RAW_WIDTH);
            else
                AppendZeros(out, LIGHTMAP_PRIMARY_RAW_WIDTH);
        }
    }

    void AppendSecondaryLightmapRawPage(
        std::vector<std::byte>& out, const GfxImageLoadDef& secondary, const unsigned wideCount, const unsigned highCount, const unsigned packedSlot)
    {
        const auto sourceWidth = static_cast<unsigned>(secondary.dimensions[0]);
        const auto sourceHeight = static_cast<unsigned>(secondary.dimensions[1]);
        const auto slotX = packedSlot % wideCount;
        const auto slotY = packedSlot / wideCount;

        if (sourceWidth < wideCount * LIGHTMAP_SECONDARY_RAW_WIDTH || sourceHeight < highCount * LIGHTMAP_SECONDARY_RAW_HEIGHT)
        {
            AppendZeros(out, LIGHTMAP_SECONDARY_RAW_PAGE_SIZE);
            return;
        }

        const auto sourceStride = static_cast<size_t>(sourceWidth) * LIGHTMAP_SECONDARY_PIXEL_SIZE;
        const auto sourceX = static_cast<size_t>(slotX) * LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE;

        for (auto row = 0u; row < LIGHTMAP_SECONDARY_HALF_HEIGHT; row++)
        {
            const auto sourceY = static_cast<size_t>(slotY) * LIGHTMAP_SECONDARY_HALF_HEIGHT + row;
            const auto sourceOffset = sourceY * sourceStride + sourceX;
            if (sourceOffset + LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE <= secondary.resourceSize)
                AppendBytes(out, secondary.data + sourceOffset, LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE);
            else
                AppendZeros(out, LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE);
        }

        for (auto row = 0u; row < LIGHTMAP_SECONDARY_HALF_HEIGHT; row++)
        {
            const auto sourceY = static_cast<size_t>(highCount + slotY) * LIGHTMAP_SECONDARY_HALF_HEIGHT + row;
            const auto sourceOffset = sourceY * sourceStride + sourceX;
            if (sourceOffset + LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE <= secondary.resourceSize)
                AppendBytes(out, secondary.data + sourceOffset, LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE);
            else
                AppendZeros(out, LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE);
        }
    }

    [[nodiscard]] LightmapPageLayout BuildLightmapPageLayout(const GfxWorld& world)
    {
        LightmapPageLayout layout;
        layout.firstRawPage.reserve(PositiveCount(world.lightmapCount));
        layout.pageCount.reserve(PositiveCount(world.lightmapCount));
        layout.wideCount.reserve(PositiveCount(world.lightmapCount));
        layout.highCount.reserve(PositiveCount(world.lightmapCount));
        layout.rawPageForPackedSlot.reserve(PositiveCount(world.lightmapCount));
        layout.packedSlotForRawPage.reserve(PositiveCount(world.lightmapCount));
        layout.rawPageCount = 0u;

        for (auto lightmapIndex = 0uz; lightmapIndex < PositiveCount(world.lightmapCount); lightmapIndex++)
        {
            auto* primary = world.lightmaps ? LoadDefForImage(world.lightmaps[lightmapIndex].primary) : nullptr;
            auto* secondary = world.lightmaps ? LoadDefForImage(world.lightmaps[lightmapIndex].secondary) : nullptr;
            if (!primary)
                primary = LoadDefForTexture(world.lightmapPrimaryTextures, lightmapIndex);
            if (!secondary)
                secondary = LoadDefForTexture(world.lightmapSecondaryTextures, lightmapIndex);

            const auto [wideCount, highCount] = LightmapAtlasGrid(primary, secondary);
            const auto pageCount = wideCount * highCount;
            const auto rawPageForPackedSlot = LinkerRawPageOrder(pageCount);
            layout.firstRawPage.emplace_back(layout.rawPageCount);
            layout.pageCount.emplace_back(pageCount);
            layout.wideCount.emplace_back(wideCount);
            layout.highCount.emplace_back(highCount);
            layout.rawPageForPackedSlot.emplace_back(rawPageForPackedSlot);
            layout.packedSlotForRawPage.emplace_back(InvertRawPageOrder(rawPageForPackedSlot));
            layout.rawPageCount += pageCount;
        }

        return layout;
    }

    [[nodiscard]] unsigned SurfacePackedLightmapSlot(const GfxWorld& world, const GfxSurface& surface, const unsigned wideCount, const unsigned highCount)
    {
        if (wideCount * highCount <= 1u || !world.indices || !world.vd.vertices || world.vertexCount == 0u)
            return 0u;

        const auto firstIndex = surface.tris.baseIndex;
        const auto indexCount = static_cast<int>(surface.tris.triCount) * 3;
        if (firstIndex < 0 || indexCount <= 0 || firstIndex + indexCount > world.indexCount)
            return 0u;

        auto minU = std::numeric_limits<float>::max();
        auto maxU = std::numeric_limits<float>::lowest();
        auto minV = std::numeric_limits<float>::max();
        auto maxV = std::numeric_limits<float>::lowest();
        auto foundVertex = false;

        for (auto indexOffset = 0; indexOffset < indexCount; indexOffset++)
        {
            const auto vertexIndex = surface.tris.firstVertex + world.indices[firstIndex + indexOffset];
            if (vertexIndex < 0 || static_cast<unsigned>(vertexIndex) >= world.vertexCount)
                continue;

            const auto u = world.vd.vertices[vertexIndex].lmapCoord[0];
            const auto v = world.vd.vertices[vertexIndex].lmapCoord[1];
            minU = std::min(minU, u);
            maxU = std::max(maxU, u);
            minV = std::min(minV, v);
            maxV = std::max(maxV, v);
            foundVertex = true;
        }

        if (!foundVertex)
            return 0u;

        const auto midpointU = (static_cast<double>(minU) + static_cast<double>(maxU)) * 0.5;
        const auto midpointV = (static_cast<double>(minV) + static_cast<double>(maxV)) * 0.5;
        const auto slotX = std::clamp(static_cast<int>(std::floor(midpointU * wideCount)), 0, static_cast<int>(wideCount - 1u));
        const auto slotY = std::clamp(static_cast<int>(std::floor(midpointV * highCount)), 0, static_cast<int>(highCount - 1u));

        return static_cast<unsigned>(slotY) * wideCount + static_cast<unsigned>(slotX);
    }

    [[nodiscard]] std::vector<SurfaceLightmapRemap> BuildSurfaceLightmapRemaps(const GfxWorld& world, const LightmapPageLayout& layout)
    {
        std::vector<SurfaceLightmapRemap> remaps;
        remaps.reserve(PositiveCount(world.surfaceCount));

        for (auto surfaceIndex = 0uz; surfaceIndex < PositiveCount(world.surfaceCount); surfaceIndex++)
        {
            const auto& surface = world.dpvs.surfaces[surfaceIndex];
            const auto lightmapIndex = static_cast<unsigned char>(surface.lightmapIndex);
            if (lightmapIndex == SKY_LIGHTMAP_INDEX || lightmapIndex >= layout.pageCount.size())
            {
                remaps.emplace_back(SurfaceLightmapRemap{static_cast<uint8_t>(lightmapIndex), lightmapIndex, 0u, 1u, 1u});
                continue;
            }

            const auto wideCount = layout.wideCount[lightmapIndex];
            const auto highCount = layout.highCount[lightmapIndex];
            const auto packedSlot = SurfacePackedLightmapSlot(world, surface, wideCount, highCount);
            const auto rawPage =
                packedSlot < layout.rawPageForPackedSlot[lightmapIndex].size() ? layout.rawPageForPackedSlot[lightmapIndex][packedSlot] : packedSlot;
            const auto rawLightmapIndex = layout.firstRawPage[lightmapIndex] + rawPage;
            remaps.emplace_back(SurfaceLightmapRemap{static_cast<uint8_t>(rawLightmapIndex), lightmapIndex, packedSlot, wideCount, highCount});
        }

        return remaps;
    }

    [[nodiscard]] std::vector<VertexLightmapRemap> BuildVertexLightmapRemaps(const GfxWorld& world, const std::vector<SurfaceLightmapRemap>& surfaceRemaps)
    {
        std::vector<VertexLightmapRemap> remaps(world.vertexCount, VertexLightmapRemap{0u, 1u, 1u, false});
        if (!world.indices || !world.vd.vertices || !world.dpvs.surfaces)
            return remaps;

        for (auto surfaceIndex = 0uz; surfaceIndex < PositiveCount(world.surfaceCount) && surfaceIndex < surfaceRemaps.size(); surfaceIndex++)
        {
            const auto& surface = world.dpvs.surfaces[surfaceIndex];
            const auto lightmapIndex = static_cast<unsigned char>(surface.lightmapIndex);
            if (lightmapIndex == SKY_LIGHTMAP_INDEX)
                continue;

            const auto firstIndex = surface.tris.baseIndex;
            const auto indexCount = static_cast<int>(surface.tris.triCount) * 3;
            if (firstIndex < 0 || indexCount <= 0 || firstIndex + indexCount > world.indexCount)
                continue;

            const auto& surfaceRemap = surfaceRemaps[surfaceIndex];
            for (auto indexOffset = 0; indexOffset < indexCount; indexOffset++)
            {
                const auto vertexIndex = surface.tris.firstVertex + world.indices[firstIndex + indexOffset];
                if (vertexIndex < 0 || static_cast<unsigned>(vertexIndex) >= world.vertexCount)
                    continue;

                remaps[vertexIndex] = VertexLightmapRemap{surfaceRemap.packedSlot, surfaceRemap.wideCount, surfaceRemap.highCount, true};
            }
        }

        return remaps;
    }

    [[nodiscard]] std::vector<size_t> BspSurfaceOrder(const GfxWorld& world)
    {
        const auto surfaceCount = PositiveCount(world.surfaceCount);
        std::vector<size_t> result(surfaceCount);
        for (auto surfaceIndex = 0uz; surfaceIndex < surfaceCount; surfaceIndex++)
            result[surfaceIndex] = surfaceIndex;

        const auto sortedCount = std::min(static_cast<size_t>(world.dpvs.staticSurfaceCount), surfaceCount);
        if (!world.dpvs.sortedSurfIndex || sortedCount == 0uz)
            return result;

        std::vector<bool> seen(sortedCount);
        for (auto surfaceIndex = 0uz; surfaceIndex < sortedCount; surfaceIndex++)
        {
            const auto runtimeIndex = static_cast<size_t>(world.dpvs.sortedSurfIndex[surfaceIndex]);
            if (runtimeIndex >= sortedCount || seen[runtimeIndex])
                return result;

            seen[runtimeIndex] = true;
        }

        for (auto surfaceIndex = 0uz; surfaceIndex < sortedCount; surfaceIndex++)
            result[surfaceIndex] = world.dpvs.sortedSurfIndex[surfaceIndex];

        return result;
    }

    [[nodiscard]] std::vector<std::byte> BuildSurfaces(const clipMap_t* clipMap, const GfxWorld& world, const std::vector<SurfaceLightmapRemap>& lightmapRemaps)
    {
        std::vector<std::byte> out;
        out.reserve(PositiveCount(world.surfaceCount) * 24uz);

        for (const auto surfaceIndex : BspSurfaceOrder(world))
        {
            const auto& surface = world.dpvs.surfaces[surfaceIndex];
            const auto materialIndex = SurfaceMaterialIndex(clipMap, surface);
            const auto lightmapIndex =
                surfaceIndex < lightmapRemaps.size() ? lightmapRemaps[surfaceIndex].rawLightmapIndex : static_cast<uint8_t>(surface.lightmapIndex);
            const auto reflectionProbeIndex = static_cast<uint8_t>(surface.reflectionProbeIndex);
            const auto primaryLightIndex = RawPrimaryLightIndex(surface);
            const auto flags = static_cast<uint8_t>(surface.flags);
            const uint16_t padding = 0u;
            const auto vertexLayerData = surface.tris.vertexLayerData;
            const auto firstVertex = surface.tris.firstVertex;
            const auto vertexCount = surface.tris.vertexCount;
            const auto indexCount = static_cast<uint16_t>(surface.tris.triCount * 3u);
            const auto baseIndex = surface.tris.baseIndex;

            Append(out, materialIndex);
            Append(out, lightmapIndex);
            Append(out, reflectionProbeIndex);
            Append(out, primaryLightIndex);
            Append(out, flags);
            Append(out, padding);
            Append(out, vertexLayerData);
            Append(out, firstVertex);
            Append(out, vertexCount);
            Append(out, indexCount);
            Append(out, baseIndex);
        }

        return out;
    }

    void CrossProduct(const float (&left)[3], const float (&right)[3], float (&out)[3])
    {
        out[0] = left[1] * right[2] - left[2] * right[1];
        out[1] = left[2] * right[0] - left[0] * right[2];
        out[2] = left[0] * right[1] - left[1] * right[0];
    }

    [[nodiscard]] std::vector<std::byte> BuildVertices(const GfxWorld& world, const std::vector<VertexLightmapRemap>& lightmapRemaps)
    {
        std::vector<std::byte> out;
        out.reserve(static_cast<size_t>(world.vertexCount) * 68uz);

        for (auto vertexIndex = 0uz; vertexIndex < world.vertexCount; vertexIndex++)
        {
            const auto& vertex = world.vd.vertices[vertexIndex];
            float normal[3]{};
            float tangent[3]{};
            float binormal[3]{};
            float lmapCoord[2]{vertex.lmapCoord[0], vertex.lmapCoord[1]};
            Common::Vec3UnpackUnitVec(vertex.normal, normal);
            Common::Vec3UnpackUnitVec(vertex.tangent, tangent);
            CrossProduct(normal, tangent, binormal);

            for (auto& component : binormal)
                component *= vertex.binormalSign;

            if (vertexIndex < lightmapRemaps.size() && lightmapRemaps[vertexIndex].valid
                && lightmapRemaps[vertexIndex].wideCount * lightmapRemaps[vertexIndex].highCount > 1u)
            {
                const auto& remap = lightmapRemaps[vertexIndex];
                const auto slotX = remap.packedSlot % remap.wideCount;
                const auto slotY = remap.packedSlot / remap.wideCount;
                lmapCoord[0] = lmapCoord[0] * static_cast<float>(remap.wideCount) - static_cast<float>(slotX);
                lmapCoord[1] = lmapCoord[1] * static_cast<float>(remap.highCount) - static_cast<float>(slotY);
            }

            AppendBytes(out, vertex.xyz, sizeof(vertex.xyz));
            AppendBytes(out, normal, sizeof(normal));
            Append(out, vertex.color.packed);
            AppendBytes(out, vertex.texCoord, sizeof(vertex.texCoord));
            AppendBytes(out, lmapCoord, sizeof(lmapCoord));
            AppendBytes(out, tangent, sizeof(tangent));
            AppendBytes(out, binormal, sizeof(binormal));
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildIndices(const GfxWorld& world)
    {
        return RawBytes(world.indices, PositiveCount(world.indexCount) * sizeof(uint16_t));
    }

    [[nodiscard]] std::vector<std::byte> BuildLightmapImages(const GfxWorld& world, const LightmapPageLayout& layout)
    {
        if (world.lightmapCount <= 0)
            return {};

        std::vector<std::byte> out;
        for (auto lightmapIndex = 0uz; lightmapIndex < PositiveCount(world.lightmapCount); lightmapIndex++)
        {
            auto* primary = world.lightmaps ? LoadDefForImage(world.lightmaps[lightmapIndex].primary) : nullptr;
            auto* secondary = world.lightmaps ? LoadDefForImage(world.lightmaps[lightmapIndex].secondary) : nullptr;
            if (!primary)
                primary = LoadDefForTexture(world.lightmapPrimaryTextures, lightmapIndex);
            if (!secondary)
                secondary = LoadDefForTexture(world.lightmapSecondaryTextures, lightmapIndex);
            if (!primary || !secondary)
                return {};

            const auto pageCount = lightmapIndex < layout.pageCount.size() ? layout.pageCount[lightmapIndex] : 1u;
            const auto wideCount = lightmapIndex < layout.wideCount.size() ? layout.wideCount[lightmapIndex] : 1u;
            const auto highCount = lightmapIndex < layout.highCount.size() ? layout.highCount[lightmapIndex] : pageCount;
            for (auto rawPage = 0u; rawPage < pageCount; rawPage++)
            {
                // Raw d3dbsp stores fixed-height lightmap pages as secondary texture data first, then primary.
                // The linker packs raw pages into a runtime atlas and applies the matching UV scale/offset when loading surfaces.
                const auto packedSlot = lightmapIndex < layout.packedSlotForRawPage.size() && rawPage < layout.packedSlotForRawPage[lightmapIndex].size()
                                            ? layout.packedSlotForRawPage[lightmapIndex][rawPage]
                                            : rawPage;
                AppendSecondaryLightmapRawPage(out, *secondary, wideCount, highCount, packedSlot);
                AppendPrimaryLightmapRawPage(out, *primary, wideCount, highCount, packedSlot);
            }
        }

        return out;
    }

    [[nodiscard]] uint32_t PackRgba(const uint8_t r, const uint8_t g, const uint8_t b, const uint8_t a)
    {
        return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8u) | (static_cast<uint32_t>(b) << 16u) | (static_cast<uint32_t>(a) << 24u);
    }

    [[nodiscard]] uint32_t
        EstimateReflectionProbeSourceColor(const d3dbsp::ReflectionProbeColorCorrection& correction, const uint32_t targetColor, const double scale)
    {
        constexpr double LUMA_R = 0.1140000000596046;
        constexpr double LUMA_G = 0.5870000123977661;
        constexpr double LUMA_B = 0.2989999949932098;

        const auto r = static_cast<double>(targetColor & 0xFFu);
        const auto g = static_cast<double>((targetColor >> 8u) & 0xFFu);
        const auto b = static_cast<double>((targetColor >> 16u) & 0xFFu);

        const double corrected[3]{
            ((r + 0.5) / 255.0) * scale,
            ((g + 0.5) / 255.0) * scale,
            ((b + 0.5) / 255.0) * scale,
        };

        const auto luma = LUMA_R * corrected[0] + LUMA_G * corrected[1] + LUMA_B * corrected[2];
        const auto range = static_cast<double>(correction.whiteLevel) - static_cast<double>(correction.blackLevel);

        uint8_t source[3]{};
        for (auto i = 0uz; i < 3uz; i++)
        {
            const auto unsaturated = std::max(0.0, (corrected[i] - (1.0 - correction.saturation) * luma) / correction.saturation);
            const auto linear = std::pow(unsaturated, 1.0 / correction.gamma) * range + correction.blackLevel;
            source[i] = ClampToByte(static_cast<int>(std::round(linear * 255.0)));
        }

        return PackRgba(source[0], source[1], source[2], 0u);
    }

    class ReflectionProbeColorInverse
    {
    public:
        explicit ReflectionProbeColorInverse(const d3dbsp::ReflectionProbeColorCorrection& correction)
            : m_targets(SOURCE_COLOR_COUNT),
              m_sources_by_target(SOURCE_COLOR_COUNT)
        {
            for (auto source = 0u; source < SOURCE_COLOR_COUNT; source++)
            {
                m_targets[source] = d3dbsp::TransformReflectionProbeColor(correction,
                                                                          static_cast<uint8_t>(source & 0xFFu),
                                                                          static_cast<uint8_t>((source >> 8u) & 0xFFu),
                                                                          static_cast<uint8_t>((source >> 16u) & 0xFFu));
                m_sources_by_target[source] = source;
            }

            std::stable_sort(m_sources_by_target.begin(),
                             m_sources_by_target.end(),
                             [this](const uint32_t left, const uint32_t right)
                             {
                                 return m_targets[left] < m_targets[right];
                             });
        }

        [[nodiscard]] std::optional<uint32_t> Find(const uint32_t targetColor) const
        {
            const auto found = std::lower_bound(m_sources_by_target.begin(),
                                                m_sources_by_target.end(),
                                                targetColor,
                                                [this](const uint32_t source, const uint32_t target)
                                                {
                                                    return m_targets[source] < target;
                                                });
            if (found == m_sources_by_target.end() || m_targets[*found] != targetColor)
                return std::nullopt;

            return *found;
        }

    private:
        static constexpr auto SOURCE_COLOR_COUNT = 1u << 24u;

        std::vector<uint32_t> m_targets;
        std::vector<uint32_t> m_sources_by_target;
    };

    [[nodiscard]] const ReflectionProbeColorInverse& InverseForCorrection(const size_t correctionIndex)
    {
        static std::vector<std::unique_ptr<ReflectionProbeColorInverse>> inverses(d3dbsp::KnownReflectionProbeColorCorrections().size());

        auto& inverse = inverses[correctionIndex];
        if (!inverse)
            inverse = std::make_unique<ReflectionProbeColorInverse>(d3dbsp::KnownReflectionProbeColorCorrections()[correctionIndex]);

        return *inverse;
    }

    [[nodiscard]] uint32_t PixelColor(const char* imageData, const size_t pixelIndex)
    {
        const auto* bytes = reinterpret_cast<const uint8_t*>(imageData) + pixelIndex * REFLECTION_PROBE_PIXEL_SIZE;
        return PackRgba(bytes[0], bytes[1], bytes[2], bytes[3]);
    }

    [[nodiscard]] std::optional<size_t> FindReflectionProbeColorCorrection(const char* imageData)
    {
        const auto pixelCount = REFLECTION_PROBE_RAW_DATA_SIZE / REFLECTION_PROBE_PIXEL_SIZE;
        const auto correctionCount = d3dbsp::KnownReflectionProbeColorCorrections().size();
        for (auto correctionIndex = 0uz; correctionIndex < correctionCount; correctionIndex++)
        {
            const auto& inverse = InverseForCorrection(correctionIndex);

            auto invertible = true;
            for (auto pixelIndex = 0uz; pixelIndex < pixelCount && invertible; pixelIndex++)
                invertible = inverse.Find(PixelColor(imageData, pixelIndex)).has_value();

            if (invertible)
                return correctionIndex;
        }

        return std::nullopt;
    }

    void AppendInvertedReflectionProbePixels(std::vector<std::byte>& out, const char* imageData, const size_t correctionIndex)
    {
        const auto& correction = d3dbsp::KnownReflectionProbeColorCorrections()[correctionIndex];
        const auto& inverse = InverseForCorrection(correctionIndex);
        const auto pixelCount = REFLECTION_PROBE_RAW_DATA_SIZE / REFLECTION_PROBE_PIXEL_SIZE;
        for (auto pixelIndex = 0uz; pixelIndex < pixelCount; pixelIndex++)
        {
            const auto targetColor = PixelColor(imageData, pixelIndex);
            if (const auto source = inverse.Find(targetColor))
            {
                Append(out, *source);
                continue;
            }

            const auto alpha = static_cast<double>((targetColor >> 24u) & 0xFFu);
            const auto minScale = alpha / 63.75;
            const auto maxScale = (alpha + 1.0) / 63.75;
            Append(out, EstimateReflectionProbeSourceColor(correction, targetColor, (minScale + maxScale) * 0.5));
        }
    }

    struct ReflectionProbeRecords
    {
        std::vector<std::byte> data;

        std::vector<size_t> corrections;

        std::vector<std::pair<size_t, const char*>> uncorrectedProbes;
    };

    [[nodiscard]] ReflectionProbeRecords BuildReflectionProbeRecords(const GfxWorld& world)
    {
        ReflectionProbeRecords records;
        if (world.reflectionProbeCount <= 1u || !world.reflectionProbes)
            return records;

        for (auto probeIndex = 1uz; probeIndex < world.reflectionProbeCount; probeIndex++)
        {
            const auto& probe = world.reflectionProbes[probeIndex];
            auto* loadDef = LoadDefForImage(probe.reflectionImage);
            if (!loadDef)
                loadDef = LoadDefForTexture(world.reflectionProbeTextures, probeIndex);

            if (!loadDef || loadDef->resourceSize != REFLECTION_PROBE_RAW_DATA_SIZE)
                return {};

            const auto foundCorrection = FindReflectionProbeColorCorrection(loadDef->data);
            if (!foundCorrection)
                records.uncorrectedProbes.emplace_back(probeIndex, loadDef->data);

            const auto correctionIndex = foundCorrection.value_or(0uz);
            if (std::ranges::find(records.corrections, correctionIndex) == records.corrections.end())
                records.corrections.emplace_back(correctionIndex);

            std::array<std::byte, REFLECTION_PROBE_NAME_SIZE> correctionName{};
            if (correctionIndex != 0uz)
            {
                const auto& name = d3dbsp::KnownReflectionProbeColorCorrections()[correctionIndex].name;
                std::memcpy(correctionName.data(), name.data(), std::min(name.size(), correctionName.size() - 1uz));
            }

            AppendBytes(records.data, probe.origin, sizeof(probe.origin));
            AppendBytes(records.data, correctionName.data(), correctionName.size());
            AppendInvertedReflectionProbePixels(records.data, loadDef->data, correctionIndex);
        }

        return records;
    }

    void DumpReflectionProbeColorCorrections(AssetDumpingContext& context, const std::vector<size_t>& corrections)
    {
        if (std::ranges::all_of(corrections,
                                [](const size_t correctionIndex)
                                {
                                    return correctionIndex == 0uz;
                                }))
            return;

        const auto assetFile = context.OpenAssetFile("reflections/reflections.csv");
        if (!assetFile)
            return;

        auto sorted = corrections;
        sorted.emplace_back(0uz);
        std::ranges::sort(sorted);
        const auto [first, last] = std::ranges::unique(sorted);
        sorted.erase(first, last);

        auto& stream = *assetFile;
        stream << "name,black_level,white_level,gamma,saturation\n";
        for (const auto correctionIndex : sorted)
        {
            const auto& correction = d3dbsp::KnownReflectionProbeColorCorrections()[correctionIndex];
            stream << std::format("{},{},{},{},{}\n", correction.name, correction.blackLevel, correction.whiteLevel, correction.gamma, correction.saturation);
        }
    }

    void DumpUncorrectedReflectionProbes(AssetDumpingContext& context, const std::string& bspName, const std::vector<std::pair<size_t, const char*>>& probes)
    {
        if (probes.empty())
            return;

        const auto assetFile = context.OpenAssetFile(std::format("{}.probes", bspName));
        if (!assetFile)
            return;

        for (const auto& [probeIndex, pixels] : probes)
        {
            const auto index = static_cast<uint32_t>(probeIndex);
            assetFile->write(reinterpret_cast<const char*>(&index), sizeof(index));
            assetFile->write(pixels, REFLECTION_PROBE_RAW_DATA_SIZE);
        }
    }

    constexpr auto GAME_AABB_TREE_SIZE = 44;

    [[nodiscard]] const GfxAabbTree* AabbTreeChildren(const GfxCell& cell, const GfxAabbTree& tree)
    {
        if (tree.childCount == 0u || tree.childrenOffset % GAME_AABB_TREE_SIZE != 0)
            return nullptr;

        const auto index = (&tree - cell.aabbTree) + tree.childrenOffset / GAME_AABB_TREE_SIZE;
        if (index <= 0 || index + tree.childCount > cell.aabbTreeCount)
            return nullptr;

        return cell.aabbTree + index;
    }

    struct RawAabbTree
    {
        uint32_t startSurfIndex;
        uint32_t surfaceCount;
        uint32_t childCount;
    };

    struct RawWorldAabbTrees
    {
        std::vector<RawAabbTree> trees;
        std::vector<uint16_t> cellRoots;
    };

    void LayOutRawAabbTree_r(const GfxCell& cell, const GfxAabbTree& tree, std::vector<RawAabbTree>& out, const size_t index, const size_t depth)
    {
        std::vector<const GfxAabbTree*> children;
        if (const auto* runtimeChildren = AabbTreeChildren(cell, tree); runtimeChildren && depth < static_cast<size_t>(cell.aabbTreeCount))
        {
            for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
            {
                if (runtimeChildren[childIndex].surfaceCount != 0u)
                    children.emplace_back(&runtimeChildren[childIndex]);
            }

            if (children.size() == 1uz && children[0]->childCount == 0u && children[0]->startSurfIndex == tree.startSurfIndex
                && children[0]->surfaceCount == tree.surfaceCount)
                children.clear();
        }

        out[index] = RawAabbTree{
            .startSurfIndex = tree.startSurfIndex,
            .surfaceCount = tree.surfaceCount,
            .childCount = static_cast<uint32_t>(children.size()),
        };

        const auto firstChild = out.size();
        out.resize(firstChild + children.size());
        for (auto childIndex = 0uz; childIndex < children.size(); childIndex++)
            LayOutRawAabbTree_r(cell, *children[childIndex], out, firstChild + childIndex, depth + 1uz);
    }

    [[nodiscard]] RawWorldAabbTrees BuildRawWorldAabbTrees(const GfxWorld& world)
    {
        RawWorldAabbTrees result;
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount && world.cells; cellIndex++)
        {
            const auto& cell = world.cells[cellIndex];
            const auto root = result.trees.size();
            result.cellRoots.emplace_back(static_cast<uint16_t>(root));
            result.trees.emplace_back();
            if (cell.aabbTree && cell.aabbTreeCount > 0)
                LayOutRawAabbTree_r(cell, cell.aabbTree[0], result.trees, root, 0uz);
        }

        return result;
    }

    [[nodiscard]] std::vector<std::byte> BuildAabbTrees(const RawWorldAabbTrees& trees)
    {
        std::vector<std::byte> out;
        out.reserve(trees.trees.size() * 12uz);
        for (const auto& tree : trees.trees)
        {
            Append(out, tree.startSurfIndex);
            Append(out, tree.surfaceCount);
            Append(out, tree.childCount);
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildCells(const GfxWorld& world, const RawWorldAabbTrees& trees)
    {
        constexpr auto CELL_SIZE = 112uz;
        constexpr auto REFLECTION_PROBE_LIST_OFFSET = 44uz;
        constexpr auto REFLECTION_PROBE_LIST_CAPACITY = CELL_SIZE - REFLECTION_PROBE_LIST_OFFSET - 1uz;

        std::vector<std::byte> out;
        if (world.dpvsPlanes.cellCount <= 0 || !world.cells)
        {
            out.resize(CELL_SIZE, std::byte{});
            return out;
        }

        out.reserve(static_cast<size_t>(world.dpvsPlanes.cellCount) * CELL_SIZE);

        auto firstPortal = 0u;
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount; cellIndex++)
        {
            const auto& cell = world.cells[cellIndex];
            const auto recordStart = out.size();
            AppendBytes(out, cell.mins, sizeof(cell.mins));
            AppendBytes(out, cell.maxs, sizeof(cell.maxs));

            const auto root = trees.cellRoots[static_cast<size_t>(cellIndex)];
            Append(out, root);
            Append(out, root);

            const auto portalCount = static_cast<uint32_t>(std::max(cell.portalCount, 0));
            Append(out, firstPortal);
            Append(out, portalCount);
            firstPortal += portalCount;

            PadToSize(out, recordStart + REFLECTION_PROBE_LIST_OFFSET);
            out.emplace_back(static_cast<std::byte>(cell.reflectionProbeCount));
            for (auto i = 0uz; i < static_cast<unsigned char>(cell.reflectionProbeCount) && i < REFLECTION_PROBE_LIST_CAPACITY; i++)
                out.emplace_back(static_cast<std::byte>(cell.reflectionProbes[i]));

            PadToSize(out, recordStart + CELL_SIZE);
        }

        return out;
    }

    [[nodiscard]] uint32_t PortalPlaneIndex(const clipMap_t* clipMap, const DpvsPlane& plane)
    {
        if (!clipMap)
            return 0u;

        for (auto planeIndex = 0uz; planeIndex < PositiveCount(clipMap->planeCount); planeIndex++)
        {
            const auto& candidate = clipMap->planes[planeIndex];
            if (candidate.normal[0] == plane.coeffs[0] && candidate.normal[1] == plane.coeffs[1] && candidate.normal[2] == plane.coeffs[2]
                && candidate.dist == -plane.coeffs[3])
                return static_cast<uint32_t>(planeIndex);
        }

        return 0u;
    }

    [[nodiscard]] std::vector<std::byte> BuildPortals(const clipMap_t* clipMap, const GfxWorld& world)
    {
        std::vector<std::byte> out;
        auto firstVertex = 0u;
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount && world.cells; cellIndex++)
        {
            const auto& cell = world.cells[cellIndex];
            for (auto portalIndex = 0; portalIndex < cell.portalCount; portalIndex++)
            {
                const auto& portal = cell.portals[portalIndex];
                const auto vertexCount = static_cast<unsigned char>(portal.vertexCount);
                Append(out, PortalPlaneIndex(clipMap, portal.plane));
                Append(out, static_cast<uint32_t>(portal.cell ? portal.cell - world.cells : 0));
                Append(out, firstVertex);
                out.emplace_back(static_cast<std::byte>(vertexCount));
                out.resize(out.size() + 3uz, std::byte{});
                firstVertex += vertexCount;
            }
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildPortalVerts(const GfxWorld& world)
    {
        std::vector<std::byte> out;
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount && world.cells; cellIndex++)
        {
            const auto& cell = world.cells[cellIndex];
            for (auto portalIndex = 0; portalIndex < cell.portalCount; portalIndex++)
            {
                const auto& portal = cell.portals[portalIndex];
                if (portal.vertices)
                    AppendBytes(out, portal.vertices, static_cast<unsigned char>(portal.vertexCount) * sizeof(vec3_t));
            }
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildBrushModels(const clipMap_t* clipMap, const GfxWorld& world)
    {
        std::vector<std::byte> out;
        out.reserve(PositiveCount(world.modelCount) * 48uz);

        for (auto modelIndex = 0uz; modelIndex < PositiveCount(world.modelCount); modelIndex++)
        {
            const auto& model = world.models[modelIndex];
            const auto startSurfIndex = static_cast<uint16_t>(model.startSurfIndex);
            const auto surfaceCount = model.surfaceCount;
            const auto surfaceCountNoDecal = model.surfaceCountNoDecal;
            const auto firstTriSoup = surfaceCount > 0u ? startSurfIndex : std::numeric_limits<uint16_t>::max();
            const auto firstTriSoupNoDecal = surfaceCountNoDecal > 0u ? startSurfIndex : std::numeric_limits<uint16_t>::max();
            auto firstCollAabbIndex = 0u;
            auto collAabbCount = 0u;
            auto firstBrush = 0u;
            auto brushCount = modelIndex == 0uz && clipMap ? static_cast<uint32_t>(clipMap->numBrushes) : 0u;

            if (clipMap && modelIndex > 0uz && modelIndex < clipMap->numSubModels)
            {
                const auto& cmodel = clipMap->cmodels[modelIndex];
                firstCollAabbIndex = static_cast<uint16_t>(cmodel.leaf.firstCollAabbIndex);
                collAabbCount = static_cast<uint16_t>(cmodel.leaf.collAabbCount);

                // linker_pc derives submodel collision leaves from these raw
                // brush ranges. Runtime clipMap only keeps the partitioned
                // leafbrush tree, so flatten it back to a contiguous range.
                std::vector<LeafBrush> modelBrushes;
                if (cmodel.leaf.leafBrushNode > 0 && CollectLeafBrushes_r(*clipMap, static_cast<size_t>(cmodel.leaf.leafBrushNode), modelBrushes)
                    && !modelBrushes.empty())
                {
                    const auto [minBrush, maxBrush] = std::minmax_element(modelBrushes.begin(), modelBrushes.end());
                    firstBrush = *minBrush;
                    brushCount = static_cast<uint32_t>(*maxBrush - *minBrush + 1u);
                }
            }

            AppendBytes(out, model.bounds[0], sizeof(model.bounds[0]));
            AppendBytes(out, model.bounds[1], sizeof(model.bounds[1]));
            // Raw v22 stores firstTriSoup[2] and triSoupCount[2]. R_LoadSubmodels
            // maps an empty tri-soup range to startSurfIndex 0xffff.
            Append(out, firstTriSoupNoDecal);
            Append(out, firstTriSoup);
            Append(out, surfaceCountNoDecal);
            Append(out, surfaceCount);
            // The render fields above are 16-bit, but the following collision
            // and brush ranges are 32-bit in the raw model record.
            Append(out, firstCollAabbIndex);
            Append(out, collAabbCount);
            Append(out, firstBrush);
            Append(out, brushCount);
        }

        return out;
    }

    [[nodiscard]] bool CanReuseAabbSurfaceRangesForLegacyLump(const GfxWorld& world)
    {
        // The old render path only matches the new AABB surface ranges when there is no decal split.
        // Maps with decal-split surfaces need the original legacy ranges, which are not recovered yet.
        if (world.dpvs.staticSurfaceCount != world.dpvs.staticSurfaceCountNoDecal)
            return false;

        return true;
    }

    [[nodiscard]] std::string FormatFloat(const float value)
    {
        auto result = std::format("{:.9g}", value);
        if (result == "-0")
            return "0";

        return result;
    }

    [[nodiscard]] std::string FormatAngle(const float value)
    {
        return std::format("{:.9g}", value);
    }

    [[nodiscard]] float StaticModelScale(const cStaticModel_s& staticModel)
    {
        const auto invScale =
            std::sqrt(staticModel.invScaledAxis[0][0] * staticModel.invScaledAxis[0][0] + staticModel.invScaledAxis[0][1] * staticModel.invScaledAxis[0][1]
                      + staticModel.invScaledAxis[0][2] * staticModel.invScaledAxis[0][2]);
        if (invScale <= std::numeric_limits<float>::epsilon())
            return 1.0f;

        return 1.0f / invScale;
    }

    void StaticModelAxis(const cStaticModel_s& staticModel, float (&axis)[3][3])
    {
        const auto scale = StaticModelScale(staticModel);
        for (auto row = 0uz; row < 3uz; row++)
        {
            for (auto column = 0uz; column < 3uz; column++)
                axis[row][column] = staticModel.invScaledAxis[column][row] * scale;
        }
    }

    [[nodiscard]] std::array<float, 3> AxisToAngles(const float (&axis)[3][3])
    {
        const auto forwardLength = std::sqrt(axis[0][0] * axis[0][0] + axis[0][1] * axis[0][1]);
        return {static_cast<float>(std::atan2(-axis[0][2], forwardLength) * 180.0 / PI),
                static_cast<float>(std::atan2(axis[0][1], axis[0][0]) * 180.0 / PI),
                static_cast<float>(std::atan2(axis[1][2], axis[2][2]) * 180.0 / PI)};
    }

    [[nodiscard]] std::array<float, 3> StaticModelAngles(const cStaticModel_s& staticModel)
    {
        float axis[3][3]{};
        StaticModelAxis(staticModel, axis);

        return AxisToAngles(axis);
    }

    struct StaticModelEntityValues
    {
        std::array<float, 3> angles;
        float scale;
    };

    [[nodiscard]] float ReloadedScale(const float scale)
    {
        return static_cast<float>(std::atof(FormatFloat(scale).c_str()));
    }

    [[nodiscard]] int64_t OrderedFloatBits(const float value)
    {
        int32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits < 0 ? -static_cast<int64_t>(bits & std::numeric_limits<int32_t>::max()) - 1 : static_cast<int64_t>(bits);
    }

    [[nodiscard]] bool LinkableAngles(const std::array<float, 3>& angles)
    {
        return std::ranges::all_of(angles,
                                   [](const float angle)
                                   {
                                       return std::isfinite(angle) && std::abs(angle) <= 1080.0f;
                                   });
    }

    [[nodiscard]] uint64_t StaticModelAxisError(
        const cStaticModel_s& staticModel, const std::array<float, 3>& angles, const float reloadedScale, const unsigned firstRow, const unsigned lastRow)
    {
        if (!LinkableAngles(angles))
            return std::numeric_limits<uint64_t>::max() / 4u;

        float invScaledAxis[3][3]{};
        d3dbsp::StaticModelInvScaledAxis(angles, reloadedScale, invScaledAxis);

        uint64_t error = 0u;
        for (auto row = firstRow; row <= lastRow; row++)
        {
            for (auto column = 0u; column < 3u; column++)
            {
                const auto difference = OrderedFloatBits(invScaledAxis[column][row]) - OrderedFloatBits(staticModel.invScaledAxis[column][row]);
                error += static_cast<uint64_t>(difference < 0 ? -difference : difference);
            }
        }

        return error;
    }

    [[nodiscard]] uint64_t
        StaticModelPlacementError(const GfxStaticModelDrawInst* drawInst, const std::array<float, 3>& angles, const float reloadedScale, const bool wholeAxis)
    {
        if (!drawInst)
            return 0u;

        float axis[3][3]{};
        d3dbsp::AnglesToAxis(angles, axis);

        const auto distance = [](const float left, const float right)
        {
            const auto difference = OrderedFloatBits(left) - OrderedFloatBits(right);
            return static_cast<uint64_t>(difference < 0 ? -difference : difference);
        };

        auto error = distance(reloadedScale, drawInst->placement.scale);
        for (auto row = 0u; row < (wholeAxis ? 3u : 1u); row++)
        {
            for (auto column = 0u; column < 3u; column++)
                error += distance(axis[row][column], drawInst->placement.axis[row][column]);
        }

        return error;
    }

    void SortUniqueCandidates(std::vector<float>& candidates)
    {
        std::ranges::sort(candidates, std::less{}, OrderedFloatBits);
        const auto repeated = std::ranges::unique(candidates,
                                                  [](const float a, const float b)
                                                  {
                                                      return OrderedFloatBits(a) == OrderedFloatBits(b);
                                                  });
        candidates.erase(repeated.begin(), repeated.end());
    }

    void AddUlpCandidates(std::vector<float>& candidates, const float value, const int range)
    {
        candidates.emplace_back(value);
        if (value == 0.0f)
            candidates.emplace_back(-value);

        auto down = value;
        auto up = value;
        for (auto i = 0; i < range; i++)
        {
            down = std::nextafter(down, -std::numeric_limits<float>::infinity());
            up = std::nextafter(up, std::numeric_limits<float>::infinity());
            candidates.emplace_back(down);
            candidates.emplace_back(up);
        }
    }

    [[nodiscard]] float StepFloat(const float value, const int64_t steps)
    {
        auto ordered = OrderedFloatBits(value) + steps;
        ordered =
            std::clamp(ordered, -static_cast<int64_t>(std::numeric_limits<int32_t>::max()) - 1, static_cast<int64_t>(std::numeric_limits<int32_t>::max()));
        const auto bits = ordered < 0 ? static_cast<int32_t>(static_cast<uint32_t>(-(ordered + 1)) | 0x80000000u) : static_cast<int32_t>(ordered);
        float result;
        std::memcpy(&result, &bits, sizeof(result));
        return result;
    }

    template<size_t Count, typename ErrorFunction> uint64_t RefineFloats(std::array<float, Count>& values, uint64_t error, const ErrorFunction& errorFunction)
    {
        for (auto round = 0; round < 8 && error != 0u; round++)
        {
            const auto previousError = error;
            for (auto shift = 30; shift >= 0 && error != 0u; shift--)
            {
                for (auto index = 0uz; index < Count && error != 0u; index++)
                {
                    for (const auto direction : {int64_t{1}, int64_t{-1}})
                    {
                        auto candidate = values;
                        candidate[index] = StepFloat(values[index], direction * (int64_t{1} << shift));
                        if (!std::isfinite(candidate[index]))
                            continue;

                        const auto candidateError = errorFunction(candidate);
                        if (candidateError < error)
                        {
                            error = candidateError;
                            values = candidate;
                            break;
                        }
                    }
                }
            }

            if (error == previousError)
                break;
        }

        return error;
    }

    [[nodiscard]] std::vector<float> AngleCandidates(const float value)
    {
        std::vector<float> candidates;
        AddUlpCandidates(candidates, value, 3);

        for (const auto sign : {1.0, -1.0})
        {
            for (const auto turn : {0.0, 180.0, -180.0, 360.0, -360.0})
            {
                const auto base = sign * value + turn;
                for (auto digits = 0; digits <= 5; digits++)
                {
                    const auto factor = std::pow(10.0, digits);
                    candidates.emplace_back(static_cast<float>(std::round(base * factor) / factor));
                }
            }
        }

        SortUniqueCandidates(candidates);
        return candidates;
    }

    [[nodiscard]] std::vector<float> RadiantAngleCandidates(const double value)
    {
        std::vector<float> candidates;
        for (const auto turn : {0.0, 360.0, -360.0})
        {
            const auto base = value + turn;
            if (base == 0.0)
            {
                candidates.emplace_back(0.0f);
                continue;
            }

            const auto unit = std::pow(10.0, std::floor(std::log10(std::abs(base))) - 5.0);
            const auto rounded = std::round(base / unit) * unit;
            for (auto step = -3; step <= 3; step++)
                candidates.emplace_back(std::strtof(std::format("{:.6g}", rounded + step * unit).c_str(), nullptr));
        }

        SortUniqueCandidates(candidates);
        return candidates;
    }

    [[nodiscard]] StaticModelEntityValues FindStaticModelEntityValues(const cStaticModel_s& staticModel, const GfxStaticModelDrawInst* drawInst)
    {
        const auto error = [&staticModel, drawInst](const std::array<float, 3>& angles, const float reloadedScale, const bool wholeAxis)
        {
            return StaticModelAxisError(staticModel, angles, reloadedScale, 0u, wholeAxis ? 2u : 0u)
                   + StaticModelPlacementError(drawInst, angles, reloadedScale, wholeAxis);
        };

        const StaticModelEntityValues derived{StaticModelAngles(staticModel), drawInst ? drawInst->placement.scale : StaticModelScale(staticModel)};
        auto best = derived;
        auto bestError = error(derived.angles, ReloadedScale(derived.scale), true);
        if (bestError == 0u)
            return best;

        std::array<float, 4> refined{derived.angles[0], derived.angles[1], derived.angles[2], derived.scale};
        const auto refinedError = RefineFloats(refined,
                                               bestError,
                                               [&error](const std::array<float, 4>& values)
                                               {
                                                   return error({values[0], values[1], values[2]}, ReloadedScale(values[3]), true);
                                               });
        if (refinedError == 0u)
            return {
                {refined[0], refined[1], refined[2]},
                refined[3]
            };

        std::vector<float> scales;
        AddUlpCandidates(scales, derived.scale, 3);
        const auto pitches = AngleCandidates(derived.angles[0]);
        const auto yaws = AngleCandidates(derived.angles[1]);
        const auto rolls = AngleCandidates(derived.angles[2]);

        for (const auto scale : scales)
        {
            const auto reloadedScale = ReloadedScale(scale);
            for (const auto pitch : pitches)
            {
                for (const auto yaw : yaws)
                {
                    if (error({pitch, yaw, derived.angles[2]}, reloadedScale, false) != 0u)
                        continue;

                    for (const auto roll : rolls)
                    {
                        const auto candidateError = error({pitch, yaw, roll}, reloadedScale, true);
                        if (candidateError < bestError)
                        {
                            bestError = candidateError;
                            best = {
                                {pitch, yaw, roll},
                                scale
                            };
                            if (candidateError == 0u)
                                return best;
                        }
                    }
                }
            }
        }

        if (std::abs(std::abs(derived.angles[0]) - 90.0f) < 0.01f)
        {
            const auto reloadedScale = ReloadedScale(derived.scale);
            const auto tryAngles = [&](const std::vector<float>& pitches, const std::vector<float>& yaws, const std::vector<float>& rolls)
            {
                for (const auto pitchCandidate : pitches)
                {
                    for (const auto yawCandidate : yaws)
                    {
                        for (const auto rollCandidate : rolls)
                        {
                            const auto candidateError = error({pitchCandidate, yawCandidate, rollCandidate}, reloadedScale, true);
                            if (candidateError < bestError)
                            {
                                bestError = candidateError;
                                best = {
                                    {pitchCandidate, yawCandidate, rollCandidate},
                                    derived.scale
                                };
                                if (candidateError == 0u)
                                    return true;
                            }
                        }
                    }
                }

                return false;
            };

            if (drawInst)
            {
                const auto& axis = drawInst->placement.axis;
                for (const auto sign : {1.0, -1.0})
                {
                    const auto yaw = std::atan2(sign * axis[0][1], sign * axis[0][0]) * 180.0 / PI;
                    const auto roll = std::atan2(sign * axis[1][2], sign * axis[2][2]) * 180.0 / PI;
                    if (tryAngles(RadiantAngleCandidates(derived.angles[0]), RadiantAngleCandidates(yaw), RadiantAngleCandidates(roll)))
                        return best;
                }
            }

            for (const auto quarters : {0, 1, -1, 2, -2, 3, -3, 4, -4})
            {
                const auto roll = 90.0 * quarters;
                for (const auto direction : {1.0, -1.0})
                {
                    const auto yaw = derived.angles[1] + direction * (roll - derived.angles[2]);
                    for (const auto pitchCandidate : RadiantAngleCandidates(derived.angles[0]))
                    {
                        for (const auto yawCandidate : RadiantAngleCandidates(yaw))
                        {
                            for (const auto rollCandidate : {static_cast<float>(roll), -static_cast<float>(roll)})
                            {
                                const auto candidateError = error({pitchCandidate, yawCandidate, rollCandidate}, reloadedScale, true);
                                if (candidateError < bestError)
                                {
                                    bestError = candidateError;
                                    best = {
                                        {pitchCandidate, yawCandidate, rollCandidate},
                                        derived.scale
                                    };
                                    if (candidateError == 0u)
                                        return best;
                                }
                            }
                        }
                    }
                }
            }
        }

        {
            const auto radiantPitches = RadiantAngleCandidates(derived.angles[0]);
            const auto radiantYaws = RadiantAngleCandidates(derived.angles[1]);
            const auto radiantRolls = RadiantAngleCandidates(derived.angles[2]);
            for (const auto scale : scales)
            {
                const auto reloadedScale = ReloadedScale(scale);
                for (const auto pitch : radiantPitches)
                {
                    for (const auto yaw : radiantYaws)
                    {
                        if (error({pitch, yaw, derived.angles[2]}, reloadedScale, false) != 0u)
                            continue;

                        for (const auto roll : radiantRolls)
                        {
                            const auto candidateError = error({pitch, yaw, roll}, reloadedScale, true);
                            if (candidateError < bestError)
                            {
                                bestError = candidateError;
                                best = {
                                    {pitch, yaw, roll},
                                    scale
                                };
                                if (candidateError == 0u)
                                    return best;
                            }
                        }
                    }
                }
            }
        }

        return best;
    }

    void QuatToAxis(const float (&quat)[4], float (&axis)[3][3])
    {
        const auto x = quat[0];
        const auto y = quat[1];
        const auto z = quat[2];
        const auto w = quat[3];
        const auto x2 = x + x;
        const auto y2 = y + y;
        const auto z2 = z + z;
        const auto xx = x * x2;
        const auto xy = x * y2;
        const auto xz = x * z2;
        const auto yy = y * y2;
        const auto yz = y * z2;
        const auto zz = z * z2;
        const auto wx = w * x2;
        const auto wy = w * y2;
        const auto wz = w * z2;

        // dyn_model entities are loaded as angles -> AnglesToAxis -> MatrixToQuat.
        // Rebuild that IW3 axis convention from the runtime quat before writing angles.
        axis[0][0] = 1.0f - yy - zz;
        axis[0][1] = xy + wz;
        axis[0][2] = xz - wy;
        axis[1][0] = xy - wz;
        axis[1][1] = 1.0f - xx - zz;
        axis[1][2] = yz + wx;
        axis[2][0] = xz + wy;
        axis[2][1] = yz - wx;
        axis[2][2] = 1.0f - xx - yy;
    }

    [[nodiscard]] std::array<float, 3> DynEntityAngles(const DynEntityDef& dynEnt)
    {
        float axis[3][3]{};
        QuatToAxis(dynEnt.pose.quat, axis);
        return AxisToAngles(axis);
    }

    [[nodiscard]] uint64_t DynEntityQuatError(const DynEntityDef& dynEnt, const std::array<float, 3>& angles)
    {
        if (!LinkableAngles(angles))
            return std::numeric_limits<uint64_t>::max() / 4u;

        float axis[3][3]{};
        float quat[4]{};
        d3dbsp::AnglesToAxis(angles, axis);
        d3dbsp::AxisToQuat(axis, quat);

        uint64_t error = 0u;
        for (auto component = 0u; component < 4u; component++)
        {
            const auto difference = OrderedFloatBits(quat[component]) - OrderedFloatBits(dynEnt.pose.quat[component]);
            error += static_cast<uint64_t>(difference < 0 ? -difference : difference);
        }

        return error;
    }

    [[nodiscard]] std::array<float, 3> DynEntityAnglesWithoutRoll(const DynEntityDef& dynEnt)
    {
        float axis[3][3]{};
        QuatToAxis(dynEnt.pose.quat, axis);

        return {
            static_cast<float>(std::atan2(-axis[0][2], axis[2][2]) * 180.0 / PI), static_cast<float>(std::atan2(-axis[1][0], axis[1][1]) * 180.0 / PI), 0.0f};
    }

    [[nodiscard]] std::array<float, 3> FindDynEntityAngles(const DynEntityDef& dynEnt)
    {
        const auto derived = DynEntityAngles(dynEnt);
        const auto withoutRoll = DynEntityAnglesWithoutRoll(dynEnt);
        auto best = derived;
        auto bestError = DynEntityQuatError(dynEnt, derived);
        if (bestError == 0u)
            return best;

        const auto search = [&](const std::vector<float>& pitches, const std::vector<float>& yaws, const std::vector<float>& rolls)
        {
            for (const auto pitch : pitches)
            {
                for (const auto yaw : yaws)
                {
                    for (const auto roll : rolls)
                    {
                        const auto error = DynEntityQuatError(dynEnt, {pitch, yaw, roll});
                        if (error < bestError)
                        {
                            bestError = error;
                            best = {pitch, yaw, roll};
                            if (error == 0u)
                                return true;
                        }
                    }
                }
            }

            return false;
        };

        const auto steep = std::abs(derived[0]) > 60.0f;
        const auto nearSearch = [&](const std::array<float, 3>& angles)
        {
            std::vector<float> pitches;
            std::vector<float> yaws;
            std::vector<float> rolls;
            AddUlpCandidates(pitches, angles[0], 3);
            AddUlpCandidates(yaws, angles[1], steep ? 48 : 3);
            AddUlpCandidates(rolls, angles[2], steep ? 48 : 3);
            return search(pitches, yaws, rolls);
        };

        if (nearSearch(derived) || nearSearch(withoutRoll))
            return best;

        for (const auto& start : {derived, withoutRoll})
        {
            auto refined = start;
            const auto refinedError = RefineFloats(refined,
                                                   DynEntityQuatError(dynEnt, start),
                                                   [&dynEnt](const std::array<float, 3>& values)
                                                   {
                                                       return DynEntityQuatError(dynEnt, values);
                                                   });
            if (refinedError == 0u)
                return refined;
        }

        for (const auto& [pitch, yaw, roll] : {
                 std::array<double, 3>{derived[0],         derived[1],         derived[2]        },
                  std::array<double, 3>{180.0 - derived[0], derived[1] + 180.0, derived[2] + 180.0}
        })
        {
            if (search(RadiantAngleCandidates(pitch), RadiantAngleCandidates(yaw), RadiantAngleCandidates(roll)))
                return best;
        }

        if (search(AngleCandidates(derived[0]), AngleCandidates(derived[1]), AngleCandidates(derived[2])))
            return best;

        if (std::abs(std::abs(derived[0]) - 90.0f) < 0.001f)
        {
            std::vector<float> pitches;
            for (const auto pitch : {static_cast<double>(derived[0]), 180.0 - derived[0]})
            {
                const auto more = RadiantAngleCandidates(pitch);
                pitches.insert(pitches.end(), more.begin(), more.end());
            }

            for (auto step = 0; step <= 720; step++)
            {
                const auto rollValue = (step % 2 == 0 ? 1.0 : -1.0) * ((step + 1) / 2) * 0.5;
                std::vector<float> yaws;
                for (const auto sign : {1.0, -1.0})
                {
                    for (const auto yaw : {withoutRoll[1] - sign * rollValue, withoutRoll[1] + 180.0 - sign * rollValue})
                    {
                        const auto more = RadiantAngleCandidates(yaw);
                        yaws.insert(yaws.end(), more.begin(), more.end());
                    }
                }

                if (search(pitches, yaws, {static_cast<float>(rollValue)}))
                    return best;
            }
        }

        if (std::abs(std::abs(derived[0]) - 90.0f) < 0.001f)
            return withoutRoll;

        return derived;
    }

    [[nodiscard]] std::string_view DynEntityTypeName(const DynEntityType type)
    {
        switch (type)
        {
        case DYNENT_TYPE_CLUTTER:
            return "clutter";

        case DYNENT_TYPE_DESTRUCT:
            return "destruct";

        default:
            return {};
        }
    }

    [[nodiscard]] bool HasNonZeroVector(const float (&value)[3])
    {
        return value[0] != 0.0f || value[1] != 0.0f || value[2] != 0.0f;
    }

    void AppendFloat3Field(std::string& out, const std::string_view fieldName, const float (&value)[3])
    {
        out += std::format("\"{}\" \"{} {} {}\"\n", fieldName, FormatFloat(value[0]), FormatFloat(value[1]), FormatFloat(value[2]));
    }

    [[nodiscard]] bool AlmostEqual(const float a, const float b)
    {
        return std::abs(a - b) <= 0.001f;
    }

    [[nodiscard]] bool StaticModelOriginMatches(const cStaticModel_s& staticModel, const GfxStaticModelDrawInst& drawInst)
    {
        return AlmostEqual(staticModel.origin[0], drawInst.placement.origin[0]) && AlmostEqual(staticModel.origin[1], drawInst.placement.origin[1])
               && AlmostEqual(staticModel.origin[2], drawInst.placement.origin[2]);
    }

    [[nodiscard]] bool StaticModelNameMatches(const cStaticModel_s& staticModel, const GfxStaticModelDrawInst& drawInst)
    {
        const auto* staticModelName = NameOf(staticModel.xmodel);
        const auto* drawModelName = NameOf(drawInst.model);
        return staticModelName && drawModelName && std::strcmp(staticModelName, drawModelName) == 0;
    }

    [[nodiscard]] size_t FindStaticModelDrawIndex(const GfxWorld* world, const cStaticModel_s& staticModel, const std::vector<bool>& usedDrawInsts)
    {
        if (!world || !world->dpvs.smodelDrawInsts)
            return INVALID_STATIC_MODEL_INDEX;

        const auto axisError = [&staticModel](const GfxStaticModelDrawInst& drawInst)
        {
            const auto& placement = drawInst.placement;
            const auto invScale = 1.0 / static_cast<double>(placement.scale);
            auto error = 0.0;
            for (auto row = 0uz; row < 3uz; row++)
            {
                for (auto column = 0uz; column < 3uz; column++)
                    error += std::abs(static_cast<double>(placement.axis[row][column]) * invScale - staticModel.invScaledAxis[column][row]);
            }

            return error;
        };

        auto best = INVALID_STATIC_MODEL_INDEX;
        auto bestError = 0.0;
        for (auto drawIndex = 0uz; drawIndex < PositiveCount(world->dpvs.smodelCount); drawIndex++)
        {
            if (drawIndex < usedDrawInsts.size() && usedDrawInsts[drawIndex])
                continue;

            const auto& drawInst = world->dpvs.smodelDrawInsts[drawIndex];
            if (!StaticModelNameMatches(staticModel, drawInst) || !StaticModelOriginMatches(staticModel, drawInst))
                continue;

            const auto error = axisError(drawInst);
            if (best == INVALID_STATIC_MODEL_INDEX || error < bestError)
            {
                best = drawIndex;
                bestError = error;
            }
        }

        return best;
    }

    [[nodiscard]] std::string StaticModelGroundLighting(const GfxStaticModelInst& inst, const GfxStaticModelDrawInst& drawInst)
    {
        // The linker parses gndLt with "%02x%02x%02x%02x%02x" and stores the
        // first four fields into groundLighting as B, G, R, alpha. For v22 the
        // fifth field is stored directly as smodelDrawInst->primaryLightIndex.
        const auto& color = inst.groundLighting.array;
        return std::format("{:02x}{:02x}{:02x}{:02x}{:02x}",
                           static_cast<unsigned>(Byte(color[2])),
                           static_cast<unsigned>(Byte(color[1])),
                           static_cast<unsigned>(Byte(color[0])),
                           static_cast<unsigned>(Byte(color[3])),
                           static_cast<unsigned>(Byte(drawInst.primaryLightIndex)));
    }

    void AppendStaticModelGroundLighting(std::string& out, const GfxWorld* world, const size_t staticModelIndex)
    {
        if (!world || staticModelIndex == INVALID_STATIC_MODEL_INDEX || !world->dpvs.smodelInsts || !world->dpvs.smodelDrawInsts
            || staticModelIndex >= PositiveCount(world->dpvs.smodelCount))
            return;

        const auto& inst = world->dpvs.smodelInsts[staticModelIndex];
        const auto& drawInst = world->dpvs.smodelDrawInsts[staticModelIndex];
        // The stock caller only keeps parsed gndLt when the packed ground
        // lighting color is non-zero; otherwise it recomputes model lighting.
        if (inst.groundLighting.packed == 0u)
            return;

        out += std::format("\"gndLt\" \"{}\"\n", StaticModelGroundLighting(inst, drawInst));
    }

    void AppendStaticModelSpawnFlags(std::string& out, const GfxWorld* world, const size_t staticModelIndex)
    {
        if (!world || staticModelIndex == INVALID_STATIC_MODEL_INDEX || !world->dpvs.smodelDrawInsts
            || staticModelIndex >= PositiveCount(world->dpvs.smodelCount))
            return;

        // The linker only reads misc_model spawnflags bit 2 for this field:
        // smodelDrawInst->flags = (spawnflags & 2) != 0.
        if (Byte(world->dpvs.smodelDrawInsts[staticModelIndex].flags) != 0u)
            out += "\"spawnflags\" \"2\"\n";
    }

    void AppendStaticModelEntity(std::string& out, const cStaticModel_s& staticModel, const GfxWorld* world, const size_t staticModelIndex)
    {
        const auto* modelName = NameOf(staticModel.xmodel);
        if (!modelName || !*modelName)
            return;

        const auto* drawInst = world && world->dpvs.smodelDrawInsts && staticModelIndex < PositiveCount(world->dpvs.smodelCount)
                                   ? &world->dpvs.smodelDrawInsts[staticModelIndex]
                                   : nullptr;
        const auto [angles, scale] = FindStaticModelEntityValues(staticModel, drawInst);
        out += "{\n";
        out += std::format("\"modelscale\" \"{}\"\n", FormatFloat(scale));
        out += std::format(
            "\"origin\" \"{} {} {}\"\n", FormatFloat(staticModel.origin[0]), FormatFloat(staticModel.origin[1]), FormatFloat(staticModel.origin[2]));
        out += std::format("\"angles\" \"{} {} {}\"\n", FormatAngle(angles[0]), FormatAngle(angles[1]), FormatAngle(angles[2]));
        AppendStaticModelSpawnFlags(out, world, staticModelIndex);
        AppendStaticModelGroundLighting(out, world, staticModelIndex);
        out += std::format("\"model\" \"{}\"\n", modelName);
        out += "\"classname\" \"misc_model\"\n";
        out += "}\n";
    }

    void AppendStaticModelEntities(std::string& out, const clipMap_t* clipMap, const GfxWorld* world)
    {
        if (!clipMap || !clipMap->staticModelList)
            return;

        if (!out.empty() && out.back() != '\n')
            out += '\n';

        std::vector<bool> usedDrawInsts(world ? PositiveCount(world->dpvs.smodelCount) : 0uz);

        // Static models originate as misc_model entity text in raw d3dbsp, but
        // linking moves placement/collision data into clipMap.staticModelList
        // and lighting/render data into GfxWorld DPVS arrays. The order can
        // differ, so match the DPVS entry by model name and origin.
        for (auto staticModelIndex = 0uz; staticModelIndex < clipMap->numStaticModels; staticModelIndex++)
        {
            const auto drawIndex = FindStaticModelDrawIndex(world, clipMap->staticModelList[staticModelIndex], usedDrawInsts);
            if (drawIndex != INVALID_STATIC_MODEL_INDEX && drawIndex < usedDrawInsts.size())
                usedDrawInsts[drawIndex] = true;

            AppendStaticModelEntity(out, clipMap->staticModelList[staticModelIndex], world, drawIndex);
        }
    }

    void AppendDynEntityMassFields(std::string& out, const DynEntityDef& dynEnt)
    {
        if (HasNonZeroVector(dynEnt.mass.centerOfMass))
            AppendFloat3Field(out, "centerofmass", dynEnt.mass.centerOfMass);

        if (HasNonZeroVector(dynEnt.mass.momentsOfInertia))
            AppendFloat3Field(out, "momofinertia", dynEnt.mass.momentsOfInertia);

        if (HasNonZeroVector(dynEnt.mass.productsOfInertia))
            AppendFloat3Field(out, "prodofinertia", dynEnt.mass.productsOfInertia);
    }

    void AppendDynModelPhysPreset(std::string& out, const DynEntityDef& dynEnt)
    {
        if (!dynEnt.physPreset || (dynEnt.xModel && dynEnt.xModel->physPreset == dynEnt.physPreset))
            return;

        const auto* physPresetName = NameOf(dynEnt.physPreset);
        if (physPresetName && *physPresetName)
            out += std::format("\"physPreset\" \"{}\"\n", physPresetName);
    }

    void AppendDynModelEntity(std::string& out, const DynEntityDef& dynEnt)
    {
        const auto* modelName = NameOf(dynEnt.xModel);
        const auto typeName = DynEntityTypeName(dynEnt.type);
        if (!modelName || !*modelName || typeName.empty())
            return;

        const auto angles = FindDynEntityAngles(dynEnt);
        out += "{\n";
        AppendDynModelPhysPreset(out, dynEnt);
        AppendFloat3Field(out, "origin", dynEnt.pose.origin);
        out += std::format("\"type\" \"{}\"\n", typeName);
        out += std::format("\"angles\" \"{} {} {}\"\n", FormatAngle(angles[0]), FormatAngle(angles[1]), FormatAngle(angles[2]));

        if (DynEntityQuatError(dynEnt, angles) != 0u)
        {
            const auto& quat = dynEnt.pose.quat;
            out += std::format("\"quat\" \"{:.9g} {:.9g} {:.9g} {:.9g}\"\n", quat[0], quat[1], quat[2], quat[3]);
        }

        if (dynEnt.health != 0)
            out += std::format("\"health\" \"{}\"\n", dynEnt.health);
        if (const auto* destroyFxName = NameOf(dynEnt.destroyFx); destroyFxName && *destroyFxName)
            out += std::format("\"destroyEfx\" \"{}\"\n", destroyFxName);
        AppendDynEntityMassFields(out, dynEnt);
        out += std::format("\"model\" \"{}\"\n", modelName);
        out += "\"classname\" \"dyn_model\"\n";
        out += "}\n";
    }

    void AppendDynBrushEntity(std::string& out, const DynEntityDef& dynEnt)
    {
        const auto typeName = DynEntityTypeName(dynEnt.type);
        if (typeName.empty())
            return;

        const auto angles = FindDynEntityAngles(dynEnt);
        out += "{\n";
        if (const auto* physPresetName = NameOf(dynEnt.physPreset); physPresetName && *physPresetName && std::string_view(physPresetName) != "default")
            out += std::format("\"physPreset\" \"{}\"\n", physPresetName);
        AppendFloat3Field(out, "origin", dynEnt.pose.origin);
        out += std::format("\"type\" \"{}\"\n", typeName);
        out += std::format("\"angles\" \"{} {} {}\"\n", FormatAngle(angles[0]), FormatAngle(angles[1]), FormatAngle(angles[2]));
        if (DynEntityQuatError(dynEnt, angles) != 0u)
        {
            const auto& quat = dynEnt.pose.quat;
            out += std::format("\"quat\" \"{:.9g} {:.9g} {:.9g} {:.9g}\"\n", quat[0], quat[1], quat[2], quat[3]);
        }

        if (dynEnt.health != 0)
            out += std::format("\"health\" \"{}\"\n", dynEnt.health);
        if (const auto* destroyFxName = NameOf(dynEnt.destroyFx); destroyFxName && *destroyFxName)
            out += std::format("\"destroyEfx\" \"{}\"\n", destroyFxName);
        AppendDynEntityMassFields(out, dynEnt);
        if (dynEnt.physicsBrushModel != 0u)
            out += std::format("\"physicsmodel\" \"*{}\"\n", dynEnt.physicsBrushModel);
        out += std::format("\"model\" \"*{}\"\n", dynEnt.brushModel);
        out += "\"classname\" \"dyn_brushmodel\"\n";
        out += "}\n";
    }

    void AppendDynModelEntities(std::string& out, const clipMap_t* clipMap)
    {
        if (!clipMap || (!clipMap->dynEntDefList[0] && !clipMap->dynEntDefList[1]))
            return;

        if (!out.empty() && out.back() != '\n')
            out += '\n';

        // dyn_model source entities are consumed into clipMap dynEnt arrays by
        // linker_pc. Reconstruct the source-side entity blocks from the runtime
        // model dynents so dumped BSPs remain useful in Radiant and relinking.
        if (clipMap->dynEntDefList[0])
        {
            for (auto dynEntIndex = 0uz; dynEntIndex < clipMap->dynEntCount[0]; dynEntIndex++)
                AppendDynModelEntity(out, clipMap->dynEntDefList[0][dynEntIndex]);
        }

        if (clipMap->dynEntDefList[1])
        {
            for (auto dynEntIndex = 0uz; dynEntIndex < clipMap->dynEntCount[1]; dynEntIndex++)
                AppendDynBrushEntity(out, clipMap->dynEntDefList[1][dynEntIndex]);
        }
    }

    [[nodiscard]] std::vector<std::byte> BuildEntities(const MapEnts& mapEnts, const clipMap_t* clipMap, const GfxWorld* world)
    {
        auto entityCharCount = PositiveCount(mapEnts.numEntityChars);
        if (entityCharCount > 0uz && mapEnts.entityString && mapEnts.entityString[entityCharCount - 1uz] == '\0')
            entityCharCount--;

        std::string entities;
        if (mapEnts.entityString && entityCharCount > 0uz)
            entities.assign(mapEnts.entityString, entityCharCount);

        AppendStaticModelEntities(entities, clipMap, world);
        AppendDynModelEntities(entities, clipMap);
        if (!entities.empty() && entities.back() != '\n')
            entities += '\n';

        std::vector<std::byte> out;
        AppendBytes(out, entities.data(), entities.size());
        out.emplace_back(std::byte{0});
        return out;
    }

    void AppendLiteralRle(std::vector<std::byte>& out, const char* data, const size_t size)
    {
        auto offset = 0uz;
        while (offset < size)
        {
            const auto chunkSize = std::min(127uz, size - offset);
            const auto marker = static_cast<uint8_t>(~chunkSize);
            Append(out, marker);
            AppendBytes(out, data + offset, chunkSize);
            offset += chunkSize;
        }
    }

    [[nodiscard]] std::vector<std::byte> BuildGameWorldSpPath(const GameWorldSp& gameWorld)
    {
        std::vector<std::byte> out;
        const uint32_t version = 8u;
        const auto nodeCount = static_cast<uint16_t>(std::min(gameWorld.path.nodeCount, static_cast<unsigned>(std::numeric_limits<uint16_t>::max())));

        Append(out, version);
        Append(out, nodeCount);

        for (auto nodeIndex = 0uz; nodeIndex < nodeCount; nodeIndex++)
        {
            const auto& node = gameWorld.path.nodes[nodeIndex];
            const auto linkCount = node.constant.totalLinkCount;
            Append(out, linkCount);

            for (auto linkIndex = 0uz; linkIndex < linkCount; linkIndex++)
            {
                const auto& link = node.constant.Links[linkIndex];
                Append(out, link.nodeNum);
                Append(out, link.fDist);
            }
        }

        AppendLiteralRle(out, gameWorld.path.pathVis, PositiveCount(gameWorld.path.visBytes));
        return out;
    }

    void AppendPrimaryLight(std::vector<std::byte>& out, const ComPrimaryLight& light)
    {
        constexpr auto TYPE_OFFSET = 0uz;
        constexpr auto CAN_USE_SHADOW_MAP_OFFSET = 1uz;
        constexpr auto UNUSED_OFFSET = 2uz;
        constexpr auto COLOR_OFFSET = 4uz;
        constexpr auto DIR_OFFSET = 16uz;
        constexpr auto ORIGIN_OFFSET = 28uz;
        constexpr auto RADIUS_OFFSET = 40uz;
        constexpr auto COS_HALF_FOV_OUTER_OFFSET = 44uz;
        constexpr auto COS_HALF_FOV_INNER_OFFSET = 48uz;
        constexpr auto EXPONENT_OFFSET = 52uz;
        constexpr auto ROTATION_LIMIT_OFFSET = 56uz;
        constexpr auto TRANSLATION_LIMIT_OFFSET = 60uz;
        constexpr auto DEF_NAME_OFFSET = 64uz;
        constexpr auto DEF_NAME_SIZE = 64uz;

        const auto baseOffset = out.size();
        out.resize(out.size() + IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE, std::byte{});

        out[baseOffset + TYPE_OFFSET] = static_cast<std::byte>(light.type);
        out[baseOffset + CAN_USE_SHADOW_MAP_OFFSET] = static_cast<std::byte>(light.canUseShadowMap);
        out[baseOffset + UNUSED_OFFSET] = static_cast<std::byte>(light.unused);
        out[baseOffset + UNUSED_OFFSET + 1uz] = std::byte{};

        // The v22 BSP stores DiskPrimaryLight, not the runtime ComPrimaryLight
        // layout. cosHalfFovExpanded is derived by the linker from outer FOV and
        // rotationLimit, while exponent is stored as a 32-bit disk field.
        WriteBytesAt(out, baseOffset + COLOR_OFFSET, light.color, sizeof(light.color));
        WriteBytesAt(out, baseOffset + DIR_OFFSET, light.dir, sizeof(light.dir));
        WriteBytesAt(out, baseOffset + ORIGIN_OFFSET, light.origin, sizeof(light.origin));
        WriteAt(out, baseOffset + RADIUS_OFFSET, light.radius);
        WriteAt(out, baseOffset + COS_HALF_FOV_OUTER_OFFSET, light.cosHalfFovOuter);
        WriteAt(out, baseOffset + COS_HALF_FOV_INNER_OFFSET, light.cosHalfFovInner);
        const auto exponent = static_cast<int32_t>(static_cast<unsigned char>(light.exponent));
        WriteAt(out, baseOffset + EXPONENT_OFFSET, exponent);
        WriteAt(out, baseOffset + ROTATION_LIMIT_OFFSET, light.rotationLimit);
        WriteAt(out, baseOffset + TRANSLATION_LIMIT_OFFSET, light.translationLimit);
        if (light.defName)
        {
            const auto defNameLength = std::min(std::strlen(light.defName), DEF_NAME_SIZE - 1uz);
            WriteBytesAt(out, baseOffset + DEF_NAME_OFFSET, light.defName, defNameLength);
        }
    }

    [[nodiscard]] std::vector<std::byte> BuildPrimaryLights(const ComWorld& comWorld)
    {
        if (comWorld.primaryLightCount <= 0u || !comWorld.primaryLights)
            return {};

        std::vector<std::byte> out;
        out.reserve(static_cast<size_t>(comWorld.primaryLightCount) * IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE);
        for (auto lightIndex = 0uz; lightIndex < comWorld.primaryLightCount; lightIndex++)
            AppendPrimaryLight(out, comWorld.primaryLights[lightIndex]);
        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildLightRegionCounts(const GfxWorld& world, const unsigned primaryLightCount)
    {
        std::vector<std::byte> out;
        out.reserve(primaryLightCount);

        for (auto lightIndex = 0uz; lightIndex < primaryLightCount; lightIndex++)
        {
            const auto hullCount =
                world.lightRegion && lightIndex < world.primaryLightCount && world.lightRegion[lightIndex].hulls ? world.lightRegion[lightIndex].hullCount : 0u;
            out.emplace_back(static_cast<std::byte>(std::min(hullCount, 0xFFu)));
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildLightRegionHulls(const GfxWorld& world, const unsigned primaryLightCount)
    {
        std::vector<std::byte> out;
        if (!world.lightRegion)
            return out;

        for (auto lightIndex = 0uz; lightIndex < primaryLightCount && lightIndex < world.primaryLightCount; lightIndex++)
        {
            const auto& region = world.lightRegion[lightIndex];
            const auto hullCount = region.hulls ? std::min(region.hullCount, 0xFFu) : 0u;
            for (auto hullIndex = 0uz; hullIndex < hullCount; hullIndex++)
            {
                const auto& hull = region.hulls[hullIndex];
                const auto axisCount = hull.axis ? hull.axisCount : 0u;
                AppendBytes(out, hull.kdopMidPoint, sizeof(hull.kdopMidPoint));
                AppendBytes(out, hull.kdopHalfSize, sizeof(hull.kdopHalfSize));
                Append(out, axisCount);
            }
        }

        return out;
    }

    [[nodiscard]] std::vector<std::byte> BuildLightRegionAxes(const GfxWorld& world, const unsigned primaryLightCount)
    {
        std::vector<std::byte> out;
        if (!world.lightRegion)
            return out;

        for (auto lightIndex = 0uz; lightIndex < primaryLightCount && lightIndex < world.primaryLightCount; lightIndex++)
        {
            const auto& region = world.lightRegion[lightIndex];
            const auto hullCount = region.hulls ? std::min(region.hullCount, 0xFFu) : 0u;
            for (auto hullIndex = 0uz; hullIndex < hullCount; hullIndex++)
            {
                const auto& hull = region.hulls[hullIndex];
                if (hull.axis)
                    AppendBytes(out, hull.axis, static_cast<size_t>(hull.axisCount) * sizeof(GfxLightRegionAxis));
            }
        }

        return out;
    }

    void AddLump(std::vector<BspLump>& lumps, const IW3::d3dbsp::LumpType id, std::vector<std::byte>&& data)
    {
        if (!data.empty())
            lumps.emplace_back(id, std::move(data));
    }

    [[nodiscard]] size_t LumpOrderIndex(const IW3::d3dbsp::LumpType id)
    {
        for (auto i = 0uz; i < IW3::d3dbsp::LUMP_WRITE_ORDER.size(); i++)
        {
            if (IW3::d3dbsp::LUMP_WRITE_ORDER[i] == id)
                return i;
        }

        return IW3::d3dbsp::LUMP_WRITE_ORDER.size();
    }

    void SortLumps(std::vector<BspLump>& lumps)
    {
        std::stable_sort(lumps.begin(),
                         lumps.end(),
                         [](const BspLump& left, const BspLump& right)
                         {
                             return LumpOrderIndex(left.id) < LumpOrderIndex(right.id);
                         });
    }

    void WriteBsp(std::ostream& stream, std::vector<BspLump> lumps)
    {
        SortLumps(lumps);

        const auto lumpCount = static_cast<uint32_t>(lumps.size());
        stream::Write(stream, IW3::d3dbsp::BSP_MAGIC.data(), IW3::d3dbsp::BSP_MAGIC.size());
        stream::WriteValue(stream, IW3::d3dbsp::BSP_VERSION);
        stream::WriteValue(stream, lumpCount);

        for (const auto& lump : lumps)
        {
            const auto id = std::to_underlying(lump.id);
            const auto size = static_cast<uint32_t>(lump.data.size());
            stream::WriteValue(stream, id);
            stream::WriteValue(stream, size);
        }

        const std::byte padding[3]{};
        for (const auto& lump : lumps)
        {
            stream::Write(stream, lump.data.data(), lump.data.size());

            const auto paddingSize = (4uz - lump.data.size() % 4uz) % 4uz;
            if (paddingSize > 0)
                stream::Write(stream, padding, paddingSize);
        }
    }
} // namespace

namespace map_d3dbsp
{
    template<typename Matches> std::vector<std::string> FindSunDvarTexts(const double center, const Matches& matches, const size_t limit)
    {
        std::vector<std::string> result;
        if (center == 0.0 && matches(0.0f))
            result.emplace_back("0");

        const auto exponent = static_cast<int>(std::floor(std::log10(std::abs(center != 0.0 ? center : 1.0))));
        for (auto precision = 1; precision <= 9 && result.size() < limit; precision++)
        {
            const auto decimals = std::max(0, precision - 1 - exponent);
            const auto unit = std::pow(10.0, exponent - precision + 1);
            const auto rounded = std::round(center / unit);
            for (auto step = 0; step <= 40 && result.size() < limit; step++)
            {
                for (const auto direction : {1, -1})
                {
                    if (step == 0 && direction < 0)
                        continue;

                    auto text = std::format("{:.{}f}", (rounded + direction * step) * unit, decimals);
                    if (matches(sun::ParseFloat(text)) && std::ranges::find(result, text) == result.end())
                        result.emplace_back(std::move(text));
                }
            }
        }

        return result;
    }

    template<typename Matches> std::string FindSunDvarText(const double center, const Matches& matches)
    {
        if (center == 0.0 && matches(0.0f))
            return "0";

        const auto exponent = static_cast<int>(std::floor(std::log10(std::abs(center != 0.0 ? center : 1.0))));
        for (auto precision = 1; precision <= 9; precision++)
        {
            const auto decimals = std::max(0, precision - 1 - exponent);
            const auto unit = std::pow(10.0, exponent - precision + 1);
            const auto rounded = std::round(center / unit);
            for (auto step = 0; step <= 40; step++)
            {
                for (const auto direction : {1, -1})
                {
                    if (step == 0 && direction < 0)
                        continue;

                    auto text = std::format("{:.{}f}", (rounded + direction * step) * unit, decimals);
                    if (matches(sun::ParseFloat(text)))
                        return text;
                }
            }
        }

        return std::format("{:.9g}", center);
    }

    std::string AssetName(const char* name)
    {
        return name && name[0] == ',' ? std::string(&name[1]) : std::string(name ? name : "");
    }

    void DumpSunFile(AssetDumpingContext& context, const GfxWorld& world)
    {
        const auto& flare = world.sun;
        if (!flare.hasValidData)
            return;

        const auto assetFile = context.OpenAssetFile(sun::GetFileNameForWorld(world.name));
        if (!assetFile)
            return;

        auto& stream = *assetFile;
        const auto writeDvar = [&stream](const char* name, const std::string& value)
        {
            stream << name << " \"" << value << "\"\n";
        };
        const auto writeValue = [&writeDvar](const char* name, const float value)
        {
            writeDvar(name,
                      FindSunDvarText(value,
                                      [value](const float parsed)
                                      {
                                          return parsed == value;
                                      }));
        };
        const auto writeSize = [&writeDvar](const char* name, const float halfSize)
        {
            writeDvar(name,
                      FindSunDvarText(static_cast<double>(halfSize) * 2.0,
                                      [halfSize](const float parsed)
                                      {
                                          return sun::HalfSize(parsed) == halfSize;
                                      }));
        };
        const auto writeAngle = [&writeDvar](const char* name, const float dot)
        {
            writeDvar(name,
                      FindSunDvarText(std::acos(std::clamp(static_cast<double>(dot), -1.0, 1.0)) / 0.01745329238474369,
                                      [dot](const float parsed)
                                      {
                                          return sun::AngleToDot(parsed) == dot;
                                      }));
        };
        const auto writeTime = [&writeDvar](const char* name, const int milliseconds)
        {
            writeDvar(name,
                      FindSunDvarText(static_cast<double>(milliseconds) / 1000.0,
                                      [milliseconds](const float parsed)
                                      {
                                          return sun::SecondsToMilliseconds(parsed) == milliseconds;
                                      }));
        };

        writeDvar(sun::DVAR_SPRITE_SHADER, flare.spriteMaterial ? AssetName(flare.spriteMaterial->info.name) : "");
        writeValue(sun::DVAR_SPRITE_SIZE, flare.spriteSize);
        writeDvar(sun::DVAR_FLARE_SHADER, flare.flareMaterial ? AssetName(flare.flareMaterial->info.name) : "");
        writeSize(sun::DVAR_FLARE_MIN_SIZE, flare.flareMinSize);
        writeAngle(sun::DVAR_FLARE_MIN_ANGLE, flare.flareMinDot);
        writeSize(sun::DVAR_FLARE_MAX_SIZE, flare.flareMaxSize);
        writeAngle(sun::DVAR_FLARE_MAX_ANGLE, flare.flareMaxDot);
        writeValue(sun::DVAR_FLARE_MAX_ALPHA, flare.flareMaxAlpha);
        writeTime(sun::DVAR_FLARE_FADE_IN, flare.flareFadeInTime);
        writeTime(sun::DVAR_FLARE_FADE_OUT, flare.flareFadeOutTime);
        writeAngle(sun::DVAR_BLIND_MIN_ANGLE, flare.blindMinDot);
        writeAngle(sun::DVAR_BLIND_MAX_ANGLE, flare.blindMaxDot);
        writeValue(sun::DVAR_BLIND_MAX_DARKEN, flare.blindMaxDarken);
        writeTime(sun::DVAR_BLIND_FADE_IN, flare.blindFadeInTime);
        writeTime(sun::DVAR_BLIND_FADE_OUT, flare.blindFadeOutTime);
        writeAngle(sun::DVAR_GLARE_MIN_ANGLE, flare.glareMinDot);
        writeAngle(sun::DVAR_GLARE_MAX_ANGLE, flare.glareMaxDot);
        writeValue(sun::DVAR_GLARE_MAX_LIGHTEN, flare.glareMaxLighten);
        writeTime(sun::DVAR_GLARE_FADE_IN, flare.glareFadeInTime);
        writeTime(sun::DVAR_GLARE_FADE_OUT, flare.glareFadeOutTime);

        const auto& forward = flare.sunFxPosition;
        const auto pitchCenter = -std::asin(std::clamp(static_cast<double>(forward[2]), -1.0, 1.0)) / 0.01745329238474369;
        const auto yawCenter = std::atan2(static_cast<double>(forward[1]), static_cast<double>(forward[0])) / 0.01745329238474369;

        struct SunAngleForm
        {
            double pitch;
            double yaw;
        };

        const SunAngleForm forms[]{
            {pitchCenter,          yawCenter        },
            {-180.0 - pitchCenter, yawCenter + 180.0},
            {180.0 - pitchCenter,  yawCenter - 180.0},
            {pitchCenter - 360.0,  yawCenter        },
            {pitchCenter + 360.0,  yawCenter        },
        };

        std::string position;
        for (const auto& form : forms)
        {
            const auto pitches = FindSunDvarTexts(
                form.pitch,
                [&forward](const float pitch)
                {
                    return sun::AnglesToForward(pitch, 0.0f)[2] == forward[2];
                },
                32u);

            for (const auto turn : {0.0, 360.0, -360.0, 720.0})
            {
                for (const auto& pitchText : pitches)
                {
                    if (!position.empty())
                        break;

                    const auto pitch = sun::ParseFloat(pitchText);
                    const auto yaws = FindSunDvarTexts(
                        form.yaw + turn,
                        [pitch, &forward](const float yaw)
                        {
                            const auto candidate = sun::AnglesToForward(pitch, yaw);
                            return candidate[0] == forward[0] && candidate[1] == forward[1];
                        },
                        1u);
                    if (!yaws.empty())
                        position = std::format("{} {} 0", pitchText, yaws.front());
                }
            }

            if (!position.empty())
                break;
        }

        if (position.empty())
            con::warn("Could not find the angles of the sun effect of \"{}\"", world.name);
        else
            writeDvar(sun::DVAR_FX_POSITION, position);
    }

    void DumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<GfxWorld>& asset)
    {
        const auto* world = asset.Asset();
        const auto* clipMapInfo = context.m_zone.m_pools.GetAsset<AssetClipMapPvs>(asset.m_name);
        const auto* comWorldInfo = context.m_zone.m_pools.GetAsset<AssetComWorld>(asset.m_name);
        const auto* mapEntsInfo = context.m_zone.m_pools.GetAsset<AssetMapEnts>(asset.m_name);
        const auto* gameWorldSpInfo = context.m_zone.m_pools.GetAsset<AssetGameWorldSp>(asset.m_name);
        const auto* clipMap = clipMapInfo ? clipMapInfo->Asset() : nullptr;
        const auto* comWorld = comWorldInfo ? comWorldInfo->Asset() : nullptr;
        const auto* mapEnts = mapEntsInfo ? mapEntsInfo->Asset() : nullptr;
        const auto* gameWorldSp = gameWorldSpInfo ? gameWorldSpInfo->Asset() : nullptr;
        // A raw d3dbsp is reconstructed from several loaded map assets. GfxWorld
        // alone does not contain enough data.
        assert(world);
        assert(clipMap);
        assert(comWorld);
        assert(mapEnts);
        if (!world || !clipMap || !comWorld || !mapEnts)
            return;

        // Lump 43 is ComWorld primary-light data. Light-region lumps are sized
        // by GfxWorld::primaryLightCount, which can be smaller than the ComWorld
        // record count in stock BSPs.
        const auto worldPrimaryLightCount = world->primaryLightCount;
        const auto lightmapPageLayout = BuildLightmapPageLayout(*world);
        const auto surfaceLightmapRemaps = BuildSurfaceLightmapRemaps(*world, lightmapPageLayout);
        const auto vertexLightmapRemaps = BuildVertexLightmapRemaps(*world, surfaceLightmapRemaps);

        std::vector<BspLump> lumps;

        AddLump(lumps, LUMP_MATERIALS, BuildMaterials(*clipMap));
        AddLump(lumps, LUMP_PLANES, BuildPlanes(*clipMap));
        AddLump(lumps, LUMP_BRUSHSIDES, BuildBrushSideData(*clipMap));
        AddLump(lumps, LUMP_BRUSHSIDE_EDGE_COUNTS, BuildBrushEdgeCounts(*clipMap));
        AddLump(lumps, LUMP_BRUSHEDGES, BuildBrushEdges(*clipMap));
        AddLump(lumps, LUMP_BRUSHES, BuildBrushHeaders(*clipMap));
        AddLump(lumps, LUMP_NODES, BuildClipNodes(*clipMap, *world));
        AddLump(lumps, LUMP_LEAFS, BuildClipLeafs(*clipMap, world));
        AddLump(lumps, LUMP_LEAFBRUSHES, BuildLeafBrushes(*clipMap));
        AddLump(lumps, LUMP_COLLISIONVERTS, BuildCollisionVerts(*clipMap));
        AddLump(lumps, LUMP_COLLISIONTRIS, BuildCollisionTriIndices(*clipMap));
        AddLump(lumps, LUMP_COLLISION_EDGE_WALKABLE, BuildCollisionTriEdgeIsWalkable(*clipMap));
        AddLump(lumps, LUMP_COLLISIONBORDERS, BuildCollisionBorders(*clipMap));
        AddLump(lumps, LUMP_COLLISIONPARTITIONS, BuildCollisionPartitions(*clipMap));
        AddLump(lumps, LUMP_COLLISIONAABBS, BuildCollisionAabbTrees(*clipMap));

        AddLump(lumps, LUMP_LIGHTGRID_HEADER, BuildLightGridHeader(*world));
        AddLump(lumps, LUMP_LIGHTGRID_ROWS, BuildLightGridRawRows(*world));
        AddLump(lumps, LUMP_LIGHTMAPS, BuildLightmapImages(*world, lightmapPageLayout));
        AddLump(lumps, LUMP_LIGHTGRID_ENTRIES, BuildLightGridEntries(*world));
        AddLump(lumps, LUMP_LIGHTGRID_COLORS, BuildLightGridColors(*world));
        AddLump(lumps, LUMP_LAYERED_TRI_SOUPS, BuildSurfaces(clipMap, *world, surfaceLightmapRemaps));
        AddLump(lumps, LUMP_LAYERED_VERTS, BuildVertices(*world, vertexLightmapRemaps));
        AddLump(lumps, LUMP_LAYERED_INDICES, BuildIndices(*world));
        const auto rawAabbTrees = BuildRawWorldAabbTrees(*world);
        if (CanReuseAabbSurfaceRangesForLegacyLump(*world))
            AddLump(lumps, LUMP_LAYERED_AABBTREES, BuildAabbTrees(rawAabbTrees));
        AddLump(lumps, LUMP_CELLS, BuildCells(*world, rawAabbTrees));
        AddLump(lumps, LUMP_PORTALS, BuildPortals(clipMap, *world));
        AddLump(lumps, LUMP_PORTALVERTS, BuildPortalVerts(*world));
        AddLump(lumps, LUMP_MODELS, BuildBrushModels(clipMap, *world));
        AddLump(lumps, LUMP_SIMPLE_TRI_SOUPS, BuildSurfaces(clipMap, *world, surfaceLightmapRemaps));
        AddLump(lumps, LUMP_SIMPLE_VERTS, BuildVertices(*world, vertexLightmapRemaps));
        AddLump(lumps, LUMP_SIMPLE_INDICES, BuildIndices(*world));
        AddLump(lumps, LUMP_SIMPLE_AABBTREES, BuildAabbTrees(rawAabbTrees));
        auto reflectionProbeRecords = BuildReflectionProbeRecords(*world);
        AddLump(lumps, LUMP_REFLECTION_PROBES, std::move(reflectionProbeRecords.data));
        DumpReflectionProbeColorCorrections(context, reflectionProbeRecords.corrections);
        DumpUncorrectedReflectionProbes(context, world->name, reflectionProbeRecords.uncorrectedProbes);

        if (world->vld.data && world->vertexLayerDataSize > 0u)
        {
            const auto* data = reinterpret_cast<const std::byte*>(world->vld.data);
            AddLump(lumps, LUMP_VERTEX_LAYER_DATA, std::vector(data, data + world->vertexLayerDataSize));
        }

        AddLump(lumps, LUMP_ENTITIES, BuildEntities(*mapEnts, clipMap, world));
        AddLump(lumps, LUMP_PRIMARY_LIGHTS, BuildPrimaryLights(*comWorld));

        AddLump(lumps, LUMP_LIGHT_REGION_COUNTS, BuildLightRegionCounts(*world, worldPrimaryLightCount));
        AddLump(lumps, LUMP_LIGHT_REGION_HULLS, BuildLightRegionHulls(*world, worldPrimaryLightCount));
        AddLump(lumps, LUMP_LIGHT_REGION_AXES, BuildLightRegionAxes(*world, worldPrimaryLightCount));

        if (gameWorldSp)
            AddLump(lumps, LUMP_PATHCONNECTIONS, BuildGameWorldSpPath(*gameWorldSp));

        const auto assetFile = context.OpenAssetFile(asset.m_name);
        if (assetFile)
            WriteBsp(*assetFile, std::move(lumps));

        DumpSunFile(context, *world);
    }
} // namespace map_d3dbsp
