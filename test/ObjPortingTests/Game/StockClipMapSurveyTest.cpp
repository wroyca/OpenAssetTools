#include "ClipMapQueries.h"
#include "ClipMapTestUtils.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/ClipMapTransfer.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    struct Range
    {
        long long m_min = std::numeric_limits<long long>::max();
        long long m_max = std::numeric_limits<long long>::min();

        void Add(const long long value)
        {
            m_min = std::min(m_min, value);
            m_max = std::max(m_max, value);
        }

        [[nodiscard]] std::string Text() const
        {
            if (m_min > m_max)
                return "-";
            return std::format("{}..{}", m_min, m_max);
        }
    };

    bool BoundsExact(const float mins, const float maxs)
    {
        const float mid = (mins + maxs) * 0.5f;
        const float half = (maxs - mins) * 0.5f;
        return mid - half == mins && mid + half == maxs;
    }

    void Line(const std::string& map, const std::string& key, const std::string& value)
    {
        std::cout << std::format("CLIPSTAT\t{}\t{}\t{}\n", map, key, value);
    }

    void SurveyClipMap(const std::string& map, const IW3::clipMap_t& cm)
    {
        Line(map, "name", cm.name);
        Line(map,
             "counts",
             std::format("planes={} smodels={} materials={} sides={} edges={} nodes={} leafs={} lbnodes={} leafbrushes={} leafsurfaces={} verts={} tris={} "
                         "borders={} partitions={} aabb={} cmodels={} brushes={} clusters={} clusterBytes={} vised={} dyn0={} dyn1={}",
                         cm.planeCount,
                         cm.numStaticModels,
                         cm.numMaterials,
                         cm.numBrushSides,
                         cm.numBrushEdges,
                         cm.numNodes,
                         cm.numLeafs,
                         cm.leafbrushNodesCount,
                         cm.numLeafBrushes,
                         cm.numLeafSurfaces,
                         cm.vertCount,
                         cm.triCount,
                         cm.borderCount,
                         cm.partitionCount,
                         cm.aabbTreeCount,
                         cm.numSubModels,
                         cm.numBrushes,
                         cm.numClusters,
                         cm.clusterBytes,
                         cm.vised,
                         cm.dynEntCount[0],
                         cm.dynEntCount[1]));
        Line(map,
             "runtime",
             std::format(
                 "isInUse={} box_brush={} checksum={:08x} mapEnts={}", cm.isInUse, cm.box_brush != nullptr, cm.checksum, cm.mapEnts ? cm.mapEnts->name : "-"));

        unsigned surfaceOr = 0, contentsOr = 0;
        std::map<unsigned, unsigned> surfaceTypes;
        for (auto i = 0u; i < cm.numMaterials; i++)
        {
            surfaceOr |= static_cast<unsigned>(cm.materials[i].surfaceFlags);
            contentsOr |= static_cast<unsigned>(cm.materials[i].contentFlags);
            surfaceTypes[(static_cast<unsigned>(cm.materials[i].surfaceFlags) >> 20) & 0x1F]++;
        }
        Line(map, "materials", std::format("surfaceOr={:08x} contentsOr={:08x} types={}", surfaceOr, contentsOr, surfaceTypes.size()));

        Range planeType, sideMaterial, sideAdjacent, sideEdgeCount;
        auto planeSignMismatch = 0u;
        for (auto i = 0; i < cm.planeCount; i++)
        {
            const auto& plane = cm.planes[i];
            planeType.Add(static_cast<unsigned char>(plane.type));
            unsigned bits = 0;
            for (auto j = 0; j < 3; j++)
            {
                if (plane.normal[j] < 0)
                    bits |= 1u << j;
            }
            if (bits != static_cast<unsigned char>(plane.signbits))
                planeSignMismatch++;
        }
        auto sidePlaneOutside = 0u;
        for (auto i = 0u; i < cm.numBrushSides; i++)
        {
            const auto& side = cm.brushsides[i];
            sideMaterial.Add(side.materialNum);
            sideAdjacent.Add(side.firstAdjacentSideOffset);
            sideEdgeCount.Add(static_cast<unsigned char>(side.edgeCount));
            if (side.plane < cm.planes || side.plane >= cm.planes + cm.planeCount)
                sidePlaneOutside++;
        }
        Line(map,
             "planes",
             std::format("type={} signMismatch={} sideMaterial={} sideAdjacent={} sideEdgeCount={} sidePlaneOutside={}",
                         planeType.Text(),
                         planeSignMismatch,
                         sideMaterial.Text(),
                         sideAdjacent.Text(),
                         sideEdgeCount.Text(),
                         sidePlaneOutside));

        Range edges;
        for (auto i = 0u; i < cm.numBrushEdges; i++)
            edges.Add(static_cast<unsigned char>(cm.brushEdges[i]));

        Range numSides, axialMaterial, axialAdjacent, axialEdgeCount, sideStart, edgeStart;
        auto boundsInexact = 0u, sidesOutside = 0u;
        unsigned brushContents = 0;
        for (auto i = 0u; i < cm.numBrushes; i++)
        {
            const auto& brush = cm.brushes[i];
            numSides.Add(brush.numsides);
            brushContents |= static_cast<unsigned>(brush.contents);
            for (auto a = 0; a < 2; a++)
            {
                for (auto b = 0; b < 3; b++)
                {
                    axialMaterial.Add(brush.axialMaterialNum[a][b]);
                    axialAdjacent.Add(brush.firstAdjacentSideOffsets[a][b]);
                    axialEdgeCount.Add(static_cast<unsigned char>(brush.edgeCount[a][b]));
                }
            }
            for (auto a = 0; a < 3; a++)
            {
                if (!BoundsExact(brush.mins[a], brush.maxs[a]))
                    boundsInexact++;
            }
            if (brush.numsides)
            {
                if (brush.sides < cm.brushsides || brush.sides + brush.numsides > cm.brushsides + cm.numBrushSides)
                    sidesOutside++;
                else
                    sideStart.Add(brush.sides - cm.brushsides);
            }
            if (brush.baseAdjacentSide)
                edgeStart.Add(brush.baseAdjacentSide - cm.brushEdges);
        }
        Line(map,
             "brushes",
             std::format(
                 "edges={} numSides={} axialMaterial={} axialAdjacent={} axialEdgeCount={} boundsInexactAxes={} sidesOutside={} contentsOr={:08x} edgeStart={}",
                 edges.Text(),
                 numSides.Text(),
                 axialMaterial.Text(),
                 axialAdjacent.Text(),
                 axialEdgeCount.Text(),
                 boundsInexact,
                 sidesOutside,
                 brushContents,
                 edgeStart.Text()));

        Range cluster, leafBrushNode, collAabb;
        auto leafBoundsInexact = 0u;
        unsigned leafBrushContents = 0, leafTerrainContents = 0;
        for (auto i = 0u; i < cm.numLeafs; i++)
        {
            const auto& leaf = cm.leafs[i];
            cluster.Add(leaf.cluster);
            leafBrushNode.Add(leaf.leafBrushNode);
            if (leaf.collAabbCount)
                collAabb.Add(leaf.firstCollAabbIndex + leaf.collAabbCount);
            leafBrushContents |= static_cast<unsigned>(leaf.brushContents);
            leafTerrainContents |= static_cast<unsigned>(leaf.terrainContents);
            for (auto a = 0; a < 3; a++)
            {
                if (!BoundsExact(leaf.mins[a], leaf.maxs[a]))
                    leafBoundsInexact++;
            }
        }
        Line(map,
             "leafs",
             std::format("cluster={} leafBrushNode={} collAabbEnd={} boundsInexactAxes={} brushContents={:08x} terrainContents={:08x}",
                         cluster.Text(),
                         leafBrushNode.Text(),
                         collAabb.Text(),
                         leafBoundsInexact,
                         leafBrushContents,
                         leafTerrainContents));

        Range lbCount, lbChild, lbAxis, lbStart;
        auto lbOutside = 0u;
        for (auto i = 0u; i < cm.leafbrushNodesCount; i++)
        {
            const auto& node = cm.leafbrushNodes[i];
            lbCount.Add(node.leafBrushCount);
            lbAxis.Add(static_cast<unsigned char>(node.axis));
            if (node.leafBrushCount > 0)
            {
                const auto* brushes = node.data.leaf.brushes;
                if (brushes < cm.leafbrushes || brushes + node.leafBrushCount > cm.leafbrushes + cm.numLeafBrushes)
                    lbOutside++;
                else
                    lbStart.Add(brushes - cm.leafbrushes);
            }
            else
            {
                lbChild.Add(node.data.children.childOffset[0]);
                lbChild.Add(node.data.children.childOffset[1]);
            }
        }
        Line(map,
             "leafbrushnodes",
             std::format(
                 "count={} axis={} child={} brushesOutside={} brushesStart={}", lbCount.Text(), lbAxis.Text(), lbChild.Text(), lbOutside, lbStart.Text()));

        Range partTris, partBorders, partFirstTri, triIndex, aabbChildren, aabbMaterial;
        auto partBordersOutside = 0u;
        for (auto i = 0; i < cm.partitionCount; i++)
        {
            const auto& partition = cm.partitions[i];
            partTris.Add(partition.triCount);
            partBorders.Add(partition.borderCount);
            partFirstTri.Add(partition.firstTri + partition.triCount);
            if (partition.borderCount && (partition.borders < cm.borders || partition.borders + partition.borderCount > cm.borders + cm.borderCount))
                partBordersOutside++;
        }
        for (auto i = 0; i < cm.triCount * 3; i++)
            triIndex.Add(cm.triIndices[i]);
        for (auto i = 0; i < cm.aabbTreeCount; i++)
        {
            aabbChildren.Add(cm.aabbTrees[i].childCount);
            aabbMaterial.Add(cm.aabbTrees[i].materialIndex);
        }
        Line(map,
             "terrain",
             std::format("partTris={} partBorders={} partTriEnd={} bordersOutside={} triIndex={} aabbChildren={} aabbMaterial={}",
                         partTris.Text(),
                         partBorders.Text(),
                         partFirstTri.Text(),
                         partBordersOutside,
                         triIndex.Text(),
                         aabbChildren.Text(),
                         aabbMaterial.Text()));

        std::set<std::string> models;
        auto modelReferences = 0u;
        for (auto i = 0u; i < cm.numStaticModels; i++)
        {
            const auto* model = cm.staticModelList[i].xmodel;
            if (model)
                models.emplace(model->name);
        }
        Line(map, "smodels", std::format("distinct={} references={}", models.size(), modelReferences));

        Range cmodelLeafNode;
        unsigned cmodelContents = 0;
        for (auto i = 0u; i < cm.numSubModels; i++)
        {
            cmodelLeafNode.Add(cm.cmodels[i].leaf.leafBrushNode);
            cmodelContents |= static_cast<unsigned>(cm.cmodels[i].leaf.brushContents | cm.cmodels[i].leaf.terrainContents);
        }
        Line(map, "cmodels", std::format("leafBrushNode={} contents={:08x}", cmodelLeafNode.Text(), cmodelContents));

        auto visibilityZero = 0u;
        for (auto i = 0; i < cm.clusterBytes * cm.numClusters; i++)
        {
            if (static_cast<unsigned char>(cm.visibility[i]) != 0xFF)
                visibilityZero++;
        }
        auto strayEdges = 0u, strayEdgesUsed = 0u;
        for (auto i = 0u; i < cm.numBrushes; i++)
        {
            const auto& brush = cm.brushes[i];
            if (!brush.baseAdjacentSide || (brush.baseAdjacentSide >= cm.brushEdges && brush.baseAdjacentSide < cm.brushEdges + cm.numBrushEdges))
                continue;
            strayEdges++;
            auto used = false;
            for (auto a = 0; a < 2; a++)
                for (auto b = 0; b < 3; b++)
                    used = used || brush.edgeCount[a][b] != 0;
            for (auto j = 0u; j < brush.numsides; j++)
                used = used || brush.sides[j].edgeCount != 0;
            if (used)
                strayEdgesUsed++;
        }
        auto surface40 = 0u;
        for (auto i = 0u; i < cm.numMaterials; i++)
        {
            if (cm.materials[i].surfaceFlags & 0x40)
                surface40++;
        }
        std::set<std::string> surface40Names;
        for (auto i = 0u; i < cm.numMaterials && surface40Names.size() < 4; i++)
        {
            if (cm.materials[i].surfaceFlags & 0x40)
                surface40Names.emplace(cm.materials[i].material);
        }
        std::string names;
        for (const auto& name : surface40Names)
            names += name + " ";
        auto overflowNodes = 0u;
        std::string overflowAt;
        for (auto i = 0u; i < cm.leafbrushNodesCount; i++)
        {
            const auto& node = cm.leafbrushNodes[i];
            for (auto j = 0; j < node.leafBrushCount; j++)
            {
                if (node.data.leaf.brushes[j] >= cm.numBrushes)
                {
                    overflowNodes++;
                    overflowAt += std::format("{}:{}:{} ", i, node.leafBrushCount, node.data.leaf.brushes[j]);
                }
            }
        }
        Line(map,
             "box",
             std::format("boxLeafNode={} nodes={} overflow={} at {} boxBrushIsEnd={} boxModelLeafBrushContents={:08x} boxSides={} boxContents={:08x}",
                         cm.box_model.leaf.leafBrushNode,
                         cm.leafbrushNodesCount,
                         overflowNodes,
                         overflowAt,
                         cm.box_brush == cm.brushes + cm.numBrushes,
                         cm.box_model.leaf.brushContents,
                         cm.box_brush ? cm.box_brush->numsides : 0u,
                         cm.box_brush ? cm.box_brush->contents : 0));
        Line(map,
             "extra",
             std::format("visibilityNotFF={} strayEdges={} strayEdgesUsed={} surface40={} ({})", visibilityZero, strayEdges, strayEdgesUsed, surface40, names));
    }

    void SurveyClipMap4(const std::string& map, const IW4::clipMap_t& cm)
    {
        Line(map, "name", cm.name);
        Line(map,
             "counts",
             std::format("planes={} smodels={} smodelNodes={} materials={} sides={} edges={} nodes={} leafs={} lbnodes={} leafbrushes={} leafsurfaces={} "
                         "verts={} tris={} "
                         "borders={} partitions={} aabb={} cmodels={} brushes={} dyn0={} dyn1={} checksum={:08x}",
                         cm.planeCount,
                         cm.numStaticModels,
                         cm.smodelNodeCount,
                         cm.numMaterials,
                         cm.numBrushSides,
                         cm.numBrushEdges,
                         cm.numNodes,
                         cm.numLeafs,
                         cm.leafbrushNodesCount,
                         cm.numLeafBrushes,
                         cm.numLeafSurfaces,
                         cm.vertCount,
                         cm.triCount,
                         cm.borderCount,
                         cm.partitionCount,
                         cm.aabbTreeCount,
                         cm.numSubModels,
                         cm.numBrushes,
                         cm.dynEntCount[0],
                         cm.dynEntCount[1],
                         cm.checksum));
        Range fvs, glass, nodeChildren, nodeFirst;
        for (auto i = 0; i < cm.partitionCount; i++)
            fvs.Add(static_cast<unsigned char>(cm.partitions[i].firstVertSegment));
        for (auto i = 0u; i < cm.numBrushes; i++)
            glass.Add(cm.brushes[i].glassPieceIndex);
        auto modelLeaves = 0u, nodeLeaves = 0u;
        for (auto i = 0u; i < cm.smodelNodeCount; i++)
        {
            nodeChildren.Add(cm.smodelNodes[i].childCount);
            nodeFirst.Add(cm.smodelNodes[i].firstChild);
            if (cm.smodelNodes[i].firstChild >= cm.numStaticModels)
                nodeLeaves++;
            else
                modelLeaves++;
        }
        auto triggers = cm.mapEnts ? cm.mapEnts->trigger.count : 0u;
        Line(map,
             "iw4",
             std::format("firstVertSegment={} glass={} smodelNodeChildren={} smodelNodeFirst={} modelParents={} nodeParents={} triggers={} stages={}",
                         fvs.Text(),
                         glass.Text(),
                         nodeChildren.Text(),
                         nodeFirst.Text(),
                         modelLeaves,
                         nodeLeaves,
                         triggers,
                         cm.mapEnts ? static_cast<int>(cm.mapEnts->stageCount) : -1));
        unsigned surfaceOr = 0, contentsOr = 0;
        for (auto i = 0u; i < cm.numMaterials; i++)
        {
            surfaceOr |= static_cast<unsigned>(cm.materials[i].surfaceFlags);
            contentsOr |= static_cast<unsigned>(cm.materials[i].contents);
        }
        Range sideAdjacent;
        for (auto i = 0u; i < cm.numBrushSides; i++)
            sideAdjacent.Add(static_cast<unsigned char>(cm.brushsides[i].firstAdjacentSideOffset));
        Line(map, "materials", std::format("surfaceOr={:08x} contentsOr={:08x} sideAdjacent={}", surfaceOr, contentsOr, sideAdjacent.Text()));
        auto overflow4 = 0u;
        std::string overflowAt4;
        for (auto i = 0u; i < cm.leafbrushNodesCount; i++)
        {
            const auto& node = cm.leafbrushNodes[i];
            for (auto j = 0; j < node.leafBrushCount; j++)
            {
                if (node.data.leaf.brushes[j] >= cm.numBrushes)
                {
                    overflow4++;
                    overflowAt4 += std::format("{}:{}:{} ", i, node.leafBrushCount, node.data.leaf.brushes[j]);
                }
            }
        }
        std::string portal;
        for (auto i = 0u; i < cm.numMaterials; i++)
        {
            if (cm.materials[i].surfaceFlags & 0x40)
                portal += std::string(cm.materials[i].name) + " ";
        }
        Line(map, "box", std::format("nodes={} overflow={} at {} surface40=({})", cm.leafbrushNodesCount, overflow4, overflowAt4, portal));

        auto exactMidHalf = 0u, total = 0u;
        for (auto i = 0u; i < cm.numBrushes; i++)
        {
            for (auto a = 0; a < 3; a++)
            {
                const auto& b = cm.brushBounds[i];
                const float mins = b.midPoint.v[a] - b.halfSize.v[a];
                const float maxs = b.midPoint.v[a] + b.halfSize.v[a];
                const float mid = (mins + maxs) * 0.5f;
                const float half = maxs - mid;
                total++;
                if (mid == b.midPoint.v[a] && half == b.halfSize.v[a])
                    exactMidHalf++;
            }
        }
        Line(map, "bounds", std::format("roundTripAxes={}/{}", exactMidHalf, total));
    }
} // namespace

