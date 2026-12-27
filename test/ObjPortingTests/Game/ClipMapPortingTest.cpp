#include "ClipMapQueries.h"
#include "ClipMapTestUtils.h"
#include "FxTestUtils.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/AmmoPools.h"
#include "Game/IW3IW4/ClipMapTransfer.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/ScriptReferences.h"
#include "Game/IW3IW4/WeaponCompatibility.h"
#include "Game/IW3IW4/WeaponTransfer.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "TriggerQueries.h"
#include "XModelTestUtils.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <functional>
#include <limits>
#include <span>
#include <sstream>
#include <string>
#include <vector>

using namespace porting_test;
using namespace image_test;
using namespace material_test;
using namespace xmodel_test;
using clipmap_query::FractionTolerance;
using clipmap_query::Ulp;

namespace
{
    constexpr auto FIXTURE_MAP = "mp_fixture";
    constexpr auto FIXTURE_BSP = "maps/mp/mp_fixture.d3dbsp";
    constexpr auto FIXTURE_MODEL = "fixture_crate";
    constexpr auto WORLD_CONTENTS = 0x1;
    constexpr auto WATER_CONTENTS = 0x20;

    const ModelSpec STATIC_MODEL_SPEC{
        .m_bone_count = 1,
        .m_root_bone_count = 1,
        .m_surfaces = {SurfaceSpec{}},
        .m_lod_count = 1,
        .m_coll_lod = 0,
        .m_coll_surfs = 1,
    };

    void SetVec3(float* vec, const float x, const float y, const float z)
    {
        vec[0] = x;
        vec[1] = y;
        vec[2] = z;
    }

    void SetPlane(IW3::cplane_s& plane, const float x, const float y, const float z, const float dist)
    {
        SetVec3(plane.normal, x, y, z);
        plane.dist = dist;
        plane.type = x == 1.0f ? 0 : y == 1.0f ? 1 : z == 1.0f ? 2 : 3;
        plane.signbits = static_cast<char>((x < 0.0f ? 1 : 0) | (y < 0.0f ? 2 : 0) | (z < 0.0f ? 4 : 0));
    }

    void SetMaterial(IW3::dmaterial_t& material, const char* name, const int surfaceFlags, const int contents)
    {
        std::strncpy(material.material, name, sizeof(material.material) - 1u);
        material.surfaceFlags = surfaceFlags;
        material.contentFlags = contents;
    }

    void SetBrush(IW3::cbrush_t& brush, const float* mins, const float* maxs, const int contents, const short material)
    {
        std::memcpy(brush.mins, mins, sizeof(brush.mins));
        std::memcpy(brush.maxs, maxs, sizeof(brush.maxs));
        brush.contents = contents;
        for (auto& side : brush.axialMaterialNum)
        {
            for (auto& value : side)
                value = material;
        }
    }

    void SetLeaf(IW3::cLeaf_t& leaf, const float* mins, const float* maxs, const int brushContents, const int terrainContents, const int leafBrushNode)
    {
        std::memcpy(leaf.mins, mins, sizeof(leaf.mins));
        std::memcpy(leaf.maxs, maxs, sizeof(leaf.maxs));
        leaf.brushContents = brushContents;
        leaf.terrainContents = terrainContents;
        leaf.leafBrushNode = leafBrushNode;
    }

    void SetStaticModel(IW3::cStaticModel_s& model, IW3::XModel* xmodel, const float* origin, const float (&axis)[3][3], const float scale)
    {
        model.xmodel = xmodel;
        std::memcpy(model.origin, origin, sizeof(model.origin));
        for (auto row = 0; row < 3; row++)
        {
            for (auto column = 0; column < 3; column++)
                model.invScaledAxis[row][column] = axis[row][column] / scale;
        }

        const auto& surf = xmodel->collSurfs[0];
        for (auto worldAxis = 0; worldAxis < 3; worldAxis++)
        {
            auto low = origin[worldAxis];
            auto high = origin[worldAxis];
            for (auto local = 0; local < 3; local++)
            {
                const auto a = axis[local][worldAxis] * scale * surf.mins[local];
                const auto b = axis[local][worldAxis] * scale * surf.maxs[local];
                low += std::min(a, b);
                high += std::max(a, b);
            }
            model.absmin[worldAxis] = low;
            model.absmax[worldAxis] = high;
        }
    }

    struct Fixture
    {
        IW3::clipMap_t* m_cm;
        XAssetInfoGeneric* m_asset;
    };

    XAssetInfoGeneric* AddFixtureModel(Zone& zone)
    {
        auto* techset = AddIW3Techset2d(zone);
        auto* image = AddIW3Image(zone, "fixture_col", ImageSpec{});
        auto* material = AddIW3Material2d(zone, "fixture_mtl", image, techset);
        auto* asset = AddIW3Model(zone, FIXTURE_MODEL, STATIC_MODEL_SPEC, {material}, nullptr, false);
        auto& surf = static_cast<IW3::XModel*>(asset->m_ptr)->collSurfs[0];
        SetVec3(surf.mins, -8.0f, -8.0f, 0.0f);
        SetVec3(surf.maxs, 8.0f, 8.0f, 16.0f);
        return asset;
    }