TEST_CASE("IW4 stock clip maps", "[.stock][survey][clipmap]")
{
    const auto* root = std::getenv("OAT_IW4_PATH");
    if (!root)
        SKIP("OAT_IW4_PATH must be set");
    const auto directory = fs::path(root) / "zone" / "english";

    std::vector<std::string> maps;
    for (const auto& entry : fs::directory_iterator(directory))
    {
        const auto stem = entry.path().stem().string();
        if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
            maps.emplace_back(stem);
    }
    std::ranges::sort(maps);

    for (const auto& map : maps)
    {
        const auto zone = LoadStockZone(directory, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetClipMapMp>())
        {
            if (!asset->IsReference())
                SurveyClipMap4(map, *asset->Asset());
        }
    }
}

TEST_CASE("IW3 stock clip maps", "[.stock][survey][clipmap]")
{
    const auto* root = std::getenv("OAT_IW3_PATH");
    if (!root)
        SKIP("OAT_IW3_PATH must be set");
    const auto directory = fs::path(root) / "zone" / "english";

    std::vector<std::string> maps;
    for (const auto& entry : fs::directory_iterator(directory))
    {
        const auto stem = entry.path().stem().string();
        if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
            maps.emplace_back(stem);
    }
    std::ranges::sort(maps);

    for (const auto& map : maps)
    {
        const auto zone = LoadStockZone(directory, map);
        auto found = 0u;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
        {
            if (asset->IsReference())
                continue;
            SurveyClipMap(map, *asset->Asset());
            found++;
            const auto& cm = *asset->Asset();
            for (const auto* world : zone->m_pools.PoolAssets<IW3::AssetGfxWorld>())
            {
                if (world->IsReference())
                    continue;
                const auto& dpvs = world->Asset()->dpvs;
                auto sameModel = 0u, sameOrigin = 0u;
                const auto count = std::min(dpvs.smodelCount, cm.numStaticModels);
                for (auto i = 0u; i < count; i++)
                {
                    if (dpvs.smodelDrawInsts[i].model == cm.staticModelList[i].xmodel)
                        sameModel++;
                    const auto& origin = dpvs.smodelDrawInsts[i].placement.origin;
                    if (origin[0] == cm.staticModelList[i].origin[0] && origin[1] == cm.staticModelList[i].origin[1]
                        && origin[2] == cm.staticModelList[i].origin[2])
                        sameOrigin++;
                }
                Line(map, "gfxsmodels", std::format("gfx={} clip={} sameModel={} sameOrigin={}", dpvs.smodelCount, cm.numStaticModels, sameModel, sameOrigin));
            }
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMap>())
        {
            if (asset->IsReference())
                continue;
            Line(map, "nonpvs", asset->m_name);
        }
        CHECK(found == 1u);
    }
}

namespace
{
    std::string PlainName(const char* name)
    {
        const std::string text = name ? name : "";
        return text.starts_with(',') ? text.substr(1) : text;
    }

    std::optional<std::string> CompareDynamicEntities(const IW3::clipMap_t& source, const IW4::clipMap_t& converted)
    {
        for (auto list = 0u; list < 2u; list++)
        {
            if (source.dynEntCount[list] != converted.dynEntCount[list])
                return std::format("list {} counts {} and {}", list, source.dynEntCount[list], converted.dynEntCount[list]);
            if (source.dynEntCount[list] && (!converted.dynEntPoseList[list] || !converted.dynEntClientList[list] || !converted.dynEntCollList[list]))
                return std::format("list {} has no runtime storage", list);
            for (auto i = 0u; i < source.dynEntCount[list]; i++)
            {
                const auto& a = source.dynEntDefList[list][i];
                const auto& b = converted.dynEntDefList[list][i];
                if (static_cast<int>(a.type) != static_cast<int>(b.type) || std::memcmp(&a.pose, &b.pose, sizeof(a.pose)) != 0 || a.brushModel != b.brushModel
                    || a.physicsBrushModel != b.physicsBrushModel || a.health != b.health || std::memcmp(&a.mass, &b.mass, sizeof(a.mass)) != 0
                    || a.contents != b.contents)
                    return std::format("list {} entity {} differs", list, i);
                if ((a.xModel == nullptr) != (b.xModel == nullptr) || (a.destroyFx == nullptr) != (b.destroyFx == nullptr) || !b.physPreset)
                    return std::format("list {} entity {} lost a dependency", list, i);
                const auto reference = a.xModel && a.xModel->name && a.xModel->name[0] == ',';
                if (a.xModel && (!b.xModel->name || (reference ? b.xModel->numLods == 0 : b.xModel->numLods != a.xModel->numLods)))
                    return std::format("list {} entity {} has another model: \"{}\" with {} lods for \"{}\" with {}",
                                       list,
                                       i,
                                       b.xModel->name ? b.xModel->name : "",
                                       static_cast<int>(b.xModel->numLods),
                                       a.xModel->name,
                                       static_cast<int>(a.xModel->numLods));
            }
        }
        return std::nullopt;
    }