    Fixture AddFixture(Zone& zone, const std::function<void(IW3::clipMap_t&, Zone&)>& change = {})
    {
        auto& memory = zone.Memory();
        auto* modelAsset = AddFixtureModel(zone);
        auto* xmodel = static_cast<IW3::XModel*>(modelAsset->m_ptr);

        auto* cm = memory.Alloc<IW3::clipMap_t>();
        cm->name = memory.Dup(FIXTURE_BSP);

        cm->planeCount = 2;
        cm->planes = memory.Alloc<IW3::cplane_s>(2);
        SetPlane(cm->planes[0], 1.0f, 0.0f, 0.0f, 0.0f);
        SetPlane(cm->planes[1], 0.6f, 0.0f, 0.8f, 32.0f);

        cm->numMaterials = 3;
        cm->materials = memory.Alloc<IW3::dmaterial_t>(3);
        SetMaterial(cm->materials[0], "fixture_concrete", 0x00C00000, WORLD_CONTENTS);
        SetMaterial(cm->materials[1], "fixture_glass", 0x00100010, WORLD_CONTENTS);
        SetMaterial(cm->materials[2], "fixture_water", 0x01400004, WATER_CONTENTS);

        cm->numBrushSides = 1;
        cm->brushsides = memory.Alloc<IW3::cbrushside_t>(1);
        cm->brushsides[0].plane = &cm->planes[1];
        cm->brushsides[0].materialNum = 1;
        cm->brushsides[0].firstAdjacentSideOffset = 0;
        cm->brushsides[0].edgeCount = 4;

        cm->numBrushEdges = 5;
        cm->brushEdges = memory.Alloc<IW3::cbrushedge_t>(5);
        for (auto i = 0; i < 4; i++)
            cm->brushEdges[i] = static_cast<IW3::cbrushedge_t>(i);
        cm->brushEdges[4] = 6;

        cm->numBrushes = 6;
        cm->brushes = memory.Alloc<IW3::cbrush_t>(6);
        const float b0[2][3]{
            {-64.0f, -64.0f, -64.0f},
            {-16.0f, 64.0f,  0.0f  }
        };
        const float b1[2][3]{
            {16.0f, -64.0f, -64.0f},
            {64.0f, 64.0f,  0.0f  }
        };
        const float b2[2][3]{
            {-0.3f, -8.1f, -0.7f},
            {0.7f,  8.3f,  9.9f }
        };
        const float b3[2][3]{
            {-16.0f, -64.0f, -64.0f},
            {-8.0f,  64.0f,  0.0f  }
        };
        const float b4[2][3]{
            {100.0f, -16.0f, 0.0f },
            {132.0f, 16.0f,  32.0f}
        };
        const float b5[2][3]{
            {-1000.1f, 200.3f, -5.7f},
            {-990.9f,  210.7f, 4.1f }
        };
        SetBrush(cm->brushes[0], b0[0], b0[1], WORLD_CONTENTS, 0);
        SetBrush(cm->brushes[1], b1[0], b1[1], WORLD_CONTENTS, 0);
        SetBrush(cm->brushes[2], b2[0], b2[1], WATER_CONTENTS, 2);
        SetBrush(cm->brushes[3], b3[0], b3[1], WORLD_CONTENTS, 1);
        SetBrush(cm->brushes[4], b4[0], b4[1], WORLD_CONTENTS, 0);
        SetBrush(cm->brushes[5], b5[0], b5[1], WORLD_CONTENTS, 1);
        auto& slanted = cm->brushes[1];
        slanted.numsides = 1;
        slanted.sides = &cm->brushsides[0];
        slanted.baseAdjacentSide = cm->brushEdges;
        slanted.firstAdjacentSideOffsets[1][0] = 4;
        slanted.edgeCount[1][0] = 1;

        cm->numNodes = 1;
        cm->nodes = memory.Alloc<IW3::cNode_t>(1);
        cm->nodes[0].plane = &cm->planes[0];
        cm->nodes[0].children[0] = ~1;
        cm->nodes[0].children[1] = ~0;

        const IW3::LeafBrush leafBrushes[]{0, 2, 3, 5, 1, 2, 4};
        cm->numLeafBrushes = std::size(leafBrushes);
        cm->leafbrushes = memory.Alloc<IW3::LeafBrush>(cm->numLeafBrushes);
        std::memcpy(cm->leafbrushes, leafBrushes, sizeof(leafBrushes));
        auto* separate = memory.Alloc<IW3::LeafBrush>(2);
        separate[0] = 2;
        separate[1] = 1;
        auto* boxList = memory.Alloc<IW3::LeafBrush>(1);
        boxList[0] = cm->numBrushes;

        cm->leafbrushNodesCount = 6;
        cm->leafbrushNodes = memory.Alloc<IW3::cLeafBrushNode_s>(6);
        auto* nodes = cm->leafbrushNodes;
        nodes[0].leafBrushCount = 4;
        nodes[0].contents = WORLD_CONTENTS | WATER_CONTENTS;
        nodes[0].data.leaf.brushes = &cm->leafbrushes[0];
        nodes[1].axis = 1;
        nodes[1].contents = WORLD_CONTENTS | WATER_CONTENTS;
        nodes[1].data.children.dist = 0.0f;
        nodes[1].data.children.range = 128.0f;
        nodes[1].data.children.childOffset[0] = 1;
        nodes[1].data.children.childOffset[1] = 2;
        nodes[2].leafBrushCount = 2;
        nodes[2].contents = WORLD_CONTENTS | WATER_CONTENTS;
        nodes[2].data.leaf.brushes = &cm->leafbrushes[4];
        nodes[3].leafBrushCount = 2;
        nodes[3].contents = WORLD_CONTENTS | WATER_CONTENTS;
        nodes[3].data.leaf.brushes = separate;
        nodes[4].leafBrushCount = 1;
        nodes[4].contents = WORLD_CONTENTS;
        nodes[4].data.leaf.brushes = &cm->leafbrushes[6];
        nodes[5].leafBrushCount = 1;
        nodes[5].contents = -1;
        nodes[5].data.leaf.brushes = boxList;

        const float world[2][3]{
            {-1024.0f, -1024.0f, -1024.0f},
            {1024.0f,  1024.0f,  1024.0f }
        };
        const float half0[2][3]{
            {-1024.0f, -1024.0f, -1024.0f},
            {0.0f,     1024.0f,  1024.0f }
        };
        const float half1[2][3]{
            {0.0f,    -1024.0f, -1024.0f},
            {1024.0f, 1024.0f,  1024.0f }
        };
        cm->numLeafs = 2;
        cm->leafs = memory.Alloc<IW3::cLeaf_t>(2);
        SetLeaf(cm->leafs[0], half0[0], half0[1], WORLD_CONTENTS | WATER_CONTENTS, 0, 0);
        SetLeaf(cm->leafs[1], half1[0], half1[1], WORLD_CONTENTS | WATER_CONTENTS, WORLD_CONTENTS, 1);
        cm->leafs[1].firstCollAabbIndex = 0;
        cm->leafs[1].collAabbCount = 1;

        cm->vertCount = 4;
        cm->verts = memory.Alloc<IW3::vec3_t>(4);
        SetVec3(cm->verts[0].v, 16.0f, 64.0f, 16.0f);
        SetVec3(cm->verts[1].v, 64.0f, 64.0f, 24.0f);
        SetVec3(cm->verts[2].v, 64.0f, 192.0f, 24.0f);
        SetVec3(cm->verts[3].v, 16.0f, 192.0f, 16.0f);
        cm->triCount = 2;
        cm->triIndices = memory.Alloc<uint16_t>(6);
        const uint16_t indices[]{0, 1, 2, 0, 2, 3};
        std::memcpy(cm->triIndices, indices, sizeof(indices));
        cm->triEdgeIsWalkable = memory.Alloc<char>(4);
        cm->triEdgeIsWalkable[0] = 0x2D;

        cm->borderCount = 1;
        cm->borders = memory.Alloc<IW3::CollisionBorder>(1);
        SetVec3(cm->borders[0].distEq, 1.0f, 0.0f, -16.0f);
        cm->borders[0].zBase = 16.0f;
        cm->borders[0].zSlope = 0.5f;
        cm->borders[0].length = 128.0f;
        cm->partitionCount = 1;
        cm->partitions = memory.Alloc<IW3::CollisionPartition>(1);
        cm->partitions[0].triCount = 2;
        cm->partitions[0].borderCount = 1;
        cm->partitions[0].borders = cm->borders;

        cm->aabbTreeCount = 2;
        cm->aabbTrees = memory.Alloc<IW3::CollisionAabbTree>(2);
        for (auto& tree : std::span(cm->aabbTrees, 2))
        {
            SetVec3(tree.origin, 40.0f, 128.0f, 20.0f);
            SetVec3(tree.halfSize, 24.0f, 64.0f, 4.0f);
        }
        cm->aabbTrees[0].childCount = 1;
        cm->aabbTrees[0].u.firstChildIndex = 1;
        cm->aabbTrees[1].u.partitionIndex = 0;

        cm->numSubModels = 2;
        cm->cmodels = memory.Alloc<IW3::cmodel_t>(2);
        std::memcpy(cm->cmodels[0].mins, world[0], sizeof(world[0]));
        std::memcpy(cm->cmodels[0].maxs, world[1], sizeof(world[1]));
        cm->cmodels[0].radius = 1773.6f;
        cm->cmodels[0].leaf = cm->leafs[0];
        std::memcpy(cm->cmodels[1].mins, b4[0], sizeof(b4[0]));
        std::memcpy(cm->cmodels[1].maxs, b4[1], sizeof(b4[1]));
        cm->cmodels[1].radius = 27.7f;
        SetLeaf(cm->cmodels[1].leaf, b4[0], b4[1], WORLD_CONTENTS, 0, 4);

        cm->box_brush = memory.Alloc<IW3::cbrush_t>();
        cm->box_brush->contents = -1;
        cm->box_model.leaf.brushContents = -1;
        cm->box_model.leaf.leafBrushNode = 5;

        cm->numStaticModels = 3;
        cm->staticModelList = memory.Alloc<IW3::cStaticModel_s>(3);
        constexpr float identity[3][3]{
            {1.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f}
        };
        constexpr float turned[3][3]{
            {0.0f,  1.0f, 0.0f},
            {-1.0f, 0.0f, 0.0f},
            {0.0f,  0.0f, 1.0f}
        };
        const float o0[3]{-40.0f, 0.0f, 0.0f};
        const float o1[3]{40.0f, -40.0f, 32.0f};
        const float o2[3]{0.1f, 300.3f, -7.7f};
        SetStaticModel(cm->staticModelList[0], xmodel, o0, identity, 1.0f);
        SetStaticModel(cm->staticModelList[1], xmodel, o1, turned, 2.0f);
        SetStaticModel(cm->staticModelList[2], xmodel, o2, identity, 1.0f);

        cm->numClusters = 1;
        cm->clusterBytes = 1;
        cm->visibility = memory.Alloc<char>(1);
        cm->visibility[0] = static_cast<char>(0xFF);
        cm->checksum = 0x1234ABCDu;

        if (change)
            change(*cm, zone);

        std::vector<XAssetInfoGeneric*> dependencies;
        if (cm->numStaticModels && cm->staticModelList[0].xmodel == xmodel)
            dependencies.emplace_back(modelAsset);
        if (cm->mapEnts)
        {
            if (auto* entities = zone.m_pools.GetAsset(IW3::ASSET_TYPE_MAP_ENTS, cm->mapEnts->name))
                dependencies.emplace_back(entities);
        }
        auto* asset = zone.m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, FIXTURE_BSP, cm, dependencies, {}, {});
        return Fixture{cm, asset};
    }

    std::unique_ptr<Zone> CreateIW4Stock()
    {
        auto stock = CreateSourceZone(GameId::IW4, "ClipMapStockIW4");
        AddIW4Techset2d(*stock);
        AddIW4CarePackageModel(*stock);
        return stock;
    }

    std::expected<XAssetInfoGeneric*, std::string> PortFixture(Zone& source, Destination& destination, const Zone& stock)
    {
        porting::AssetPorter porter(porting::SourceScope(source), destination.m_context, porting::DestinationStock({&stock}));
        return porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
    }

    float Magnitude(const IW3::clipMap_t& cm, const float* start, const float* end, const float* half)
    {
        auto magnitude = 0.0f;
        for (auto axis = 0; axis < 3; axis++)
            magnitude = std::max({magnitude, std::fabs(start[axis]) + half[axis], std::fabs(end[axis]) + half[axis]});
        for (auto i = 0u; i < cm.numBrushes; i++)
        {
            for (auto axis = 0; axis < 3; axis++)
                magnitude = std::max({magnitude, std::fabs(cm.brushes[i].mins[axis]), std::fabs(cm.brushes[i].maxs[axis])});
        }

        return magnitude;
    }

    std::string Describe(const clipmap_query::TraceResult& trace)
    {
        return std::format("fraction={} normal=({}, {}, {}) contents=0x{:x} surface=0x{:x} startSolid={} allSolid={} kind={} index={}",
                           trace.m_fraction,
                           trace.m_normal[0],
                           trace.m_normal[1],
                           trace.m_normal[2],
                           trace.m_contents,
                           trace.m_surface_flags,
                           trace.m_start_solid,
                           trace.m_all_solid,
                           static_cast<int>(trace.m_kind),
                           trace.m_index);
    }

    void CompareTraces(const clipmap_query::TraceResult& expected, const clipmap_query::TraceResult& actual, const float tolerance)
    {
        INFO(std::format("source {}\ndestination {}\ntolerance {}", Describe(expected), Describe(actual), tolerance));
        CHECK(std::fabs(expected.m_fraction - actual.m_fraction) <= tolerance);
        CHECK(expected.m_contents == actual.m_contents);
        CHECK(expected.m_surface_flags == actual.m_surface_flags);
        CHECK(expected.m_start_solid == actual.m_start_solid);
        CHECK(expected.m_all_solid == actual.m_all_solid);
        CHECK(expected.m_kind == actual.m_kind);
        CHECK(expected.m_index == actual.m_index);
        for (auto axis = 0; axis < 3; axis++)
            CHECK(expected.m_normal[axis] == actual.m_normal[axis]);
    }

    struct Segment
    {
        float m_start[3];
        float m_end[3];
        float m_half[3];
        int m_contents;
    };

    std::vector<Segment> FixtureSegments()
    {
        std::vector<Segment> segments{
            {{-40.0f, 0.0f, 64.0f},     {-40.0f, 0.0f, -32.0f},    {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-40.0f, 0.0f, 64.0f},     {-40.0f, 0.0f, -32.0f},    {8.0f, 8.0f, 16.0f}, WORLD_CONTENTS                 },
            {{-40.0f, 0.0f, -10.0f},    {-40.0f, 0.0f, -20.0f},    {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-40.0f, 0.0f, -10.0f},    {-40.0f, 0.0f, 40.0f},     {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{60.0f, 0.0f, 40.0f},      {60.0f, 0.0f, -40.0f},     {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{60.0f, 0.0f, 40.0f},      {60.0f, 0.0f, -40.0f},     {4.0f, 4.0f, 4.0f},  WORLD_CONTENTS                 },
            {{40.0f, 128.0f, 64.0f},    {40.0f, 128.0f, -64.0f},   {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{40.0f, 128.0f, 64.0f},    {40.0f, 128.0f, -64.0f},   {8.0f, 8.0f, 8.0f},  WORLD_CONTENTS                 },
            {{-16.0f, -100.0f, -32.0f}, {-16.0f, 100.0f, -32.0f},  {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-16.0f, -100.0f, -32.0f}, {-16.0f, 100.0f, -32.0f},  {2.0f, 2.0f, 2.0f},  WORLD_CONTENTS                 },
            {{-40.0f, 0.0f, 0.0f},      {-40.0f, 0.0f, -10.0f},    {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-40.0f, 0.0f, 0.0f},      {-40.0f, 0.0f, 10.0f},     {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-16.0f, 0.0f, 10.0f},     {-16.0f, 0.0f, -10.0f},    {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-20.0f, 0.0f, 5.0f},      {20.0f, 0.0f, 5.0f},       {0.0f, 0.0f, 0.0f},  WATER_CONTENTS                 },
            {{-20.0f, 0.0f, 5.0f},      {20.0f, 0.0f, 5.0f},       {1.0f, 1.0f, 1.0f},  WATER_CONTENTS                 },
            {{20.0f, 0.0f, 5.0f},       {-20.0f, 0.0f, 5.0f},      {0.0f, 0.0f, 0.0f},  WATER_CONTENTS | WORLD_CONTENTS},
            {{0.0f, 0.0f, 20.0f},       {0.0f, 0.0f, -20.0f},      {0.0f, 0.0f, 0.0f},  WATER_CONTENTS | WORLD_CONTENTS},
            {{-1020.0f, 205.0f, 0.0f},  {-980.0f, 205.0f, 0.0f},   {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
            {{-995.0f, 190.0f, 0.0f},   {-995.0f, 230.0f, 0.0f},   {0.5f, 0.5f, 0.5f},  WORLD_CONTENTS                 },
            {{-995.0f, 205.0f, 30.0f},  {-995.0f, 205.0f, -30.0f}, {0.0f, 0.0f, 0.0f},  WORLD_CONTENTS                 },
        };

        std::uint32_t state = 0x2545F491u;
        const auto next = [&state](const float low, const float high)
        {
            state = state * 1664525u + 1013904223u;
            return low + (high - low) * static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
        };
        for (auto i = 0; i < 400; i++)
        {
            Segment segment{};
            for (auto axis = 0; axis < 3; axis++)
            {
                segment.m_start[axis] = next(-80.0f, 80.0f);
                segment.m_end[axis] = next(-80.0f, 80.0f);
            }
            segment.m_start[1] = next(-80.0f, 200.0f);
            segment.m_end[1] = next(-80.0f, 200.0f);
            if (i % 2)
                SetVec3(segment.m_half, next(0.5f, 8.0f), next(0.5f, 8.0f), next(0.5f, 16.0f));
            segment.m_contents = i % 3 ? WORLD_CONTENTS : WORLD_CONTENTS | WATER_CONTENTS;
            segments.emplace_back(segment);
        }

        return segments;
    }

    void CompareQueries(const IW3::clipMap_t& source, const IW4::clipMap_t& destination)
    {
        const clipmap_query::IW3World sourceWorld{source};
        const clipmap_query::IW4World destinationWorld{destination};

        auto points = 0u;
        auto marginPoints = 0u;
        for (auto x = -70.0f; x <= 70.0f; x += 0.5f)
        {
            for (auto y = -70.0f; y <= 200.0f; y += 4.0f)
            {
                for (auto z = -70.0f; z <= 30.0f; z += 0.5f)
                {
                    const float point[3]{x, y, z};
                    points++;
                    const auto expected = clipmap_query::PointContents(sourceWorld, point);
                    const auto actual = clipmap_query::PointContents(destinationWorld, point);
                    if (expected != actual)
                        marginPoints++;
                }
            }
        }
        CHECK(points > 0u);
        CHECK(marginPoints == 0u);

        for (auto i = 0u; i < source.numBrushes; i++)
        {
            const auto& brush = source.brushes[i];
            const auto& bounds = destination.brushBounds[i];
            for (auto axis = 0; axis < 3; axis++)
            {
                for (const auto boundary : {brush.mins[axis], brush.maxs[axis]})
                {
                    float point[3];
                    for (auto other = 0; other < 3; other++)
                        point[other] = (brush.mins[other] + brush.maxs[other]) * 0.5f;
                    for (const auto probe : {boundary,
                                             std::nextafter(boundary, -std::numeric_limits<float>::infinity()),
                                             std::nextafter(boundary, std::numeric_limits<float>::infinity())})
                    {
                        point[axis] = probe;
                        CAPTURE(i, axis, probe);
                        const auto sourceInside = clipmap_query::BrushContainsPoint(sourceWorld, i, point);
                        const auto destinationInside = clipmap_query::BrushContainsPoint(destinationWorld, i, point);
                        if (sourceInside)
                            CHECK(destinationInside);
                        if (!sourceInside && destinationInside)
                        {
                            CHECK(std::fabs(probe - boundary) <= 2.0f * Ulp(boundary));
                            CHECK(std::fabs(probe - bounds.midPoint.v[axis]) <= bounds.halfSize.v[axis]);
                        }
                    }
                }
            }
        }

        const float modelPoint[3]{116.0f, 0.0f, 16.0f};
        CHECK(clipmap_query::ModelPointContents(sourceWorld, 1u, modelPoint) == WORLD_CONTENTS);
        CHECK(clipmap_query::ModelPointContents(destinationWorld, 1u, modelPoint) == WORLD_CONTENTS);

        const auto segments = FixtureSegments();
        const auto known = [&sourceWorld, &segments](const std::size_t index)
        {
            const auto& segment = segments[index];
            return clipmap_query::Trace(sourceWorld, segment.m_start, segment.m_end, segment.m_half, segment.m_contents);
        };
        CHECK(known(0).m_kind == clipmap_query::HitKind::BRUSH);
        CHECK(known(0).m_index == 0u);
        CHECK(known(0).m_normal[2] == 1.0f);
        CHECK(known(0).m_surface_flags == 0x00C00000);
        CHECK(known(2).m_all_solid);
        CHECK(known(3).m_start_solid);
        CHECK(!known(3).m_all_solid);
        CHECK(known(4).m_index == 1u);
        CHECK(known(4).m_normal[0] == 0.6f);
        CHECK(known(4).m_surface_flags == 0x00100010);
        CHECK(known(6).m_kind == clipmap_query::HitKind::TERRAIN);
        CHECK(known(7).m_kind == clipmap_query::HitKind::TERRAIN);
        CHECK(known(13).m_index == 2u);
        CHECK(known(13).m_contents == WATER_CONTENTS);
        CHECK(known(17).m_index == 5u);
        auto hits = 0u;
        for (const auto& segment : segments)
            hits += clipmap_query::Trace(sourceWorld, segment.m_start, segment.m_end, segment.m_half, segment.m_contents).m_fraction < 1.0f ? 1u : 0u;
        CHECK(hits > segments.size() / 4u);
        CHECK(hits < segments.size());

        for (const auto& segment : segments)
        {
            CAPTURE(segment.m_start[0], segment.m_start[1], segment.m_start[2], segment.m_end[0], segment.m_end[1], segment.m_end[2]);
            CAPTURE(segment.m_half[0], segment.m_half[1], segment.m_half[2], segment.m_contents);
            const auto expected = clipmap_query::Trace(sourceWorld, segment.m_start, segment.m_end, segment.m_half, segment.m_contents);
            const auto actual = clipmap_query::Trace(destinationWorld, segment.m_start, segment.m_end, segment.m_half, segment.m_contents);
            const auto magnitude = Magnitude(source, segment.m_start, segment.m_end, segment.m_half);
            CompareTraces(expected, actual, FractionTolerance(magnitude, segment.m_start, segment.m_end, expected.m_normal));
        }

        const float modelStart[3]{80.0f, 0.0f, 16.0f};
        const float modelEnd[3]{150.0f, 0.0f, 16.0f};
        constexpr float noHalf[3]{};
        const auto expectedModel = clipmap_query::TraceModel(sourceWorld, 1u, modelStart, modelEnd, noHalf, WORLD_CONTENTS);
        const auto actualModel = clipmap_query::TraceModel(destinationWorld, 1u, modelStart, modelEnd, noHalf, WORLD_CONTENTS);
        CHECK(expectedModel.m_kind == clipmap_query::HitKind::BRUSH);
        CompareTraces(
            expectedModel, actualModel, FractionTolerance(Magnitude(source, modelStart, modelEnd, noHalf), modelStart, modelEnd, expectedModel.m_normal));

        const std::vector<std::pair<std::array<float, 3>, std::array<float, 3>>> modelSegments{
            {{-40.0f, 0.0f, 40.0f},  {-40.0f, 0.0f, -8.0f}  },
            {{-60.0f, 4.0f, 8.0f},   {-20.0f, 4.0f, 8.0f}   },
            {{40.0f, -80.0f, 48.0f}, {40.0f, 0.0f, 48.0f}   },
            {{20.0f, -40.0f, 40.0f}, {60.0f, -40.0f, 60.0f} },
            {{0.1f, 280.0f, 0.0f},   {0.1f, 320.0f, 0.0f}   },
            {{-7.9f, 300.3f, 20.0f}, {-7.9f, 300.3f, -20.0f}},
            {{100.0f, 100.0f, 0.0f}, {120.0f, 100.0f, 0.0f} },
        };
        for (const auto& [start, end] : modelSegments)
        {
            CAPTURE(start[0], start[1], start[2], end[0], end[1], end[2]);
            const auto expected = clipmap_query::TraceStaticModels(sourceWorld, start.data(), end.data(), WORLD_CONTENTS);
            const auto actual = clipmap_query::TraceStaticModels(destinationWorld, start.data(), end.data(), WORLD_CONTENTS);
            CHECK(expected.m_fraction == actual.m_fraction);
            CHECK(expected.m_index == actual.m_index);
            CHECK(expected.m_contents == actual.m_contents);
        }
        CHECK(clipmap_query::TraceStaticModels(sourceWorld, modelSegments[2].first.data(), modelSegments[2].second.data(), WORLD_CONTENTS).m_index == 1u);
        CHECK(clipmap_query::TraceStaticModels(sourceWorld, modelSegments[6].first.data(), modelSegments[6].second.data(), WORLD_CONTENTS).m_kind
              == clipmap_query::HitKind::NONE);
    }

    void CheckRefused(const std::function<void(IW3::clipMap_t&, Zone&)>& change, const std::string& expected)
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "ClipMapRefusedIW4");
        auto source = CreateSourceZone(GameId::IW3, "ClipMapRefusedIW3");
        AddFixture(*source, change);
        const auto result = PortFixture(*source, destination, *stock);
        REQUIRE(!result);
        INFO(result.error());
        CHECK(result.error().contains(expected));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP));
    }

    TEST_CASE("An IW3 clip map ports to IW4 and answers the same collision queries", "[porting][iw3][iw4][clipmap]")
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "ClipMapIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "ClipMapIW3");
            AddFixture(*source);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
            if (!result)
                FAIL(result.error());
            CHECK((*result)->m_name == FIXTURE_BSP);
            CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetXModel>(FIXTURE_MODEL));
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* asset = loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP);
        REQUIRE(asset);
        const auto& cm = *asset->Asset();

        auto expectedZone = CreateSourceZone(GameId::IW3, "ClipMapIW3Expected");
        const auto expected = AddFixture(*expectedZone);
        const auto& source = *expected.m_cm;

        if (const auto difference = clipmap_test::CompareClipMaps(source, cm))
            FAIL(*difference);

        CHECK(cm.leafbrushNodesCount == 5u);
        CHECK(cm.checksum == 0x1234ABCDu);
        CHECK(!cm.mapEnts);
        CHECK(cm.numStaticModels == 3u);
        for (auto i = 0u; i < cm.numStaticModels; i++)
            CHECK(cm.staticModelList[i].xmodel == loaded->m_pools.GetAsset<IW4::AssetXModel>(FIXTURE_MODEL)->Asset());
        CHECK(cm.leafbrushNodes[3].data.leaf.brushes != cm.leafbrushes + 4);
        CHECK(cm.leafbrushNodes[2].data.leaf.brushes == cm.leafbrushes + 4);
        CHECK(cm.brushes[1].baseAdjacentSide == cm.brushEdges);
        CHECK(!cm.brushes[0].baseAdjacentSide);
        CHECK(cm.brushes[1].firstAdjacentSideOffsets[1][0] == 4);
        CHECK(cm.brushes[1].sides[0].edgeCount == 4);
        CHECK(cm.partitions[0].firstVertSegment == 0);
        CHECK(cm.partitions[0].borders == cm.borders);

        CompareQueries(source, cm);
    }

    TEST_CASE("An IW3 clip map ports to IW4 under a name scoped to its map", "[porting][iw3][iw4][clipmap][namespace]")
    {
        auto stock = CreateIW4Stock();
        auto* existing = stock->Memory().Alloc<IW4::clipMap_t>();
        existing->name = stock->Memory().Dup(FIXTURE_BSP);
        stock->m_pools.AddAsset(IW4::ASSET_TYPE_CLIPMAP_MP, FIXTURE_BSP, existing, {}, {}, {});
        auto* existingModel = stock->Memory().Alloc<IW4::XModel>();
        existingModel->name = stock->Memory().Dup(FIXTURE_MODEL);
        stock->m_pools.AddAsset(IW4::ASSET_TYPE_XMODEL, FIXTURE_MODEL, existingModel, {}, {}, {});

        SECTION("without a rename it refuses to replace the stock map")
        {
            Destination destination(GameId::IW4, "ClipMapConflictIW4");
            auto source = CreateSourceZone(GameId::IW3, "ClipMapConflictIW3");
            AddFixture(*source,
                       [](IW3::clipMap_t& cm, Zone&)
                       {
                           cm.numStaticModels = 0;
                       });
            const auto result = PortFixture(*source, destination, *stock);
            REQUIRE(!result);
            CHECK(result.error().contains("destination namespace loads under that name"));
        }

        SECTION("a rename applies to that map alone")
        {
            {
                Destination refused(GameId::IW4, "ClipMapRenamedRefusedIW4");
                auto source = CreateSourceZone(GameId::IW3, "ClipMapRenamedIW3");
                AddFixture(*source);
                porting::AssetPorter porter(porting::SourceScope(*source), refused.m_context, porting::DestinationStock({stock.get()}));
                REQUIRE(!porter.RenameMap(FIXTURE_MAP, "mp_fixture_iw3"));
                CHECK(!porter.RenameMap(FIXTURE_MAP, "mp_fixture_iw3"));
                CHECK(porter.RenameMap(FIXTURE_MAP, "mp_other").has_value());

                const auto model = porter.Port<IW3::AssetXModel>(FIXTURE_MODEL);
                REQUIRE(!model);
                CHECK(model.error().contains("destination namespace loads under that name"));

                const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
                REQUIRE(!result);
                CHECK(result.error().contains(R"(IW3 xmodel "fixture_crate")"));
            }

            Destination destination(GameId::IW4, "ClipMapRenamedIW4");
            {
                auto source = CreateSourceZone(GameId::IW3, "ClipMapRenamedIW3");
                AddFixture(*source,
                           [](IW3::clipMap_t& cm, Zone&)
                           {
                               cm.numStaticModels = 0;
                           });
                auto& memory = source->Memory();
                auto* comWorld = memory.Alloc<IW3::ComWorld>();
                comWorld->name = memory.Dup(FIXTURE_BSP);
                comWorld->primaryLightCount = 2;
                comWorld->primaryLights = memory.Alloc<IW3::ComPrimaryLight>(2);
                comWorld->primaryLights[1].type = 1;
                source->m_pools.AddAsset(IW3::ASSET_TYPE_COMWORLD, FIXTURE_BSP, comWorld, {}, {}, {});
                auto* gameWorld = memory.Alloc<IW3::GameWorldMp>();
                gameWorld->name = memory.Dup(FIXTURE_BSP);
                source->m_pools.AddAsset(IW3::ASSET_TYPE_GAMEWORLD_MP, FIXTURE_BSP, gameWorld, {}, {}, {});

                porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
                REQUIRE(!porter.RenameMap(FIXTURE_MAP, "mp_fixture_iw3"));
                const auto lights = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
                if (!lights)
                    FAIL(lights.error());
                const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
                if (!result)
                    FAIL(result.error());
                const auto game = porter.Port<IW3::AssetGameWorldMp>(FIXTURE_BSP);
                if (!game)
                    FAIL(game.error());
                CHECK((*result)->m_name == "maps/mp/mp_fixture_iw3.d3dbsp");
                CHECK((*lights)->m_name == (*result)->m_name);
                CHECK((*game)->m_name == (*result)->m_name);
                CHECK(porter.RenameMap(FIXTURE_MAP, "mp_fixture_late").has_value());
                porter.Complete();
            }

            const auto loaded = WriteAndLoad(destination);
            const auto* renamed = loaded->m_pools.GetAsset<IW4::AssetClipMapMp>("maps/mp/mp_fixture_iw3.d3dbsp");
            REQUIRE(renamed);
            CHECK(std::string(renamed->Asset()->name) == "maps/mp/mp_fixture_iw3.d3dbsp");
            CHECK(!loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP));
            const auto* lights = loaded->m_pools.GetAsset<IW4::AssetComWorld>("maps/mp/mp_fixture_iw3.d3dbsp");
            const auto* game = loaded->m_pools.GetAsset<IW4::AssetGameWorldMp>("maps/mp/mp_fixture_iw3.d3dbsp");
            REQUIRE(lights);
            REQUIRE(game);
            CHECK(std::string(lights->Asset()->name) == renamed->Asset()->name);
            CHECK(std::string(game->Asset()->name) == renamed->Asset()->name);
            CHECK(!loaded->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP));
            CHECK(!loaded->m_pools.GetAsset<IW4::AssetGameWorldMp>(FIXTURE_BSP));
        }

        SECTION("map names are checked")
        {
            Destination destination(GameId::IW4, "ClipMapNamesIW4");
            auto source = CreateSourceZone(GameId::IW3, "ClipMapNamesIW3");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            CHECK(porter.RenameMap(FIXTURE_MAP, "").has_value());
            CHECK(porter.RenameMap(FIXTURE_MAP, "maps/mp_x").has_value());
            CHECK(porter.RenameMap(FIXTURE_MAP, "mp_x.d3dbsp").has_value());
            CHECK(porter.RenameMap(FIXTURE_MAP, std::string(49, 'a')).has_value());
            CHECK(!porter.RenameMap(FIXTURE_MAP, std::string(48, 'a')).has_value());
        }
    }

    TEST_CASE("IW3 clip maps that IW4 cannot represent are refused", "[porting][iw3][iw4][clipmap]")
    {
        SECTION("a leaf brush outside the brushes")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.leafbrushes[1] = 99;
                },
                "its leaf brush 1 refers to brush 99, and it has 6 brushes");
        }

        SECTION("a leaf brush node brush outside the brushes")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.leafbrushNodes[3].data.leaf.brushes[0] = 6;
                },
                "its leaf brush node 3 refers to brush 6, and it has 6 brushes");
        }

        SECTION("a box brush node that is not the box model's")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.box_model.leaf.leafBrushNode = 0;
                },
                "its leaf brush node 5: its contents 0xffffffff");
        }

        SECTION("a leaf brush node child outside the nodes")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.leafbrushNodes[1].data.children.childOffset[1] = 4;
                },
                "its leaf brush node 1 has a child 4 nodes on, and it keeps 5 leaf brush nodes");
        }

        SECTION("a node child outside the leafs")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.nodes[0].children[0] = ~2;
                },
                "its node 0 has child leaf 2, and it has 2 leafs");
        }

        SECTION("a triangle vertex outside the vertices")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.triIndices[4] = 4;
                },
                "its triangle 1 refers to vertex 4, and it has 4 vertices");
        }

        SECTION("an AABB tree partition outside the partitions")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.aabbTrees[1].u.partitionIndex = 1;
                },
                "its collision AABB tree 1 refers to partition 1, and it has 1");
        }

        SECTION("a brush side material outside the materials")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.brushsides[0].materialNum = 3;
                },
                "its brush side 0 refers to collision material 3, and it has 3");
        }

        SECTION("an adjacent side outside the brush")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.brushEdges[4] = 7;
                },
                "its brush 1: its side 1 is adjacent to side 7, and it has 7 sides");
        }

        SECTION("inverted brush bounds")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.brushes[3].mins[2] = 1.0f;
                },
                "its brush 3: its bounds are inverted on axis 2");
        }

        SECTION("brush bounds that are not finite")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.brushes[0].maxs[1] = std::numeric_limits<float>::infinity();
                },
                "its brush 0: its bounds are not finite on axis 1");
        }

        SECTION("static model bounds that are not finite")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.staticModelList[2].absmin[0] = std::numeric_limits<float>::quiet_NaN();
                },
                "its static model 2: its bounds are not finite on axis 0");
        }

        SECTION("contents IW4 gives another meaning")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.brushes[2].contents = WATER_CONTENTS | 0x4;
                },
                "its brush 2: its contents 0x00000024 have bits 0x00000004 whose meaning IW3 and IW4 don't share");
        }

        SECTION("surface flags IW4 gives another meaning")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.materials[1].surfaceFlags |= 0x200;
                },
                R"(its collision material "fixture_glass": its surface flags 0x00100210 have bits 0x00000200)");
        }

        SECTION("plane sign bits that don't follow the normal")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.planes[1].signbits = 1;
                },
                "the sign bits 1 of its plane 1 don't follow its normal");
        }

        SECTION("visibility that hides clusters")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.visibility[0] = 0x7F;
                },
                "its cluster visibility hides clusters from each other");
        }

        SECTION("a dynamic entity count without definitions")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone&)
                {
                    cm.dynEntCount[0] = 2;
                },
                "its dynamic entity list 0 counts 2 entities but has no definitions");
        }

        SECTION("a static model whose model the source does not hold")
        {
            CheckRefused(
                [](IW3::clipMap_t& cm, Zone& zone)
                {
                    auto* missing = zone.Memory().Alloc<IW3::XModel>();
                    missing->name = zone.Memory().Dup(",fixture_missing");
                    cm.staticModelList[1].xmodel = missing;
                    cm.staticModelList[0].xmodel = missing;
                    cm.staticModelList[2].xmodel = missing;
                    zone.m_pools.AddAsset(IW3::ASSET_TYPE_XMODEL, ",fixture_missing", missing, {}, {}, {});
                },
                "the model of its static model 0 could not be ported");
        }
    }

    constexpr auto MELON_MODEL = "fixture_melon";
    constexpr auto BURST_EFFECT = "fx/fixture_burst";

    struct DynamicSources
    {
        XAssetInfoGeneric* m_melon;
        XAssetInfoGeneric* m_crate_preset;
        XAssetInfoGeneric* m_melon_preset;
        XAssetInfoGeneric* m_burst;
    };

    void SetPose(IW3::DynEntityDef& def, const float angle, const float x, const float y, const float z)
    {
        def.pose.quat[2] = std::sin(angle * 0.5f);
        def.pose.quat[3] = std::cos(angle * 0.5f);
        SetVec3(def.pose.origin, x, y, z);
    }

    DynamicSources AddDynamicEntities(Zone& zone, const Fixture& fixture, const int burstType = fx_test::FxGame<IW3::FxEffectDef>::OMNI)
    {
        auto& memory = zone.Memory();
        auto& cm = *fixture.m_cm;
        auto* material = zone.m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, "fixture_mtl");
        auto* melonPreset = AddIW3PhysPreset(zone, "fixture_fruit", 2.0f, "physics_fruit");
        auto* melon = AddIW3Model(zone, MELON_MODEL, STATIC_MODEL_SPEC, {material}, melonPreset, false);
        auto* cratePreset = AddIW3PhysPreset(zone, "fixture_wood", 12.0f, "physics_wood");
        fx_test::AddEffect<IW3::FxEffectDef>(zone, BURST_EFFECT, {}, {fx_test::MakeElem<IW3::FxEffectDef>(zone, burstType, 1)});
        auto* burst = zone.m_pools.GetAsset(IW3::ASSET_TYPE_FX, BURST_EFFECT);

        cm.dynEntCount[0] = 2;
        cm.dynEntCount[1] = 1;
        for (auto list = 0u; list < 2u; list++)
        {
            cm.dynEntDefList[list] = memory.Alloc<IW3::DynEntityDef>(cm.dynEntCount[list]);
            cm.dynEntPoseList[list] = memory.Alloc<IW3::DynEntityPose>(cm.dynEntCount[list]);
            cm.dynEntClientList[list] = memory.Alloc<IW3::DynEntityClient>(cm.dynEntCount[list]);
            cm.dynEntCollList[list] = memory.Alloc<IW3::DynEntityColl>(cm.dynEntCount[list]);
        }

        auto& crate = cm.dynEntDefList[0][0];
        crate.type = IW3::DYNENT_TYPE_CLUTTER;
        SetPose(crate, 1.25f, 10.5f, -20.25f, 30.0f);
        crate.xModel = cm.staticModelList[0].xmodel;
        crate.physPreset = static_cast<IW3::PhysPreset*>(cratePreset->m_ptr);
        crate.contents = 0x1;

        auto& fruit = cm.dynEntDefList[0][1];
        fruit.type = IW3::DYNENT_TYPE_DESTRUCT;
        SetPose(fruit, -0.5f, 300.0f, 4.0f, 8.75f);
        fruit.xModel = static_cast<IW3::XModel*>(melon->m_ptr);
        fruit.physPreset = static_cast<IW3::PhysPreset*>(melonPreset->m_ptr);
        fruit.destroyFx = static_cast<IW3::FxEffectDef*>(burst->m_ptr);
        fruit.health = 25;
        fruit.contents = 0x11;

        auto& door = cm.dynEntDefList[1][0];
        door.type = IW3::DYNENT_TYPE_CLUTTER;
        SetPose(door, 3.0f, 116.0f, 0.0f, 16.0f);
        door.brushModel = 1;
        door.physPreset = crate.physPreset;
        door.health = 7;
        door.mass.centerOfMass[2] = 4.0f;
        door.mass.momentsOfInertia[0] = 1.5f;
        door.contents = 0x10;

        cm.dynEntPoseList[0][0].radius = 99.0f;
        cm.dynEntClientList[0][1].health = 3;
        cm.dynEntCollList[1][0].sector = 5;

        auto& dependencies = fixture.m_asset->m_dependencies;
        dependencies.emplace_back(melon);
        dependencies.emplace_back(melonPreset);
        dependencies.emplace_back(cratePreset);
        dependencies.emplace_back(burst);
        return DynamicSources{melon, cratePreset, melonPreset, burst};
    }

    void CheckEntitiesKept(const IW3::clipMap_t& source, const IW4::clipMap_t& converted)
    {
        for (auto list = 0u; list < 2u; list++)
        {
            CAPTURE(list);
            REQUIRE(converted.dynEntCount[list] == source.dynEntCount[list]);
            REQUIRE(converted.dynEntDefList[list]);
            REQUIRE(converted.dynEntPoseList[list]);
            REQUIRE(converted.dynEntClientList[list]);
            REQUIRE(converted.dynEntCollList[list]);
            for (auto i = 0u; i < source.dynEntCount[list]; i++)
            {
                CAPTURE(i);
                const auto& from = source.dynEntDefList[list][i];
                const auto& to = converted.dynEntDefList[list][i];
                CHECK(static_cast<int>(to.type) == static_cast<int>(from.type));
                CHECK(std::memcmp(&to.pose, &from.pose, sizeof(from.pose)) == 0);
                CHECK(to.brushModel == from.brushModel);
                CHECK(to.physicsBrushModel == from.physicsBrushModel);
                CHECK(to.health == from.health);
                CHECK(std::memcmp(&to.mass, &from.mass, sizeof(from.mass)) == 0);
                CHECK(to.contents == from.contents);
                CHECK((to.xModel == nullptr) == (from.xModel == nullptr));
                CHECK((to.destroyFx == nullptr) == (from.destroyFx == nullptr));
                REQUIRE(to.physPreset);
                CHECK(std::string(to.physPreset->name) == from.physPreset->name);

                const auto& pose = converted.dynEntPoseList[list][i];
                CHECK(pose.radius == 0.0f);
                CHECK(std::ranges::all_of(pose.pose.quat,
                                          [](const float v)
                                          {
                                              return v == 0.0f;
                                          }));
                const auto& client = converted.dynEntClientList[list][i];
                CHECK(client.physObjId == 0);
                CHECK(client.flags == 0u);
                CHECK(client.health == 0);
                CHECK(converted.dynEntCollList[list][i].sector == 0u);
                CHECK(converted.dynEntCollList[list][i].nextEntInSector == 0u);
            }
        }
    }

    TEST_CASE("IW3 dynamic entities port to IW4 in order with their models, presets and destroy effects", "[porting][iw3][iw4][clipmap][dynent]")
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "DynEntIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "DynEntIW3");
            const auto fixture = AddFixture(*source);
            AddDynamicEntities(*source, fixture);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
            if (!result)
                FAIL(result.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& cm = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP)->Asset();
        auto expectedZone = CreateSourceZone(GameId::IW3, "DynEntIW3Expected");
        const auto expected = AddFixture(*expectedZone);
        AddDynamicEntities(*expectedZone, expected);
        CheckEntitiesKept(*expected.m_cm, cm);

        const auto* crate = loaded->m_pools.GetAsset<IW4::AssetXModel>(FIXTURE_MODEL);
        const auto* melon = loaded->m_pools.GetAsset<IW4::AssetXModel>(MELON_MODEL);
        const auto* burst = loaded->m_pools.GetAsset<IW4::AssetFx>(BURST_EFFECT);
        REQUIRE(crate);
        REQUIRE(melon);
        REQUIRE(burst);
        CHECK(cm.dynEntDefList[0][0].xModel == crate->Asset());
        CHECK(cm.staticModelList[0].xmodel == crate->Asset());
        CHECK(cm.dynEntDefList[0][1].xModel == melon->Asset());
        CHECK(cm.dynEntDefList[0][1].destroyFx == burst->Asset());
        CHECK(!cm.dynEntDefList[0][0].destroyFx);
        CHECK(!cm.dynEntDefList[1][0].xModel);
        CHECK(cm.dynEntDefList[0][0].physPreset == cm.dynEntDefList[1][0].physPreset);
        CHECK(cm.dynEntDefList[0][1].physPreset == melon->Asset()->physPreset);
        auto crates = 0u;
        for (const auto* model : loaded->m_pools.PoolAssets<IW4::AssetXModel>())
            crates += model->m_name == FIXTURE_MODEL ? 1u : 0u;
        CHECK(crates == 1u);
    }

    TEST_CASE("A destroy effect a stock effect shadows takes a private name unless the map's scripts name it",
              "[porting][iw3][iw4][clipmap][dynent][namespace]")
    {
        const auto named = GENERATE(false, true);
        CAPTURE(named);
        auto stock = CreateIW4Stock();
        fx_test::AddEffect<IW4::FxEffectDef>(*stock, BURST_EFFECT, {fx_test::MakeElem<IW4::FxEffectDef>(*stock, fx_test::FxGame<IW4::FxEffectDef>::OMNI, 9)});
        Destination destination(GameId::IW4, "DynEntEffectIW4");
        auto source = CreateSourceZone(GameId::IW3, "DynEntEffectIW3");
        const auto fixture = AddFixture(*source);
        AddDynamicEntities(*source, fixture);
        if (named)
        {
            auto& memory = source->Memory();
            const std::string text = std::format("main()\n{{\n\tlevel._effect[\"burst\"] = loadfx(\"{}\");\n}}\n", BURST_EFFECT);
            auto* script = memory.Alloc<IW3::RawFile>();
            script->name = memory.Dup("maps/mp/mp_fixture_fx.gsc");
            script->len = static_cast<int>(text.size());
            script->buffer = memory.Dup(text.c_str());
            source->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, script->name, script, {}, {}, {});
        }

        std::string effectName;
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
            if (named)
            {
                REQUIRE(!result);
                CHECK(result.error().contains("the destroy effect of its dynamic entity 1 of list 0 could not be ported"));
                CHECK(result.error().contains("destination namespace loads under that name"));
                CHECK(!destination.m_zone->IsValid());
                CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP));
                return;
            }
            if (!result)
                FAIL(result.error());
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& cm = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP)->Asset();
        REQUIRE(cm.dynEntDefList[0][1].destroyFx);
        effectName = cm.dynEntDefList[0][1].destroyFx->name;
        INFO(effectName);
        CHECK(effectName != BURST_EFFECT);
        CHECK(effectName.starts_with("porting_iw3_"));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFx>(BURST_EFFECT));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>(effectName));
    }

    TEST_CASE("A dynamic entity dependency that can't be ported invalidates the zone", "[porting][iw3][iw4][clipmap][dynent]")
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "DynEntFailureIW4");
        auto source = CreateSourceZone(GameId::IW3, "DynEntFailureIW3");
        const auto fixture = AddFixture(*source);
        AddDynamicEntities(*source, fixture, 11);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
        REQUIRE(!result);
        CHECK(result.error().contains("the destroy effect of its dynamic entity 1 of list 0 could not be ported"));
        CHECK(result.error().contains("its element type 11 is not one of the game's"));
        CHECK(!destination.m_zone->IsValid());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP));
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("IW3 dynamic entities IW4 cannot represent are refused", "[porting][iw3][iw4][clipmap][dynent]")
    {
        const auto refused = [](const std::function<void(IW3::DynEntityDef&, IW3::clipMap_t&, Zone&)>& change, const unsigned list, const std::string& expected)
        {
            CheckRefused(
                [&change, list](IW3::clipMap_t& cm, Zone& zone)
                {
                    auto& memory = zone.Memory();
                    cm.dynEntCount[list] = 1;
                    cm.dynEntDefList[list] = memory.Alloc<IW3::DynEntityDef>(1);
                    auto& def = cm.dynEntDefList[list][0];
                    def.type = IW3::DYNENT_TYPE_CLUTTER;
                    def.pose.quat[3] = 1.0f;
                    if (list == 0u)
                        def.xModel = cm.staticModelList[0].xmodel;
                    else
                        def.brushModel = 1;
                    def.physPreset = memory.Alloc<IW3::PhysPreset>();
                    def.physPreset->name = memory.Dup("fixture_wood");
                    def.contents = 0x1;
                    change(def, cm, zone);
                },
                expected);
        };

        SECTION("an invalid type")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.type = IW3::DYNENT_TYPE_INVALID;
                },
                0u,
                "its dynamic entity 0 of list 0: its type 0 is neither clutter (1) nor destructible (2)");
        }
        SECTION("a type past destructible")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.type = IW3::DYNENT_TYPE_COUNT;
                },
                1u,
                "its type 3 is neither clutter (1) nor destructible (2)");
        }
        SECTION("a model entity without a model")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.xModel = nullptr;
                },
                0u,
                "its dynamic entity 0 of list 0");
        }
        SECTION("a model entity with a brush model")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.brushModel = 1;
                },
                0u,
                "it is a model entity with brush model 1");
        }
        SECTION("a brush entity with the world's brush model")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.brushModel = 0;
                },
                1u,
                "its brush model 0 is not one of the 1 brush models after the world");
        }
        SECTION("a brush entity past the brush models")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.brushModel = 2;
                },
                1u,
                "its brush model 2 is not one of the 1 brush models after the world");
        }
        SECTION("a brush entity with a model")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t& cm, Zone&)
                {
                    def.xModel = cm.staticModelList[0].xmodel;
                },
                1u,
                "its dynamic entity 0 of list 1");
        }
        SECTION("a physics brush model")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.physicsBrushModel = 1;
                },
                0u,
                "its physics brush model 1 has no established meaning in IW4, where no stock entity sets one");
        }
        SECTION("destroy pieces")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone& zone)
                {
                    def.destroyPieces = zone.Memory().Alloc<IW3::XModelPieces>();
                },
                0u,
                "have no IW4 counterpart");
        }
        SECTION("no phys preset")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.physPreset = nullptr;
                },
                0u,
                "it has no phys preset, from which both engines create its physics object");
        }
        SECTION("a pose that is not finite")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.pose.origin[1] = std::numeric_limits<float>::infinity();
                },
                0u,
                "its dynamic entity 0 of list 0");
        }
        SECTION("a mass that is not finite")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.mass.momentsOfInertia[2] = std::numeric_limits<float>::quiet_NaN();
                },
                1u,
                "its dynamic entity 0 of list 1");
        }
        SECTION("contents IW4 gives another meaning")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone&)
                {
                    def.contents = 0x1 | 0x4;
                },
                0u,
                "have bits 0x00000004 whose meaning IW3 and IW4 don't share");
        }
        SECTION("a dynamic entity model the source does not hold")
        {
            refused(
                [](IW3::DynEntityDef& def, IW3::clipMap_t&, Zone& zone)
                {
                    auto* missing = zone.Memory().Alloc<IW3::XModel>();
                    missing->name = zone.Memory().Dup("fixture_missing");
                    def.xModel = missing;
                },
                0u,
                "the model of its dynamic entity 0 of list 0 could not be ported");
        }
    }

    constexpr auto TRIGGER_CONTENTS = 0x08000001;

    const char* const FIXTURE_ENTITIES = R"({