    void SurveyDynamicEntities(const std::string& map,
                               const Zone& zone,
                               const std::vector<const Zone*>& dependencies,
                               const XAssetInfo<IW3::clipMap_t>& clipAsset,
                               const std::set<const XAssetInfoGeneric*>& convertibleModels,
                               SearchPaths* resources,
                               const porting::DestinationStock& stock)
    {
        const auto& cm = *clipAsset.Asset();
        std::map<std::string, unsigned> categories;
        std::set<std::string> models, presets, effects;
        auto total = 0u, pieces = 0u;
        std::map<std::tuple<std::string, std::string, std::string, int, unsigned>, std::pair<unsigned, unsigned>> configurations;
        for (auto list = 0u; list < 2u; list++)
        {
            for (auto i = 0u; i < cm.dynEntCount[list]; i++)
            {
                const auto& def = cm.dynEntDefList[list][i];
                total++;
                categories[std::format("{}{}",
                                       list ? "brush-" : "model-",
                                       def.type == IW3::DYNENT_TYPE_DESTRUCT  ? "destruct"
                                       : def.type == IW3::DYNENT_TYPE_CLUTTER ? "clutter"
                                                                              : "other")]++;
                if (def.xModel)
                    models.emplace(PlainName(def.xModel->name));
                if (def.physPreset)
                    presets.emplace(PlainName(def.physPreset->name));
                if (def.destroyFx)
                    effects.emplace(PlainName(def.destroyFx->name));
                pieces += def.destroyPieces ? 1u : 0u;
                const auto key = std::make_tuple(def.xModel ? PlainName(def.xModel->name) : std::string("-"),
                                                 def.physPreset ? PlainName(def.physPreset->name) : std::string("-"),
                                                 def.destroyFx ? PlainName(def.destroyFx->name) : std::string("-"),
                                                 static_cast<int>(def.type),
                                                 list);
                auto& entry = configurations[key];
                if (entry.first == 0u)
                    entry.second = list * 0x10000u + i;
                entry.first++;
            }
        }
        std::string categoryText;
        for (const auto& [name, count] : categories)
            categoryText += std::format("{}{}={}", categoryText.empty() ? "" : ",", name, count);
        Line(map,
             "dynEnts",
             std::format("total={} lists={},{} categories={} models={} presets={} effects={} pieces={} configurations={}",
                         total,
                         cm.dynEntCount[0],
                         cm.dynEntCount[1],
                         categoryText.empty() ? "-" : categoryText,
                         models.size(),
                         presets.size(),
                         effects.size(),
                         pieces,
                         configurations.size()));

        std::vector<const Zone*> scope{&zone};
        scope.insert(scope.end(), dependencies.begin(), dependencies.end());
        const auto bareClipMap = [&cm](IW3::clipMap_t& copy)
        {
            copy = cm;
            copy.numStaticModels = 0;
            copy.staticModelList = nullptr;
            copy.mapEnts = nullptr;
            for (auto list = 0; list < 2; list++)
            {
                copy.dynEntCount[list] = 0;
                copy.dynEntDefList[list] = nullptr;
                copy.dynEntPoseList[list] = nullptr;
                copy.dynEntClientList[list] = nullptr;
                copy.dynEntCollList[list] = nullptr;
            }
        };

        auto supportedDefinitions = 0u;
        std::set<std::string> failedModels, failedPresets, failedEffects;
        std::map<std::string, unsigned> reasons;
        for (const auto& [key, entry] : configurations)
        {
            const auto list = entry.second >> 16u;
            const auto index = entry.second & 0xffffu;
            auto variant = CreateSourceZone(GameId::IW3, map + "_dynent");
            auto* copy = variant->Memory().Alloc<IW3::clipMap_t>();
            bareClipMap(*copy);
            copy->dynEntCount[list] = 1;
            copy->dynEntDefList[list] = &cm.dynEntDefList[list][index];
            variant->m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, cm.name, copy, clipAsset.m_dependencies, {}, {});
            Destination alone(GameId::IW4, map + "_dynent");
            porting::AssetPorter porter(porting::SourceScope(*variant, scope, resources), alone.m_context, stock);
            const auto result = porter.Port<IW3::AssetClipMapPvs>(cm.name);
            if (result)
            {
                supportedDefinitions += entry.first;
                continue;
            }
            const auto& error = result.error();
            reasons[Generalize(error)] += entry.first;
            if (error.find("model of its dynamic entity") != std::string::npos)
                failedModels.emplace(std::get<0>(key));
            else if (error.find("phys preset of its dynamic entity") != std::string::npos)
                failedPresets.emplace(std::get<1>(key));
            else if (error.find("destroy effect of its dynamic entity") != std::string::npos)
                failedEffects.emplace(std::get<2>(key));
            std::cout << std::format(
                "DYNREFUSAL\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", map, std::get<0>(key), std::get<1>(key), std::get<2>(key), std::get<3>(key), entry.first, error);
        }
        std::string reasonText;
        for (const auto& [reason, count] : reasons)
            reasonText += std::format(" [{}x] {}", count, reason);
        Line(map,
             "dynCoverage",
             std::format("supported={} of {} models={} of {} presets={} of {} effects={} of {} reasons={}",
                         supportedDefinitions,
                         total,
                         models.size() - failedModels.size(),
                         models.size(),
                         presets.size() - failedPresets.size(),
                         presets.size(),
                         effects.size() - failedEffects.size(),
                         effects.size(),
                         reasonText.empty() ? " -" : reasonText));

        const auto portVariant = [&](const std::string& key, const bool allStaticModels)
        {
            auto variant = CreateSourceZone(GameId::IW3, map + "_" + key);
            auto* copy = variant->Memory().Alloc<IW3::clipMap_t>();
            *copy = cm;
            copy->mapEnts = nullptr;
            std::vector<IW3::cStaticModel_s> kept;
            auto dependenciesKept = clipAsset.m_dependencies;
            if (!allStaticModels)
            {
                for (auto i = 0u; i < cm.numStaticModels; i++)
                {
                    const auto name = PlainName(cm.staticModelList[i].xmodel->name);
                    const auto found = std::ranges::find_if(convertibleModels,
                                                            [&name](const XAssetInfoGeneric* candidate)
                                                            {
                                                                return candidate->m_name == name;
                                                            });
                    if (found == convertibleModels.end())
                        continue;
                    kept.emplace_back(cm.staticModelList[i]);
                    kept.back().xmodel = static_cast<IW3::XModel*>((*found)->m_ptr);
                    dependenciesKept.emplace_back(const_cast<XAssetInfoGeneric*>(*found));
                }
                copy->numStaticModels = static_cast<unsigned>(kept.size());
                copy->staticModelList = kept.empty() ? nullptr : kept.data();
            }
            variant->m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, cm.name, copy, dependenciesKept, {}, {});
            Destination destination(GameId::IW4, map + "_" + key);
            {
                porting::AssetPorter porter(porting::SourceScope(*variant, scope, resources), destination.m_context, stock);
                const auto result = porter.Port<IW3::AssetClipMapPvs>(cm.name);
                if (!result)
                {
                    Line(map, key, result.error());
                    return;
                }
                porter.Complete();
            }
            variant.reset();
            const auto loaded = WriteAndLoad(destination);
            const auto* converted = loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(cm.name);
            REQUIRE(converted);
            const auto comparison = CompareDynamicEntities(cm, *converted->Asset());
            Line(map,
                 key,
                 std::format("converted staticModels={} dynEnts={},{} compare={}",
                             converted->Asset()->numStaticModels,
                             converted->Asset()->dynEntCount[0],
                             converted->Asset()->dynEntCount[1],
                             comparison ? *comparison : "equal"));
            CHECK(!comparison);
        };
        portVariant("dynVariant", false);
        portVariant("withoutMapEnts", true);
    }
} // namespace