"classname" "worldspawn"
"ambienttrack" "fixture_music"
"northyaw" "90"
}
{
"classname" "trigger_multiple"
"model" "*2"
"targetname" "zone_a"
"target" "door"
"spawnflags" "1"
}
{
"classname" "script_brushmodel"
"model" "*1"
"targetname" "door"
}
{
"classname" "trigger_use"
"model" "*3"
"hintstring" "Press \"use\" \\ here"
"targetname" "panel_use"
}
{
"classname" "script_brushmodel"
"model" "*3"
"targetname" "panel"
}
{
"classname" "mp_dm_spawn"
"origin" "0 0 0"
"angles" "0 90 0"
}
{
"classname" "script_model"
"model" "fixture_crate"
"origin" "8 8 0"
"script_noteworthy" "crate"
"script_noteworthy" "crate_again"
}
{
"classname" "light"
"origin" "0 0 64"
"pl#" "1"
}
{
"classname" "trigger_radius"
"origin" "32 32 0"
"radius" "64"
"height" "32"
"targetname" "flag_zone"
}
)";

    IW3::cplane_s* AddPlanes(IW3::clipMap_t& cm, Zone& zone, const std::vector<std::array<float, 4>>& added)
    {
        auto& memory = zone.Memory();
        auto* planes = memory.Alloc<IW3::cplane_s>(cm.planeCount + added.size());
        std::memcpy(planes, cm.planes, sizeof(IW3::cplane_s) * cm.planeCount);
        for (auto i = 0u; i < added.size(); i++)
            SetPlane(planes[cm.planeCount + i], added[i][0], added[i][1], added[i][2], added[i][3]);
        for (auto i = 0u; i < cm.numNodes; i++)
            cm.nodes[i].plane = planes + (cm.nodes[i].plane - cm.planes);
        for (auto i = 0u; i < cm.numBrushSides; i++)
            cm.brushsides[i].plane = planes + (cm.brushsides[i].plane - cm.planes);
        cm.planes = planes;
        cm.planeCount += static_cast<int>(added.size());
        return planes;
    }

    void AddTriggerWorld(IW3::clipMap_t& cm, Zone& zone, const std::string& entities = FIXTURE_ENTITIES)
    {
        auto& memory = zone.Memory();
        const auto firstPlane = static_cast<unsigned>(cm.planeCount);
        auto* planes = AddPlanes(cm,
                                 zone,
                                 {
                                     {0.6f,  0.0f, 0.8f,  190.0f },
                                     {-0.6f, 0.0f, -0.8f, -140.0f},
                                     {0.0f,  0.8f, 0.6f,  40.0f  },
                                     {0.8f,  0.6f, 0.0f,  -390.0f},
        });

        auto* sides = memory.Alloc<IW3::cbrushside_t>(cm.numBrushSides + 4u);
        std::memcpy(sides, cm.brushsides, sizeof(IW3::cbrushside_t) * cm.numBrushSides);
        for (auto i = 0u; i < 4u; i++)
        {
            sides[cm.numBrushSides + i].plane = &planes[firstPlane + i];
            sides[cm.numBrushSides + i].materialNum = 0;
        }
        for (auto i = 0u; i < cm.numBrushes; i++)
        {
            if (cm.brushes[i].sides)
                cm.brushes[i].sides = sides + (cm.brushes[i].sides - cm.brushsides);
        }
        const auto firstSide = cm.numBrushSides;
        cm.brushsides = sides;
        cm.numBrushSides += 4u;

        const auto firstBrush = cm.numBrushes;
        auto* brushes = memory.Alloc<IW3::cbrush_t>(cm.numBrushes + 3u);
        std::memcpy(brushes, cm.brushes, sizeof(IW3::cbrush_t) * cm.numBrushes);
        const float slanted[2][3]{
            {200.0f, -32.0f, 0.0f },
            {264.0f, 32.0f,  64.0f}
        };
        const float axial[2][3]{
            {264.0f, -16.0f, 0.0f },
            {296.0f, 16.0f,  32.0f}
        };
        const float shared[2][3]{
            {-300.0f, -300.0f, 0.0f },
            {-268.0f, -268.0f, 32.0f}
        };
        SetBrush(brushes[firstBrush], slanted[0], slanted[1], TRIGGER_CONTENTS, 0);
        brushes[firstBrush].numsides = 3;
        brushes[firstBrush].sides = &sides[firstSide];
        brushes[firstBrush].baseAdjacentSide = cm.brushEdges;
        SetBrush(brushes[firstBrush + 1u], axial[0], axial[1], TRIGGER_CONTENTS, 0);
        SetBrush(brushes[firstBrush + 2u], shared[0], shared[1], TRIGGER_CONTENTS, 0);
        brushes[firstBrush + 2u].numsides = 1;
        brushes[firstBrush + 2u].sides = &sides[firstSide + 3u];
        brushes[firstBrush + 2u].baseAdjacentSide = cm.brushEdges;
        cm.brushes = brushes;
        cm.numBrushes += 3u;

        auto* triggerList = memory.Alloc<IW3::LeafBrush>(2);
        triggerList[0] = static_cast<IW3::LeafBrush>(firstBrush);
        triggerList[1] = static_cast<IW3::LeafBrush>(firstBrush + 1u);
        auto* sharedList = memory.Alloc<IW3::LeafBrush>(1);
        sharedList[0] = static_cast<IW3::LeafBrush>(firstBrush + 2u);
        const auto firstNode = cm.leafbrushNodesCount - 1u;
        auto* nodes = memory.Alloc<IW3::cLeafBrushNode_s>(cm.leafbrushNodesCount + 2u);
        std::memcpy(nodes, cm.leafbrushNodes, sizeof(IW3::cLeafBrushNode_s) * firstNode);
        nodes[firstNode + 2u] = cm.leafbrushNodes[firstNode];
        nodes[firstNode + 2u].data.leaf.brushes[0] = static_cast<IW3::LeafBrush>(cm.numBrushes);
        cm.box_model.leaf.leafBrushNode = static_cast<int>(firstNode + 2u);
        nodes[firstNode].leafBrushCount = 2;
        nodes[firstNode].contents = TRIGGER_CONTENTS;
        nodes[firstNode].data.leaf.brushes = triggerList;
        nodes[firstNode + 1u].leafBrushCount = 1;
        nodes[firstNode + 1u].contents = TRIGGER_CONTENTS;
        nodes[firstNode + 1u].data.leaf.brushes = sharedList;
        cm.leafbrushNodes = nodes;
        cm.leafbrushNodesCount += 2u;

        auto* models = memory.Alloc<IW3::cmodel_t>(5);
        std::memcpy(models, cm.cmodels, sizeof(IW3::cmodel_t) * 2u);
        const float triggerBounds[2][3]{
            {200.0f, -32.0f, 0.0f },
            {296.0f, 32.0f,  64.0f}
        };
        std::memcpy(models[2].mins, triggerBounds[0], sizeof(triggerBounds[0]));
        std::memcpy(models[2].maxs, triggerBounds[1], sizeof(triggerBounds[1]));
        models[2].radius = 60.0f;
        SetLeaf(models[2].leaf, triggerBounds[0], triggerBounds[1], TRIGGER_CONTENTS, 0, static_cast<int>(firstNode));
        std::memcpy(models[3].mins, shared[0], sizeof(shared[0]));
        std::memcpy(models[3].maxs, shared[1], sizeof(shared[1]));
        models[3].radius = 25.6f;
        SetLeaf(models[3].leaf, shared[0], shared[1], TRIGGER_CONTENTS, 0, static_cast<int>(firstNode + 1u));
        models[4] = models[1];
        models[4].radius = 30.5f;
        cm.cmodels = models;
        cm.numSubModels = 5;

        auto* mapEnts = memory.Alloc<IW3::MapEnts>();
        mapEnts->name = memory.Dup(FIXTURE_BSP);
        mapEnts->entityString = memory.Dup(entities.c_str());
        mapEnts->numEntityChars = static_cast<int>(entities.size() + 1u);
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, FIXTURE_BSP, mapEnts, {}, {}, {});
        cm.mapEnts = mapEnts;

        std::vector<IW3::ComPrimaryLight> lights(3);
        lights[1].type = 1;
        lights[1].color[0] = 1.0f;
        lights[1].dir[2] = 1.0f;
        lights[2].type = 3;
        lights[2].color[1] = 1.0f;
        lights[2].radius = 128.0f;
        auto* world = memory.Alloc<IW3::ComWorld>();
        world->name = memory.Dup(FIXTURE_BSP);
        world->isInUse = 1;
        world->primaryLightCount = static_cast<unsigned>(lights.size());
        world->primaryLights = memory.Alloc<IW3::ComPrimaryLight>(lights.size());
        std::memcpy(world->primaryLights, lights.data(), sizeof(IW3::ComPrimaryLight) * lights.size());
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_COMWORLD, FIXTURE_BSP, world, {}, {}, {});
    }

    std::string ReplaceText(std::string text, const std::string& from, const std::string& to)
    {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }

    std::vector<porting::iw3_iw4::MapEntity> ConvertedEntities(const IW4::MapEnts& mapEnts)
    {
        REQUIRE(mapEnts.entityString);
        REQUIRE(mapEnts.numEntityChars == static_cast<int>(std::strlen(mapEnts.entityString) + 1u));
        auto entities = porting::iw3_iw4::ParseEntityString(std::string_view(mapEnts.entityString, static_cast<std::size_t>(mapEnts.numEntityChars)));
        INFO((entities ? std::string() : entities.error()));
        REQUIRE(entities);
        return std::move(*entities);
    }

    std::vector<std::pair<std::string, std::string>> Properties(const porting::iw3_iw4::MapEntity& entity)
    {
        std::vector<std::pair<std::string, std::string>> properties;
        for (const auto& [key, value] : entity.m_properties)
            properties.emplace_back(key, value);
        return properties;
    }

    void CheckCarePackage(const IW4::clipMap_t& cm, const std::vector<porting::iw3_iw4::MapEntity>& entities, const unsigned brushModel)
    {
        REQUIRE(entities.size() >= 2u);
        const auto& collision = entities[entities.size() - 2u];
        const auto& crate = entities.back();
        CHECK(collision.Classname() == "script_brushmodel");
        CHECK(*collision.Last("model") == std::format("*{}", brushModel));
        CHECK(*collision.Last("script_gameobjectname") == "airdrop_pallet");
        CHECK(crate.Classname() == "script_model");
        CHECK(*crate.Last("targetname") == "care_package");
        CHECK(*crate.Last("target") == *collision.Last("targetname"));
        CHECK(*crate.Last("model") == "com_plasticcase_friendly");
        CHECK(*crate.Last("origin") == *collision.Last("origin"));

        REQUIRE(brushModel < cm.numSubModels);
        const auto& model = cm.cmodels[brushModel];
        CHECK(model.bounds.halfSize.x == 30.0f);
        CHECK(model.bounds.halfSize.y == 17.75f);
        CHECK(model.bounds.halfSize.z == 16.0f);
        CHECK(model.leaf.brushContents == 0x8031640);
        CHECK(model.leaf.collAabbCount == 0u);
        REQUIRE(model.leaf.leafBrushNode >= 0);
        REQUIRE(static_cast<unsigned>(model.leaf.leafBrushNode) < cm.leafbrushNodesCount);
        const auto& node = cm.leafbrushNodes[model.leaf.leafBrushNode];
        REQUIRE(node.leafBrushCount == 1);
        const auto brush = node.data.leaf.brushes[0];
        REQUIRE(brush < cm.numBrushes);
        CHECK(cm.brushes[brush].numsides == 0u);
        CHECK(cm.brushContents[brush] == 0x8031640);
        CHECK(cm.brushBounds[brush].midPoint.z == 15.0f);
        CHECK(cm.brushBounds[brush].halfSize.x == 29.0f);
        const auto material = cm.brushes[brush].axialMaterialNum[0][0];
        REQUIRE(material >= 0);
        REQUIRE(static_cast<unsigned>(material) < cm.numMaterials);
        CHECK(std::string(cm.materials[material].name) == "clip_nosight_metal");
        CHECK(cm.materials[material].contents == 0x8031640);
    }

    void CheckConvertedWorld(const IW4::clipMap_t& cm, const IW4::MapEnts& mapEnts, const IW3::clipMap_t& source)
    {
        REQUIRE(cm.numSubModels == 5u);
        const unsigned kept[]{0u, 1u, 3u, 4u};
        for (auto i = 0u; i < 4u; i++)
        {
            CAPTURE(i);
            CHECK(cm.cmodels[i].radius == source.cmodels[kept[i]].radius);
            CHECK(cm.cmodels[i].leaf.leafBrushNode == source.cmodels[kept[i]].leaf.leafBrushNode);
        }

        const auto entities = ConvertedEntities(mapEnts);
        const auto expected = porting::iw3_iw4::ParseEntityString(FIXTURE_ENTITIES);
        REQUIRE(expected);
        REQUIRE(entities.size() == expected->size() + 2u);
        CheckCarePackage(cm, entities, 4u);
        for (auto i = 0u; i < expected->size(); i++)
        {
            CAPTURE(i);
            auto properties = Properties((*expected)[i]);
            for (auto& [key, value] : properties)
            {
                if (key == "model" && value == "*2")
                    value = "?0";
                else if (key == "model" && value == "*3")
                    value = (*expected)[i].Classname() == "trigger_use" ? "?1" : "*2";
            }
            CHECK(Properties(entities[i]) == properties);
        }

        REQUIRE(mapEnts.trigger.count == 2u);
        CHECK(mapEnts.trigger.models[0].firstHull == 0u);
        CHECK(mapEnts.trigger.models[0].hullCount == 2u);
        CHECK(mapEnts.trigger.models[1].firstHull == 2u);
        CHECK(mapEnts.trigger.models[1].hullCount == 1u);
        REQUIRE(mapEnts.trigger.hullCount == 3u);
        CHECK(mapEnts.trigger.slabCount == 3u);
        CHECK(mapEnts.trigger.hulls[0].slabCount == 2u);
        CHECK(mapEnts.trigger.hulls[1].slabCount == 0u);
        CHECK(mapEnts.trigger.hulls[2].slabCount == 1u);
        for (auto i = 0u; i < 2u; i++)
            CHECK(mapEnts.trigger.models[i].contents == 0x28000001);
        for (auto i = 0u; i < 3u; i++)
            CHECK(mapEnts.trigger.hulls[i].contents == 0x28000001);

        REQUIRE(mapEnts.stageCount == 1);
        REQUIRE(mapEnts.stages);
        CHECK(std::string(mapEnts.stages[0].name) == "stage 0");
        CHECK(mapEnts.stages[0].triggerIndex == 1024u);
        CHECK(mapEnts.stages[0].sunPrimaryLightIndex == 1);
        CHECK(mapEnts.stages[0].origin[0] == 0.0f);
        CHECK(mapEnts.stages[0].origin[1] == 0.0f);
        CHECK(mapEnts.stages[0].origin[2] == 0.0f);
    }

    std::expected<XAssetInfoGeneric*, std::string> PortTriggerWorld(Zone& source, Destination& destination, const Zone& stock, const bool entitiesFirst)
    {
        porting::AssetPorter porter(porting::SourceScope(source), destination.m_context, porting::DestinationStock({&stock}));
        if (entitiesFirst)
        {
            if (auto entities = porter.Port<IW3::AssetMapEnts>(FIXTURE_BSP); !entities)
                return std::unexpected(entities.error());
        }
        auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
        if (result)
            porter.Complete();
        return result;
    }

    TEST_CASE("IW3 map entities port to IW4 with trigger models, renumbered brush models and one stage", "[porting][iw3][iw4][clipmap][mapents]")
    {
        const auto entitiesFirst = GENERATE(false, true);
        CAPTURE(entitiesFirst);
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, entitiesFirst ? "MapEntsFirstIW4" : "MapEntsIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "MapEntsIW3");
            AddFixture(*source,
                       [](IW3::clipMap_t& cm, Zone& zone)
                       {
                           AddTriggerWorld(cm, zone);
                       });
            const auto result = PortTriggerWorld(*source, destination, *stock, entitiesFirst);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* clipAsset = loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP);
        const auto* entsAsset = loaded->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP);
        REQUIRE(clipAsset);
        REQUIRE(entsAsset);
        CHECK(clipAsset->Asset()->mapEnts == entsAsset->Asset());

        auto expectedZone = CreateSourceZone(GameId::IW3, "MapEntsIW3Expected");
        const auto expected = AddFixture(*expectedZone,
                                         [](IW3::clipMap_t& cm, Zone& zone)
                                         {
                                             AddTriggerWorld(cm, zone);
                                         });
        CheckConvertedWorld(*clipAsset->Asset(), *entsAsset->Asset(), *expected.m_cm);

        const auto& cm = *expected.m_cm;
        const auto& triggers = entsAsset->Asset()->trigger;
        const std::vector<std::pair<unsigned, std::vector<unsigned>>> models{
            {0u, {cm.numBrushes - 3u, cm.numBrushes - 2u}},
            {1u, {cm.numBrushes - 1u}                    },
        };
        for (const auto& [model, brushIndices] : models)
        {
            CAPTURE(model);
            std::vector<const IW3::cbrush_t*> brushes;
            for (const auto index : brushIndices)
                brushes.emplace_back(&cm.brushes[index]);
            trigger_query::Comparison comparison;
            trigger_query::Compare(brushes, triggers, model, 200000u, 11u + model, comparison);
            INFO(comparison.m_first_failure);
            CHECK(comparison.m_inside > 1000u);
            CHECK(comparison.m_capsule_contacts > comparison.m_inside);
            CHECK(comparison.m_point_mismatches == 0u);
            CHECK(comparison.m_capsule_misses == 0u);
            CHECK(comparison.m_capsule_excess == 0u);
        }

        const float inside[3]{240.0f, 0.0f, 30.0f};
        const float aboveSlant[3]{258.0f, 0.0f, 60.0f};
        const float pastUnpaired[3]{230.0f, 30.0f, 60.0f};
        const float axialPart[3]{280.0f, 0.0f, 16.0f};
        CHECK(trigger_query::IW4TriggerContainsPoint(triggers, 0u, inside));
        CHECK(!trigger_query::IW4TriggerContainsPoint(triggers, 0u, aboveSlant));
        CHECK(!trigger_query::IW4TriggerContainsPoint(triggers, 0u, pastUnpaired));
        CHECK(trigger_query::IW4TriggerContainsPoint(triggers, 0u, axialPart));
        CHECK(!trigger_query::IW4TriggerContainsPoint(triggers, 1u, axialPart));
    }

    constexpr auto FIXTURE_LEVEL_SCRIPT = R"(main()
{
	maps\mp\_load::main();
	zone = getent( "zone_a", "targetname" );
	door = getent( zone.target, "targetname" );
	panel = getent( "panel", "targetname" );
	use = getent( "panel_use", "targetname" );
	flag = getent( "flag_zone", "targetname" );
	crates = getentarray( "crate", "script_noteworthy" );
	spawns = getentarray( "mp_dm_spawn", "classname" );
	zone thread watch( door );
}