TEST_CASE("IW3 stock clip maps convert to IW4", "[.stock][survey][clipmap][zoneshard]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!sourceRoot || !destinationRoot)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
    const auto destinationDirectory = fs::path(destinationRoot) / "zone" / "english";

    auto shard = 0u, shardCount = 1u;
    if (const auto* value = std::getenv("OAT_SURVEY_SHARD"))
        REQUIRE(std::sscanf(value, "%u/%u", &shard, &shardCount) == 2);

    std::vector<std::string> maps;
    for (const auto& entry : fs::directory_iterator(sourceDirectory))
    {
        const auto stem = entry.path().stem().string();
        if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
            maps.emplace_back(stem);
    }
    std::ranges::sort(maps);

    const auto resources = LoadResources(fs::path(sourceRoot) / "main");
    const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp", "mp_brecourt"})
    {
        stock.emplace_back(LoadStockZone(destinationDirectory, name));
        stockZones.emplace_back(stock.back().get());
    }
    const auto destinationStock = porting_test::SurveyStock(porting::DestinationStock(stockZones, destinationResources.get()));
    std::vector<const Zone*> mapStockZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
    {
        stock.emplace_back(LoadStockZone(destinationDirectory, name));
        mapStockZones.emplace_back(stock.back().get());
    }
    const auto mapStock = porting_test::SurveyStock(porting::DestinationStock(mapStockZones, destinationResources.get(), stockZones));

    auto index = 0u;
    for (const auto& map : maps)
    {
        if (index++ % shardCount != shard)
            continue;

        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> dependencies;
        for (const auto& name : DependencyZones(map))
        {
            dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name));
            dependencies.emplace_back(dependencyZones.back().get());
        }
        const auto zone = LoadStockZone(sourceDirectory, map);
        const IW3::clipMap_t* found = nullptr;
        const XAssetInfo<IW3::clipMap_t>* foundAsset = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
        {
            if (!asset->IsReference())
            {
                found = asset->Asset();
                foundAsset = asset;
            }
        }
        REQUIRE(found);
        const auto& cm = *found;

        const auto collision = porting::iw3_iw4::CheckCollision(cm);
        Line(map, "collision", collision ? *collision : "representable");

        {
            Destination destination(GameId::IW4, map + "_full");
            porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), destination.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetClipMapPvs>(cm.name);
            Line(map, "full", result ? "converted" : result.error());
        }

        std::vector<XAssetInfoGeneric*> models;
        std::set<std::string> modelNames;
        for (auto i = 0u; i < cm.numStaticModels; i++)
            modelNames.emplace(cm.staticModelList[i].xmodel->name);
        for (const auto& name : modelNames)
        {
            const auto lookup = name.starts_with(',') ? name.substr(1) : name;
            XAssetInfoGeneric* model = nullptr;
            std::vector<const Zone*> zones{zone.get()};
            zones.insert(zones.end(), dependencies.begin(), dependencies.end());
            for (const auto* candidate : zones)
            {
                auto* asset = candidate->m_pools.GetAsset(IW3::ASSET_TYPE_XMODEL, lookup);
                if (!model && asset && !asset->IsReference())
                    model = asset;
            }
            if (model)
                models.emplace_back(model);
            else
                std::cout << std::format("CLIPMODEL\t{}\t{}\tno source zone holds the model\n", map, lookup);
        }

        auto variantModels = 0u, failedModels = 0u;
        std::set<const XAssetInfoGeneric*> convertible;
        {
            std::map<std::string, unsigned> reasons;
            for (const auto* model : models)
            {
                Destination alone(GameId::IW4, map + "_model");
                porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), alone.m_context, destinationStock);
                if (const auto result = porter.Port(*model); !result)
                {
                    failedModels++;
                    reasons[Generalize(result.error())]++;
                    std::cout << std::format("CLIPMODEL\t{}\t{}\t{}\n", map, model->m_name, result.error());
                }
                else
                {
                    variantModels++;
                    convertible.emplace(model);
                }
            }
            Line(map,
                 "models",
                 std::format(
                     "distinct={} found={} converted={} failed={} reasons={}", modelNames.size(), models.size(), variantModels, failedModels, reasons.size()));
        }

        SurveyDynamicEntities(map, *zone, dependencies, *foundAsset, convertible, resources.get(), mapStock);

        auto variant = CreateSourceZone(GameId::IW3, map + "_collision");
        auto* copy = variant->Memory().Alloc<IW3::clipMap_t>();
        *copy = cm;
        copy->dynEntCount[0] = copy->dynEntCount[1] = 0;
        for (auto i = 0; i < 2; i++)
        {
            copy->dynEntDefList[i] = nullptr;
            copy->dynEntPoseList[i] = nullptr;
            copy->dynEntClientList[i] = nullptr;
            copy->dynEntCollList[i] = nullptr;
        }
        copy->mapEnts = nullptr;
        std::vector<IW3::cStaticModel_s> keptModels;
        std::vector<XAssetInfoGeneric*> keptDependencies;
        for (auto i = 0u; i < cm.numStaticModels; i++)
        {
            const auto& model = cm.staticModelList[i];
            const auto name = std::string(model.xmodel->name).starts_with(',') ? std::string(model.xmodel->name).substr(1) : std::string(model.xmodel->name);
            const auto found = std::ranges::find_if(convertible,
                                                    [&name](const XAssetInfoGeneric* candidate)
                                                    {
                                                        return candidate->m_name == name;
                                                    });
            if (found == convertible.end())
                continue;
            keptModels.emplace_back(model);
            keptModels.back().xmodel = static_cast<IW3::XModel*>((*found)->m_ptr);
            if (std::ranges::find(keptDependencies, *found) == keptDependencies.end())
                keptDependencies.emplace_back(const_cast<XAssetInfoGeneric*>(*found));
        }
        copy->numStaticModels = static_cast<unsigned>(keptModels.size());
        copy->staticModelList = keptModels.empty() ? nullptr : keptModels.data();
        variant->m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, cm.name, copy, keptDependencies, {}, {});

        Destination destination(GameId::IW4, map);
        {
            std::vector<const Zone*> scopeDependencies{zone.get()};
            scopeDependencies.insert(scopeDependencies.end(), dependencies.begin(), dependencies.end());
            porting::AssetPorter porter(porting::SourceScope(*variant, scopeDependencies, resources.get()), destination.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetClipMapPvs>(cm.name);
            if (!result)
            {
                Line(map, "variant", result.error());
                continue;
            }
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* converted = loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(cm.name);
        REQUIRE(converted);
        const auto comparison = clipmap_test::CompareClipMaps(*copy, *converted->Asset());
        Line(map,
             "variant",
             std::format("written staticModels={} smodelNodes={} compare={}",
                         converted->Asset()->numStaticModels,
                         converted->Asset()->smodelNodeCount,
                         comparison ? *comparison : "equal"));
        CHECK(!comparison);

        const auto& destinationCm = *converted->Asset();
        const clipmap_query::IW3World sourceWorld{*copy};
        const clipmap_query::IW4World destinationWorld{destinationCm};
        const auto& world = copy->cmodels[0];
        auto magnitude = 0.0f;
        for (auto axis = 0; axis < 3; axis++)
            magnitude = std::max({magnitude, std::fabs(world.mins[axis]), std::fabs(world.maxs[axis])});
        std::uint32_t state = 0x9E3779B9u;
        const auto next = [&state](const float low, const float high)
        {
            state = state * 1664525u + 1013904223u;
            return low + (high - low) * static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
        };
        const auto inWorld = [&](float* point)
        {
            for (auto axis = 0; axis < 3; axis++)
                point[axis] = next(world.mins[axis], world.maxs[axis]);
        };

        auto points = 0u, solidPoints = 0u, pointMismatches = 0u;
        for (auto i = 0; i < 20000; i++)
        {
            float point[3];
            inWorld(point);
            const auto expected = clipmap_query::PointContents(sourceWorld, point);
            const auto actual = clipmap_query::PointContents(destinationWorld, point);
            points++;
            solidPoints += expected ? 1u : 0u;
            if (expected != actual)
            {
                pointMismatches++;
                std::cout << std::format("CLIPQUERY\t{}\tpoint\t{} {} {}\t{:x}\t{:x}\n", map, point[0], point[1], point[2], expected, actual);
            }
        }

        auto traces = 0u, hits = 0u, startSolid = 0u, terrainHits = 0u, traceMismatches = 0u;
        for (auto i = 0; i < 3000; i++)
        {
            float start[3], end[3], half[3]{};
            inWorld(start);
            for (auto axis = 0; axis < 3; axis++)
                end[axis] = start[axis] + next(-256.0f, 256.0f);
            if (i % 2)
            {
                half[0] = next(1.0f, 16.0f);
                half[1] = next(1.0f, 16.0f);
                half[2] = next(1.0f, 36.0f);
            }
            const auto contents = i % 3 ? 0x1 : 0x10011;
            const auto expected = clipmap_query::Trace(sourceWorld, start, end, half, contents);
            const auto actual = clipmap_query::Trace(destinationWorld, start, end, half, contents);
            traces++;
            hits += expected.m_fraction < 1.0f ? 1u : 0u;
            startSolid += expected.m_start_solid ? 1u : 0u;
            terrainHits += expected.m_kind == clipmap_query::HitKind::TERRAIN ? 1u : 0u;
            if (!clipmap_query::SameTrace(expected, actual, clipmap_query::FractionTolerance(magnitude + 36.0f, start, end, expected.m_normal)))
            {
                traceMismatches++;
                std::cout << std::format("CLIPQUERY\t{}\ttrace\t{} {} {} -> {} {} {} half {} {} {}\t{} {} {} {} {}\t{} {} {} {} {}\n",
                                         map,
                                         start[0],
                                         start[1],
                                         start[2],
                                         end[0],
                                         end[1],
                                         end[2],
                                         half[0],
                                         half[1],
                                         half[2],
                                         expected.m_fraction,
                                         expected.m_contents,
                                         expected.m_index,
                                         expected.m_start_solid,
                                         expected.m_all_solid,
                                         actual.m_fraction,
                                         actual.m_contents,
                                         actual.m_index,
                                         actual.m_start_solid,
                                         actual.m_all_solid);
            }
        }

        auto modelHits = 0u, modelMismatches = 0u, modelTies = 0u;
        for (auto i = 0; i < 2000 && copy->numStaticModels; i++)
        {
            const auto& model = copy->staticModelList[i % copy->numStaticModels];
            float start[3], end[3];
            for (auto axis = 0; axis < 3; axis++)
            {
                const auto mid = (model.absmin[axis] + model.absmax[axis]) * 0.5f;
                start[axis] = mid + next(-128.0f, 128.0f);
                end[axis] = mid + next(-128.0f, 128.0f);
            }
            const auto expected = clipmap_query::TraceStaticModels(sourceWorld, start, end, 0x1);
            const auto actual = clipmap_query::TraceStaticModels(destinationWorld, start, end, 0x1);
            modelHits += expected.m_fraction < 1.0f ? 1u : 0u;
            if (expected.m_index != actual.m_index && actual.m_kind == clipmap_query::HitKind::STATIC_MODEL
                && std::fabs(expected.m_fraction - actual.m_fraction) <= clipmap_query::StaticModelFractionTolerance(expected))
            {
                modelTies++;
                continue;
            }
            if (std::fabs(expected.m_fraction - actual.m_fraction) > clipmap_query::StaticModelFractionTolerance(expected) || expected.m_index != actual.m_index
                || expected.m_contents != actual.m_contents)
            {
                modelMismatches++;
                if (modelMismatches <= 5u)
                    std::cout << std::format("CLIPQUERY\t{}\tmodel\t{} {} {} -> {} {} {}\t{} {} {}\t{} {} {}\n",
                                             map,
                                             start[0],
                                             start[1],
                                             start[2],
                                             end[0],
                                             end[1],
                                             end[2],
                                             expected.m_fraction,
                                             expected.m_index,
                                             expected.m_contents,
                                             actual.m_fraction,
                                             actual.m_index,
                                             actual.m_contents);
            }
        }

        Line(map,
             "queries",
             std::format(
                 "points={} solid={} pointMismatches={} traces={} hits={} startSolid={} terrain={} traceMismatches={} modelHits={} modelMismatches={} ties={}",
                 points,
                 solidPoints,
                 pointMismatches,
                 traces,
                 hits,
                 startSolid,
                 terrainHits,
                 traceMismatches,
                 modelHits,
                 modelMismatches,
                 modelTies));
        CHECK(pointMismatches == 0u);
        CHECK(traceMismatches == 0u);
        CHECK(modelMismatches == 0u);
    }
}