watch( door )
{
	for ( ;; )
	{
		self waittill( "trigger" );
		door hide();
	}
}
)";

    struct EntityLookup
    {
        std::string m_value;
        std::string m_key;
    };

    std::vector<EntityLookup> LiteralLookups(const std::string& text)
    {
        const auto analysis = porting::iw3_iw4::AnalyzeScript(text);
        REQUIRE(analysis);
        std::vector<EntityLookup> lookups;
        for (const auto& call : analysis->m_calls)
        {
            if ((call.m_name != "getent" && call.m_name != "getentarray") || call.m_arguments.size() != 2u)
                continue;
            const auto literal = [&analysis](const std::pair<std::size_t, std::size_t>& argument) -> std::optional<std::string>
            {
                if (argument.second != argument.first + 1u || analysis->m_tokens[argument.first].m_kind != porting::iw3_iw4::ScriptTokenKind::STRING)
                    return std::nullopt;
                return analysis->m_tokens[argument.first].m_text;
            };
            const auto value = literal(call.m_arguments[0]);
            const auto key = literal(call.m_arguments[1]);
            if (value && key)
                lookups.emplace_back(*value, *key);
        }
        return lookups;
    }

    std::vector<const porting::iw3_iw4::MapEntity*> Matching(const std::vector<porting::iw3_iw4::MapEntity>& entities, const EntityLookup& lookup)
    {
        std::vector<const porting::iw3_iw4::MapEntity*> matching;
        for (const auto& entity : entities)
        {
            const auto matches = std::ranges::any_of(entity.m_properties,
                                                     [&lookup](const auto& property)
                                                     {
                                                         return porting::iw3_iw4::SameKey(property.m_key, lookup.m_key) && property.m_value == lookup.m_value;
                                                     });
            if (matches)
                matching.emplace_back(&entity);
        }
        return matching;
    }

    TEST_CASE("A level script's entity lookups find the same entities in the converted map, and the brush triggers it finds name trigger models",
              "[porting][iw3][iw4][clipmap][mapents][scripts]")
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "MapEntsScriptIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "MapEntsScriptIW3");
            AddFixture(*source,
                       [](IW3::clipMap_t& cm, Zone& zone)
                       {
                           AddTriggerWorld(cm, zone);
                       });
            for (const auto& [name, text] : {
                     std::pair<std::string, std::string>{"maps/mp/mp_fixture.gsc", FIXTURE_LEVEL_SCRIPT},
                     std::pair<std::string, std::string>{"maps/mp/_load.gsc",      "main()\n{\n}\n"    }
            })
            {
                auto& memory = source->Memory();
                auto* file = memory.Alloc<IW3::RawFile>();
                file->name = memory.Dup(name.c_str());
                file->len = static_cast<int>(text.size());
                file->buffer = memory.Dup(text.c_str());
                source->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
            }
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            if (auto script = porter.Port<IW3::AssetRawFile>("maps/mp/mp_fixture.gsc"); !script)
                FAIL(script.error());
            if (auto world = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP); !world)
                FAIL(world.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* entsAsset = loaded->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP);
        REQUIRE(entsAsset);
        REQUIRE(loaded->m_pools.GetAsset<IW4::AssetRawFile>("maps/mp/mp_fixture.gsc"));
        const auto converted = ConvertedEntities(*entsAsset->Asset());
        const auto original = porting::iw3_iw4::ParseEntityString(FIXTURE_ENTITIES);
        REQUIRE(original);

        const auto lookups = LiteralLookups(FIXTURE_LEVEL_SCRIPT);
        REQUIRE(lookups.size() == 6u);
        auto triggers = 0u;
        for (const auto& lookup : lookups)
        {
            CAPTURE(lookup.m_value, lookup.m_key);
            const auto before = Matching(*original, lookup);
            const auto after = Matching(converted, lookup);
            CHECK(!before.empty());
            REQUIRE(after.size() == before.size());
            for (auto i = 0u; i < after.size(); i++)
            {
                CHECK(after[i]->Classname() == before[i]->Classname());
                const auto* model = before[i]->Last("model");
                if (!model || !model->starts_with('*') || !before[i]->Classname().starts_with("trigger_"))
                    continue;
                const auto* convertedModel = after[i]->Last("model");
                REQUIRE(convertedModel);
                CHECK(convertedModel->starts_with('?'));
                const auto index = std::stoul(convertedModel->substr(1u));
                CHECK(index < entsAsset->Asset()->trigger.count);
                triggers++;
            }
        }
        CHECK(triggers == 2u);

        const auto* zone = Matching(converted, EntityLookup{"zone_a", "targetname"}).front();
        const auto door = Matching(converted, EntityLookup{*zone->Last("target"), "targetname"});
        REQUIRE(door.size() == 1u);
        CHECK(door.front()->Classname() == "script_brushmodel");
    }

    TEST_CASE("The world brush plan keeps shared, unreferenced and dynamic entity brush models and orders triggers by first use",
              "[porting][iw3][iw4][clipmap][mapents]")
    {
        IW3::clipMap_t cm{};
        cm.numSubModels = 7;
        IW3::DynEntityDef dynamic[2]{};
        dynamic[0].brushModel = 5;
        dynamic[1].brushModel = 0;
        cm.dynEntCount[1] = 2;
        cm.dynEntDefList[1] = dynamic;
        const auto entities = porting::iw3_iw4::ParseEntityString(R"({ "classname" "worldspawn" }
{ "classname" "trigger_once" "model" "*6" }
{ "classname" "trigger_hurt" "model" "*2" }
{ "classname" "trigger_damage" "model" "*6" }
{ "classname" "script_brushmodel" "model" "*2" }
{ "classname" "trigger_multiple" "model" "*5" }
{ "classname" "trigger_use_touch" "model" "*3" }
)");
        REQUIRE(entities);
        const auto plan = porting::iw3_iw4::WorldBrushPlan::Make(cm, &*entities, nullptr);
        REQUIRE(plan);
        CHECK(plan->BrushModelCount() == 6u);
        CHECK(plan->CarePackageModel() == 5u);
        CHECK(plan->TriggerSourceModels() == std::vector<unsigned>{6u, 2u, 5u, 3u});
        CHECK(plan->BrushModelOf(0u) == 0u);
        CHECK(plan->BrushModelOf(1u) == 1u);
        CHECK(plan->BrushModelOf(2u) == 2u);
        CHECK(!plan->BrushModelOf(3u));
        CHECK(plan->BrushModelOf(4u) == 3u);
        CHECK(plan->BrushModelOf(5u) == 4u);
        CHECK(!plan->BrushModelOf(6u));

        auto withCrate = *entities;
        withCrate.emplace_back(porting::iw3_iw4::MapEntity{
            .m_properties = {{"classname", "script_model"}, {"targetname", "airdrop_crate"}}
        });
        const auto crated = porting::iw3_iw4::WorldBrushPlan::Make(cm, &withCrate, nullptr);
        REQUIRE(crated);
        CHECK(crated->BrushModelCount() == 5u);
        CHECK(!crated->CarePackageModel());
        CHECK(crated->IsIdentity() == plan->IsIdentity());
        const auto unplanned = porting::iw3_iw4::WorldBrushPlan::Make(cm, nullptr, nullptr);
        REQUIRE(unplanned);
        CHECK(!unplanned->CarePackageModel());
        CHECK(plan->TriggerModelOf(6u) == 0u);
        CHECK(plan->TriggerModelOf(2u) == 1u);
        CHECK(plan->TriggerModelOf(5u) == 2u);
        CHECK(plan->TriggerModelOf(3u) == 3u);
        CHECK(!plan->TriggerModelOf(1u));
        CHECK(!plan->IsIdentity());

        const auto identity = porting::iw3_iw4::WorldBrushPlan::Make(cm, nullptr, nullptr);
        REQUIRE(identity);
        CHECK(identity->IsIdentity());
        CHECK(identity->TriggerSourceModels().empty());

        IW3::GfxWorld world{};
        IW3::GfxBrushModel drawn[7]{};
        drawn[3].surfaceCount = 2;
        world.modelCount = 7;
        world.models = drawn;
        const auto refused = porting::iw3_iw4::WorldBrushPlan::Make(cm, &*entities, &world);
        REQUIRE(!refused);
        CHECK(refused.error().contains("brush model 3 is named only by triggers"));

        const auto outOfRange = porting::iw3_iw4::ParseEntityString(R"({ "classname" "worldspawn" }
{ "classname" "trigger_once" "model" "*7" }
)");
        REQUIRE(outOfRange);
        CHECK(!porting::iw3_iw4::WorldBrushPlan::Make(cm, &*outOfRange, nullptr));
        const auto worldModel = porting::iw3_iw4::ParseEntityString(R"({ "classname" "worldspawn" }
{ "classname" "trigger_once" "model" "*0" }
)");
        REQUIRE(worldModel);
        CHECK(!porting::iw3_iw4::WorldBrushPlan::Make(cm, &*worldModel, nullptr));
    }

    TEST_CASE("A dynamic entity keeps its brush model across the renumbering the triggers cause", "[porting][iw3][iw4][clipmap][mapents][dynent]")
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "MapEntsDynEntIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "MapEntsDynEntIW3");
            const auto fixture = AddFixture(*source,
                                            [](IW3::clipMap_t& cm, Zone& zone)
                                            {
                                                AddTriggerWorld(cm, zone);
                                            });
            AddDynamicEntities(*source, fixture);
            fixture.m_cm->dynEntDefList[1][0].brushModel = 4;
            const auto result = PortTriggerWorld(*source, destination, *stock, false);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& cm = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP)->Asset();
        REQUIRE(cm.numSubModels == 5u);
        REQUIRE(cm.dynEntCount[0] == 2u);
        REQUIRE(cm.dynEntCount[1] == 1u);
        CHECK(cm.dynEntDefList[1][0].brushModel == 3u);
        CHECK(cm.dynEntDefList[0][0].brushModel == 0u);
        CHECK(cm.dynEntDefList[0][1].brushModel == 0u);
        CHECK(cm.cmodels[3].radius == 30.5f);
    }

    std::string MapEntsRefusal(const std::string& entities, const std::function<void(IW3::clipMap_t&, Zone&)>& change = {})
    {
        const auto stock = CreateIW4Stock();
        Destination destination(GameId::IW4, "MapEntsRefusedIW4");
        auto source = CreateSourceZone(GameId::IW3, "MapEntsRefusedIW3");
        AddFixture(*source,
                   [&entities, &change](IW3::clipMap_t& cm, Zone& zone)
                   {
                       AddTriggerWorld(cm, zone, entities);
                       if (change)
                           change(cm, zone);
                   });
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
        REQUIRE(!result);
        CHECK(!destination.m_zone->IsValid());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetClipMapMp>(FIXTURE_BSP));
        return result.error();
    }

    TEST_CASE("IW3 map entities IW4 cannot represent are refused and invalidate the zone", "[porting][iw3][iw4][clipmap][mapents]")
    {
        const std::string base = FIXTURE_ENTITIES;
        const auto expectRefusal = [](const std::string& error, const std::string& part)
        {
            INFO(error);
            CHECK(error.contains(part));
        };

        SECTION("worldspawn not first")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(ReplaceText(base, "\"worldspawn\"", "\"info_notnull\""), "\"mp_dm_spawn\"", "\"worldspawn\"")),
                          "first entity is not worldspawn");
        }
        SECTION("no classname")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"classname\" \"mp_dm_spawn\"\n", "")), "it has no classname");
        }
        SECTION("a class IW4 doesn't spawn")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"mp_dm_spawn\"", "\"trigger_lookat\"")), "class trigger_lookat is refused");
        }
        SECTION("a dynamic entity class")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"mp_dm_spawn\"", "\"dyn_model\"")), R"(starts with "dyn_")");
        }
        SECTION("a turret without weaponinfo")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"mp_dm_spawn\"", "\"misc_turret\"")), "it has no weaponinfo");
        }
        SECTION("an unterminated quote")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"0 90 0\"", "\"0 90 0")), "");
        }
        SECTION("an unbalanced brace")
        {
            expectRefusal(MapEntsRefusal(base + "{\n\"classname\" \"info_notnull\"\n"), "");
        }
        SECTION("a model no source zone holds")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"fixture_crate\"", "\"fixture_missing\"")), R"(its model "fixture_missing" could not be ported)");
        }
        SECTION("a brush model the clip map doesn't have")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"*1\"", "\"*9\"")), "names brush model 9");
        }
        SECTION("the world model on an entity")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"*1\"", "\"*0\"")), "names brush model 0");
        }
        SECTION("a malformed brush model")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"*1\"", "\"*1x\"")), "is not \"*\" followed by a brush model number");
        }
        SECTION("a trigger model in IW3")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"fixture_crate\"", "\"?1\"")), "names a trigger model");
        }
        SECTION("a trigger on solid brushes")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"*2\"", "\"*4\"")), "has contents 0x1");
        }
        SECTION("a brush trigger without a brush model")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"model\" \"*2\"\n", "")), "it needs a brush model");
        }
        SECTION("a repeated model key")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"model\" \"*1\"", "\"model\" \"*1\"\n\"model\" \"*4\"")), R"(repeats the key "model")");
        }
        SECTION("a primary light ComWorld doesn't have")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"pl#\" \"1\"", "\"pl#\" \"3\"")), "primary light 3 is not one of the 3 primary lights");
        }
        SECTION("the empty primary light")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"pl#\" \"1\"", "\"pl#\" \"0\"")), "primary light 0 is the empty light");
        }
        SECTION("a turret weapon on another class")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"radius\" \"64\"", "\"weaponinfo\" \"saw_bipod_stand_mp\"")), "weaponinfo");
        }
        SECTION("a pickup weapon no source zone holds")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"mp_dm_spawn\"", "\"weapon_fixture_missing_mp\"")), R"(its pickup weapon "fixture_missing_mp")");
        }
        SECTION("a world without a sun")
        {
            expectRefusal(MapEntsRefusal(base,
                                         [](IW3::clipMap_t&, Zone& zone)
                                         {
                                             auto* world = zone.m_pools.GetAsset<IW3::AssetComWorld>(FIXTURE_BSP)->Asset();
                                             world->primaryLights[1].type = 2;
                                         }),
                          "no sun at primary light 1");
        }
        SECTION("an entity over the IW3 key limit")
        {
            std::string many;
            for (auto i = 0; i < 64; i++)
                many += std::format("\"key{}\" \"value\"\n", i);
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"angles\" \"0 90 0\"\n", many)), "");
        }
        SECTION("a token over the IW3 length limit")
        {
            expectRefusal(MapEntsRefusal(ReplaceText(base, "\"0 90 0\"", std::format("\"{}\"", std::string(1024, 'a')))), "");
        }
    }

    TEST_CASE("A map entity model a stock model shadows takes a private name only where its references are rewritten",
              "[porting][iw3][iw4][clipmap][mapents][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "MapEntsShadowStock");
        AddIW4CarePackageModel(*stock);
        auto* techset = AddIW4Techset2d(*stock);
        auto* image = AddIW4Image(*stock, "stock_col", ImageSpec{});
        auto* material = AddIW4Material2d(*stock, "stock_mtl", image, techset);
        AddIW4Model(*stock, FIXTURE_MODEL, STATIC_MODEL_SPEC, {material}, nullptr, nullptr);

        const auto scripted = GENERATE(false, true);
        CAPTURE(scripted);
        Destination destination(GameId::IW4, scripted ? "MapEntsPublicIW4" : "MapEntsPrivateIW4");
        auto source = CreateSourceZone(GameId::IW3, "MapEntsShadowIW3");
        auto fixture = AddFixture(*source,
                                  [](IW3::clipMap_t& cm, Zone& zone)
                                  {
                                      AddTriggerWorld(cm, zone);
                                  });
        fixture.m_cm->numStaticModels = 0;
        fixture.m_cm->staticModelList = nullptr;
        if (scripted)
        {
            auto& memory = source->Memory();
            auto* script = memory.Alloc<IW3::RawFile>();
            const std::string text = std::format("main()\n{{\n    precacheModel( \"{}\" );\n}}\n", FIXTURE_MODEL);
            script->name = memory.Dup("maps/mp/mp_fixture.gsc");
            script->len = static_cast<int>(text.size());
            script->buffer = memory.Dup(text.c_str());
            source->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, script->name, script, {}, {}, {});
        }

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
        if (scripted)
        {
            REQUIRE(!result);
            CHECK(result.error().contains("it would replace IW4 xmodel \"fixture_crate\""));
            return;
        }
        if (!result)
            FAIL(result.error());
        porter.Complete();
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto* entsAsset = loaded->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP);
        REQUIRE(entsAsset);
        const auto entities = ConvertedEntities(*entsAsset->Asset());
        const auto* model = entities[6].Last("model");
        REQUIRE(model);
        CHECK(model->starts_with("porting_iw3_"));
        CHECK(loaded->m_pools.GetAsset(IW4::ASSET_TYPE_XMODEL, *model));
        CHECK(!loaded->m_pools.GetAsset(IW4::ASSET_TYPE_XMODEL, FIXTURE_MODEL));
        CHECK(entities[6].Count("script_noteworthy") == 2u);
        CHECK(*entities[6].First("script_noteworthy") == "crate");
        CHECK(*entities[6].Last("script_noteworthy") == "crate_again");
    }

    constexpr auto TURRET_WEAPON = "fixture_turret_mp";
    constexpr auto TURRET_ENTITY = R"({