namespace
{
    struct EntityStats
    {
        unsigned m_entities = 0;
        unsigned m_inline_models = 0;
        long long m_max_inline_model = -1;
        unsigned m_triggers = 0;
        unsigned m_trigger_inline_models = 0;
        std::set<std::string> m_classes;
    };

    EntityStats ParseEntities(const char* text, const int length)
    {
        EntityStats stats;
        const std::string source(text, static_cast<std::size_t>(std::max(length, 0)));
        std::vector<std::string> tokens;
        for (std::size_t i = 0; i < source.size();)
        {
            if (source[i] == '"')
            {
                const auto end = source.find('"', i + 1u);
                if (end == std::string::npos)
                    break;
                tokens.emplace_back(source.substr(i + 1u, end - i - 1u));
                i = end + 1u;
            }
            else if (source[i] == '{' || source[i] == '}')
                tokens.emplace_back(1u, source[i++]);
            else
                i++;
        }

        std::map<std::string, std::string> entity;
        for (std::size_t i = 0; i < tokens.size(); i++)
        {
            if (tokens[i] == "{")
            {
                entity.clear();
                continue;
            }
            if (tokens[i] == "}")
            {
                stats.m_entities++;
                const auto classname = entity["classname"];
                stats.m_classes.emplace(classname);
                const auto model = entity["model"];
                const auto trigger = classname.starts_with("trigger_");
                stats.m_triggers += trigger ? 1u : 0u;
                if (model.starts_with('*'))
                {
                    stats.m_inline_models++;
                    stats.m_trigger_inline_models += trigger ? 1u : 0u;
                    stats.m_max_inline_model = std::max(stats.m_max_inline_model, std::stoll(model.substr(1)));
                }
                continue;
            }
            if (i + 1u < tokens.size())
            {
                entity[tokens[i]] = tokens[i + 1u];
                i++;
            }
        }

        return stats;
    }

    template<typename Asset_t> std::string Names(const Zone& zone)
    {
        std::string names;
        for (const auto* asset : zone.m_pools.PoolAssets<Asset_t>())
            names += std::format("{}{}{}", names.empty() ? "" : ",", asset->IsReference() ? "ref:" : "", asset->m_name);
        return names.empty() ? "-" : names;
    }

    template<typename ComWorld_t> std::string PrimaryLights(const ComWorld_t& world)
    {
        std::map<int, unsigned> types;
        std::set<std::string> defs;
        for (auto i = 0u; i < world.primaryLightCount; i++)
        {
            types[world.primaryLights[i].type]++;
            if (world.primaryLights[i].defName)
                defs.emplace(world.primaryLights[i].defName);
        }
        std::string text = std::format("count={} types=", world.primaryLightCount);
        for (const auto& [type, count] : types)
            text += std::format("{}:{} ", type, count);
        text += std::format("defs={}", defs.size());
        return text;
    }

    std::vector<std::string> StockMaps(const fs::path& directory)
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
} // namespace