"classname" "misc_turret"
"weaponinfo" "fixture_turret_mp"
"model" "fixture_crate"
"origin" "64 0 32"
"angles" "0 90 0"
"spawnflags" "1"
"export" "3"
"rightarc" "20"
"toparc" "10"
}
)";

    IW3::WeaponDef* AddTurretWeapon(Zone& zone, const std::string& name, const IW3::weapClass_t weaponClass = static_cast<IW3::weapClass_t>(7))
    {
        auto& memory = zone.Memory();
        auto* weapon = memory.Alloc<IW3::WeaponDef>();
        weapon->szInternalName = memory.Dup(name.c_str());
        weapon->szDisplayName = "";
        weapon->weapType = static_cast<IW3::weapType_t>(0);
        weapon->weapClass = weaponClass;
        weapon->szAmmoName = "";
        weapon->szClipName = "";
        weapon->szSharedAmmoCapName = "";
        weapon->damage = 130;
        weapon->minDamage = 130;
        weapon->iFireTime = 50;
        weapon->leftArc = 45.0f;
        weapon->rightArc = 45.0f;
        weapon->topArc = 15.0f;
        weapon->bottomArc = 15.0f;
        weapon->playerSpread = 0.5f;
        weapon->pitchConvergenceTime = 0.3f;
        weapon->yawConvergenceTime = 1.5f;
        weapon->maxRange = 0.0f;
        weapon->fAnimHorRotateInc = 15.0f;
        weapon->fOOPosAnimLength[0] = porting::iw3_iw4::OO_POS_ANIM_LENGTH_IN_FALLBACK;
        weapon->fOOPosAnimLength[1] = porting::iw3_iw4::OO_POS_ANIM_LENGTH_OUT_FALLBACK;
        weapon->fMaxDamageRange = porting::iw3_iw4::MAX_DAMAGE_RANGE_DEFAULT;
        weapon->fMinDamageRange = porting::iw3_iw4::MIN_DAMAGE_RANGE_DEFAULT;
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_WEAPON, name, weapon, {}, {}, {});
        return weapon;
    }

    struct TurretSource
    {
        std::string m_entities = std::string(FIXTURE_ENTITIES) + TURRET_ENTITY;
        std::function<void(Zone&)> m_change;
    };

    std::unique_ptr<Zone> CreateTurretSource(const std::string& zoneName, const TurretSource& turret)
    {
        auto source = CreateSourceZone(GameId::IW3, zoneName);
        AddFixture(*source,
                   [&turret](IW3::clipMap_t& cm, Zone& zone)
                   {
                       AddTriggerWorld(cm, zone, turret.m_entities);
                       AddTurretWeapon(zone, TURRET_WEAPON);
                       AddIW3Material2d(zone, porting::iw3_iw4::IW3_TRACER_MATERIAL, AddIW3Image(zone, "fixture_tracer_col", ImageSpec{}), AddIW3Techset2d(zone));
                       if (turret.m_change)
                           turret.m_change(zone);
                   });
        return source;
    }

    std::unique_ptr<Zone> CreateTurretStock(const bool shadowing)
    {
        auto stock = CreateIW4Stock();
        if (shadowing)
        {
            auto& memory = stock->Memory();
            auto* weapon = memory.Alloc<IW4::WeaponCompleteDef>();
            weapon->szInternalName = TURRET_WEAPON;
            weapon->weapDef = memory.Alloc<IW4::WeaponDef>();
            weapon->weapDef->weapClass = static_cast<IW4::weapClass_t>(1);
            stock->m_pools.AddAsset(IW4::ASSET_TYPE_WEAPON, TURRET_WEAPON, weapon, {}, {}, {});
        }
        return stock;
    }

    std::expected<XAssetInfoGeneric*, std::string>
        PortTurretWorld(Zone& source, Destination& destination, const Zone& stock, const bool entitiesFirst, const bool turretUse = true)
    {
        auto capabilities = porting::iw3_iw4::Iw4xRuntimeCapabilities();
        if (!turretUse)
            std::erase(capabilities, porting::RuntimeCapability::IW4X_IW3_TURRET_USE);
        const auto destinationStock = porting::DestinationStock({&stock}).WithCapabilities(std::move(capabilities));
        porting::AssetPorter porter(porting::SourceScope(source), destination.m_context, destinationStock);
        if (entitiesFirst)
        {
            if (auto entities = porter.Port<IW3::AssetMapEnts>(FIXTURE_BSP); !entities)
                return std::unexpected(entities.error());
        }
        auto result = porter.Port<IW3::AssetClipMapPvs>(FIXTURE_BSP);
        if (result)
            porter.Complete();
        return result;
    }

    std::vector<porting::iw3_iw4::MapEntity> Turrets(const std::vector<porting::iw3_iw4::MapEntity>& entities)
    {
        std::vector<porting::iw3_iw4::MapEntity> turrets;
        for (const auto& entity : entities)
        {
            if (entity.Classname() == "misc_turret" || entity.Classname() == "misc_mg42")
                turrets.emplace_back(entity);
        }
        return turrets;
    }

    void CheckTurretWeapon(const Zone& loaded, const std::string& name)
    {
        INFO(name);
        const auto* asset = loaded.m_pools.GetAsset<IW4::AssetWeapon>(name);
        REQUIRE(asset);
        const auto& def = *asset->Asset()->weapDef;
        CHECK(def.weapClass == static_cast<IW4::weapClass_t>(8));
        CHECK(std::string_view(def.szAmmoName ? def.szAmmoName : "").empty());
        CHECK(std::string_view(def.szClipName ? def.szClipName : "").empty());
        CHECK(std::string_view(def.szSharedAmmoCapName ? def.szSharedAmmoCapName : "").empty());
        CHECK(!def.sharedAmmo);
        CHECK(def.leftArc == 45.0f);
        CHECK(def.rightArc == 45.0f);
        CHECK(def.topArc == 15.0f);
        CHECK(def.bottomArc == 15.0f);
        CHECK(def.playerSpread == 0.5f);
        CHECK(def.pitchConvergenceTime == 0.3f);
        CHECK(def.yawConvergenceTime == 1.5f);
        CHECK(def.maxRange == 0.0f);
        CHECK(def.fAnimHorRotateInc == 15.0f);
        CHECK(asset->Asset()->iFireTime == 50);
        CHECK(def.turretOverheatUpRate == 0.0f);
        CHECK(def.turretOverheatDownRate == 0.0f);
        CHECK(!def.turretBarrelSpinEnabled);

        const auto* record = loaded.m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::WeaponCompatibilityRecordName(name));
        REQUIRE(record);
        const auto& file = *record->Asset();
        const auto compatibility = porting::iw3_iw4::ReadWeaponCompatibility(std::string_view(file.data.buffer, static_cast<std::size_t>(file.len)));
        REQUIRE(compatibility);
        CHECK(compatibility->m_iw3_turret_use);
        CHECK(compatibility->m_iw3_tracer);
    }

    TEST_CASE("An IW3 turret converts with its weapon under a private identity, keeps its keys and its correspondence after the source zones are gone",
              "[porting][iw3][iw4][clipmap][mapents][turret]")
    {
        const auto entitiesFirst = GENERATE(false, true);
        CAPTURE(entitiesFirst);
        const auto stock = CreateTurretStock(true);
        Destination destination(GameId::IW4, entitiesFirst ? "TurretFirstIW4" : "TurretIW4");
        {
            auto source = CreateTurretSource("TurretIW3", {});
            const auto result = PortTurretWorld(*source, destination, *stock, entitiesFirst);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* entsAsset = loaded->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP);
        REQUIRE(entsAsset);
        const auto entities = ConvertedEntities(*entsAsset->Asset());
        const auto expected = porting::iw3_iw4::ParseEntityString(std::string(FIXTURE_ENTITIES) + TURRET_ENTITY);
        REQUIRE(expected);
        REQUIRE(entities.size() == expected->size() + 2u);
        const auto& turret = entities[expected->size() - 1u];
        REQUIRE(turret.Classname() == "misc_turret");

        const auto weapon = *turret.First("weaponinfo");
        CHECK(weapon.starts_with("porting_iw3_"));
        CHECK(weapon.ends_with("_mp"));
        CHECK(weapon.size() == 47u);
        auto properties = Properties(expected->back());
        for (auto& [key, value] : properties)
        {
            if (key == "weaponinfo")
                value = weapon;
        }
        CHECK(Properties(turret) == properties);
        for (const auto* key : {"maxrange", "convergencetime", "yawconvergencetime", "pitchconvergencetime"})
            CHECK(turret.Count(key) == 0u);
        CheckTurretWeapon(*loaded, weapon);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetWeapon>(TURRET_WEAPON));
        CHECK(stock->m_pools.GetAsset<IW4::AssetWeapon>(TURRET_WEAPON)->Asset()->weapDef->weapClass == static_cast<IW4::weapClass_t>(1));
    }

    TEST_CASE("IW3 turrets that omit their arcs, or share one weapon, keep a single converted weapon", "[porting][iw3][iw4][clipmap][mapents][turret]")
    {
        const auto stock = CreateTurretStock(false);
        Destination destination(GameId::IW4, "TurretSharedIW4");
        {
            TurretSource turret;
            turret.m_entities = std::string(FIXTURE_ENTITIES) + R"({
"classname" "misc_turret"
"weaponinfo" "fixture_turret_mp"
"model" "fixture_crate"
"origin" "64 0 32"
}
{
"classname" "misc_mg42"
"weaponinfo" "fixture_turret_mp"
"model" "fixture_crate"
"origin" "-64 0 32"
"leftarc" "30"
"bottomarc" "5"
"damage" "40"
"playerSpread" "2"
}
)";
            auto source = CreateTurretSource("TurretSharedIW3", turret);
            const auto result = PortTurretWorld(*source, destination, *stock, false);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto turrets = Turrets(ConvertedEntities(*loaded->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP)->Asset()));
        REQUIRE(turrets.size() == 2u);
        CHECK(*turrets[0].First("weaponinfo") == *turrets[1].First("weaponinfo"));
        CHECK(turrets[0].m_properties.size() == 4u);
        CHECK(turrets[0].Count("leftarc") == 0u);
        CHECK(*turrets[1].First("leftarc") == "30");
        CHECK(*turrets[1].First("bottomarc") == "5");
        CHECK(*turrets[1].First("damage") == "40");
        CHECK(*turrets[1].First("playerSpread") == "2");
        CheckTurretWeapon(*loaded, *turrets[0].First("weaponinfo"));
        auto weapons = 0u;
        for ([[maybe_unused]] const auto* weapon : loaded->m_pools.PoolAssets<IW4::AssetWeapon>())
            weapons++;
        CHECK(weapons == 1u);
    }

    void AddTurretScript(Zone& zone)
    {
        constexpr std::string_view text = "main()\n{\n\tprecacheturret( \"fixture_turret_mp\" );\n}\n";
        auto& memory = zone.Memory();
        auto* file = memory.Alloc<IW3::RawFile>();
        file->name = "maps/mp/fixture_turret_names.gsc";
        file->len = static_cast<int>(text.size());
        file->buffer = memory.Dup(std::string(text).c_str());
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, file->name, file, {}, {}, {});
    }

    TEST_CASE("An IW3 turret weapon a map script names keeps its public name", "[porting][iw3][iw4][clipmap][mapents][turret][namespace]")
    {
        const auto stock = CreateTurretStock(false);
        Destination destination(GameId::IW4, "TurretPublicIW4");
        {
            TurretSource turret;
            turret.m_change = AddTurretScript;
            auto source = CreateTurretSource("TurretPublicIW3", turret);
            const auto result = PortTurretWorld(*source, destination, *stock, false);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto turrets = Turrets(ConvertedEntities(*loaded->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP)->Asset()));
        REQUIRE(turrets.size() == 1u);
        CHECK(*turrets[0].First("weaponinfo") == TURRET_WEAPON);
        CheckTurretWeapon(*loaded, TURRET_WEAPON);
    }

    std::string TurretRefusal(const TurretSource& turret, const bool turretUse = true, const bool shadowing = false)
    {
        const auto stock = CreateTurretStock(shadowing);
        Destination destination(GameId::IW4, "TurretRefusedIW4");
        auto source = CreateTurretSource("TurretRefusedIW3", turret);
        const auto result = PortTurretWorld(*source, destination, *stock, false, turretUse);
        REQUIRE(!result);
        CHECK(!destination.m_zone->IsValid());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetMapEnts>(FIXTURE_BSP));
        return result.error();
    }

    TEST_CASE("IW3 turrets IW4 cannot represent are refused and invalidate the zone", "[porting][iw3][iw4][clipmap][mapents][turret]")
    {
        const auto withTurret = [](const std::string& from, const std::string& to)
        {
            TurretSource turret;
            turret.m_entities = std::string(FIXTURE_ENTITIES) + ReplaceText(TURRET_ENTITY, from, to);
            return turret;
        };
        const auto expectRefusal = [](const std::string& error, const std::string& part)
        {
            INFO(error);
            CHECK(error.contains(part));
        };

        for (const auto* key : {"maxrange", "convergencetime", "yawconvergencetime", "pitchconvergencetime"})
        {
            CAPTURE(key);
            expectRefusal(TurretRefusal(withTurret("\"toparc\" \"10\"", std::format("\"{}\" \"5\"", key))),
                          std::format(R"(it has the key "{}", which IW4's turret spawn reads)", key));
        }
        expectRefusal(TurretRefusal(withTurret("\"weaponinfo\" \"fixture_turret_mp\"\n", "")), "it has no weaponinfo");
        expectRefusal(TurretRefusal(withTurret("\"fixture_turret_mp\"", "\"fixture_missing_mp\"")), R"(its turret weapon "fixture_missing_mp" could not be ported)");
        expectRefusal(TurretRefusal(withTurret("\"fixture_crate\"", "\"fixture_missing\"")), R"(its model "fixture_missing" could not be ported)");

        {
            TurretSource turret;
            turret.m_change = [](Zone& zone)
            {
                zone.m_pools.GetAsset<IW3::AssetWeapon>(TURRET_WEAPON)->Asset()->weapClass = static_cast<IW3::weapClass_t>(1);
            };
            expectRefusal(TurretRefusal(turret), R"(its weaponinfo "fixture_turret_mp" is no turret)");
        }
        {
            TurretSource turret;
            turret.m_change = [](Zone& zone)
            {
                zone.m_pools.GetAsset<IW3::AssetWeapon>(TURRET_WEAPON)->Asset()->szClipName = "fixture_clip";
            };
            expectRefusal(TurretRefusal(turret), "its ammunition name is empty");
        }
        {
            TurretSource turret;
            turret.m_change = [](Zone& zone)
            {
                zone.m_pools.GetAsset<IW3::AssetWeapon>(TURRET_WEAPON)->Asset()->fAnimHorRotateInc = 0.0f;
                zone.m_pools.GetAsset<IW3::AssetWeapon>(TURRET_WEAPON)->Asset()->weapClass = static_cast<IW3::weapClass_t>(8);
            };
            expectRefusal(TurretRefusal(turret), "is no turret");
        }
        expectRefusal(TurretRefusal({}, false), "it is a turret: IW4 refuses its use to a player standing more than 16 units above it");
        expectRefusal(TurretRefusal({.m_change = AddTurretScript}, true, true), R"(it would replace IW4 weapon "fixture_turret_mp" of zone "ClipMapStockIW4", which the destination namespace loads under that name)");
    }

    TEST_CASE("IW3 turret and non-player weapons have no ammunition pools only when IW3 can't give them to a player", "[porting][iw3][iw4][weapon][ammo][turret]")
    {
        auto zone = CreateSourceZone(GameId::IW3, "TurretPoolsIW3");
        auto* turret = AddTurretWeapon(*zone, "fixture_turret_mp");
        const std::vector<const Zone*> zones{zone.get()};
        const porting::iw3_iw4::AmmoPoolScope scope{.m_source_game = "iw3", .m_destination_zone = "fixture", .m_namespace_zones = {}};

        CHECK(porting::iw3_iw4::IsIw3NeverHeldWithoutPools(*turret));
        const auto pools = porting::iw3_iw4::Iw3AmmoPoolNames(*turret, zones, scope);
        REQUIRE(pools);
        CHECK(pools->m_ammo.empty());
        CHECK(pools->m_clip.empty());
        CHECK(pools->m_shared_ammo_cap.empty());

        auto* nonPlayer = AddTurretWeapon(*zone, "fixture_nonplayer_mp", static_cast<IW3::weapClass_t>(8));
        CHECK(porting::iw3_iw4::IsIw3NeverHeldWithoutPools(*nonPlayer));
        const auto nonPlayerPools = porting::iw3_iw4::Iw3AmmoPoolNames(*nonPlayer, zones, scope);
        REQUIRE(nonPlayerPools);
        CHECK(nonPlayerPools->m_ammo.empty());
        nonPlayer->szClipName = "fixture_clip";
        CHECK(!porting::iw3_iw4::IsIw3NeverHeldWithoutPools(*nonPlayer));
        CHECK(!porting::iw3_iw4::Iw3AmmoPoolNames(*nonPlayer, zones, scope));

        auto* rifle = AddTurretWeapon(*zone, "fixture_rifle_mp", static_cast<IW3::weapClass_t>(0));
        CHECK(!porting::iw3_iw4::IsIw3NeverHeldWithoutPools(*rifle));
        CHECK(!porting::iw3_iw4::Iw3AmmoPoolNames(*rifle, zones, scope));

        turret->szClipName = "fixture_clip";
        CHECK(!porting::iw3_iw4::IsIw3NeverHeldWithoutPools(*turret));
        CHECK(!porting::iw3_iw4::Iw3AmmoPoolNames(*turret, zones, scope));

        turret->szAmmoName = "fixture_ammo";
        const auto named = porting::iw3_iw4::Iw3AmmoPoolNames(*turret, zones, scope);
        REQUIRE(named);
        CHECK(named->m_ammo.starts_with("porting_iw3_ammo_") == named->m_ammo.starts_with("porting_"));
        CHECK(!named->m_ammo.empty());
    }
} // namespace