TEST_CASE("Stock world assets", "[.stock][survey][clipmap][world]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    for (const auto& map : StockMaps(directory3))
    {
        const auto zone = LoadStockZone(directory3, map);
        const auto tag = "iw3:" + map;
        Line(tag,
             "names",
             std::format("clip={} clippvs={} com={} gamesp={} gamemp={} ents={} gfx={}",
                         Names<IW3::AssetClipMap>(*zone),
                         Names<IW3::AssetClipMapPvs>(*zone),
                         Names<IW3::AssetComWorld>(*zone),
                         Names<IW3::AssetGameWorldSp>(*zone),
                         Names<IW3::AssetGameWorldMp>(*zone),
                         Names<IW3::AssetMapEnts>(*zone),
                         Names<IW3::AssetGfxWorld>(*zone)));
        const IW3::clipMap_t* cm = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
            cm = asset->IsReference() ? cm : asset->Asset();
        if (cm)
        {
            for (auto kind = 0; kind < 2; kind++)
            {
                std::map<int, unsigned> types;
                std::set<std::string> models, effects, pieces, presets;
                auto brush = 0u, physicsBrush = 0u, poses = 0u, clients = 0u, colls = 0u;
                for (auto i = 0u; i < cm->dynEntCount[kind]; i++)
                {
                    const auto& def = cm->dynEntDefList[kind][i];
                    types[def.type]++;
                    brush += def.brushModel ? 1u : 0u;
                    physicsBrush += def.physicsBrushModel ? 1u : 0u;
                    if (def.xModel)
                        models.emplace(def.xModel->name);
                    if (def.destroyFx)
                        effects.emplace(def.destroyFx->name);
                    if (def.destroyPieces)
                        pieces.emplace(def.destroyPieces->name);
                    if (def.physPreset)
                        presets.emplace(def.physPreset->name);
                }
                poses = cm->dynEntPoseList[kind] ? cm->dynEntCount[kind] : 0u;
                clients = cm->dynEntClientList[kind] ? cm->dynEntCount[kind] : 0u;
                colls = cm->dynEntCollList[kind] ? cm->dynEntCount[kind] : 0u;
                std::string typeText;
                for (const auto& [type, count] : types)
                    typeText += std::format("{}:{} ", type, count);
                Line(tag,
                     std::format("dyn{}", kind),
                     std::format("count={} types=({}) brushModel={} physicsBrushModel={} models={} destroyFx={} destroyPieces={} physPresets={} poses={} "
                                 "clients={} colls={}",
                                 cm->dynEntCount[kind],
                                 typeText,
                                 brush,
                                 physicsBrush,
                                 models.size(),
                                 effects.size(),
                                 pieces.size(),
                                 presets.size(),
                                 poses,
                                 clients,
                                 colls));
            }
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetComWorld>())
        {
            if (!asset->IsReference())
                Line(tag, "primarylights", PrimaryLights(*asset->Asset()));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetGfxWorld>())
        {
            if (asset->IsReference())
                continue;
            const auto& gfx = *asset->Asset();
            Line(tag,
                 "gfx",
                 std::format("baseName={} primaryLights={} sunPrimary={} models={} cmodels={} smodels={} clipSmodels={}",
                             gfx.baseName,
                             gfx.primaryLightCount,
                             gfx.sunPrimaryLightIndex,
                             gfx.modelCount,
                             cm ? cm->numSubModels : 0u,
                             gfx.dpvs.smodelCount,
                             cm ? cm->numStaticModels : 0u));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetMapEnts>())
        {
            if (asset->IsReference())
                continue;
            const auto stats = ParseEntities(asset->Asset()->entityString, asset->Asset()->numEntityChars);
            Line(tag,
                 "ents",
                 std::format("entities={} classes={} inlineModels={} maxInline={} triggers={} triggerInline={} cmodels={}",
                             stats.m_entities,
                             stats.m_classes.size(),
                             stats.m_inline_models,
                             stats.m_max_inline_model,
                             stats.m_triggers,
                             stats.m_trigger_inline_models,
                             cm ? cm->numSubModels : 0u));
        }
    }

    const auto directory4 = fs::path(root4) / "zone" / "english";
    for (const auto& map : StockMaps(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        const auto tag = "iw4:" + map;
        Line(tag,
             "names",
             std::format("clipsp={} clipmp={} com={} gamesp={} gamemp={} ents={} fx={} gfx={}",
                         Names<IW4::AssetClipMapSp>(*zone),
                         Names<IW4::AssetClipMapMp>(*zone),
                         Names<IW4::AssetComWorld>(*zone),
                         Names<IW4::AssetGameWorldSp>(*zone),
                         Names<IW4::AssetGameWorldMp>(*zone),
                         Names<IW4::AssetMapEnts>(*zone),
                         Names<IW4::AssetFxWorld>(*zone),
                         Names<IW4::AssetGfxWorld>(*zone)));
        const IW4::clipMap_t* cm = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetClipMapMp>())
            cm = asset->IsReference() ? cm : asset->Asset();
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetComWorld>())
        {
            if (!asset->IsReference())
                Line(tag, "primarylights", PrimaryLights(*asset->Asset()));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGfxWorld>())
        {
            if (asset->IsReference())
                continue;
            const auto& gfx = *asset->Asset();
            Line(tag,
                 "gfx",
                 std::format("baseName={} primaryLights={} lastSunPrimary={} models={} cmodels={} smodels={} clipSmodels={}",
                             gfx.baseName,
                             gfx.primaryLightCount,
                             gfx.lastSunPrimaryLightIndex,
                             gfx.modelCount,
                             cm ? cm->numSubModels : 0u,
                             gfx.dpvs.smodelCount,
                             cm ? cm->numStaticModels : 0u));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGameWorldMp>())
        {
            if (!asset->IsReference())
                Line(tag,
                     "game",
                     std::format("glassPieces={} glassNames={}",
                                 asset->Asset()->g_glassData ? asset->Asset()->g_glassData->pieceCount : 0u,
                                 asset->Asset()->g_glassData ? asset->Asset()->g_glassData->glassNameCount : 0u));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetFxWorld>())
        {
            if (!asset->IsReference())
                Line(tag, "fx", std::format("glassPieces={} glassDefs={}", asset->Asset()->glassSys.pieceLimit, asset->Asset()->glassSys.defCount));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetMapEnts>())
        {
            if (asset->IsReference())
                continue;
            const auto& ents = *asset->Asset();
            const auto stats = ParseEntities(ents.entityString, ents.numEntityChars);
            std::string stages;
            for (auto i = 0; i < ents.stageCount; i++)
                stages += std::format("{}:{}:{} ", ents.stages[i].name, ents.stages[i].triggerIndex, static_cast<int>(ents.stages[i].sunPrimaryLightIndex));
            Line(tag,
                 "ents",
                 std::format("entities={} classes={} inlineModels={} maxInline={} triggers={} triggerInline={} cmodels={} triggerModels={} hulls={} slabs={} "
                             "stages={} ({}) dyn0={} dyn1={}",
                             stats.m_entities,
                             stats.m_classes.size(),
                             stats.m_inline_models,
                             stats.m_max_inline_model,
                             stats.m_triggers,
                             stats.m_trigger_inline_models,
                             cm ? cm->numSubModels : 0u,
                             ents.trigger.count,
                             ents.trigger.hullCount,
                             ents.trigger.slabCount,
                             static_cast<int>(ents.stageCount),
                             stages,
                             cm ? cm->dynEntCount[0] : 0,
                             cm ? cm->dynEntCount[1] : 0));
        }
    }
}
