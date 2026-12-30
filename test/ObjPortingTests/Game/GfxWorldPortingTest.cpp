#include "FxTestUtils.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/GfxWorldTransfer.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW3ToIW4/Fastfile/FastfileConversionIW3ToIW4.h"
#include "Game/IW3ToIW4/World/WorldConversionIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "Porting/ConversionPlan.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"
#include "XModelTestUtils.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <vector>

using namespace porting_test;
using namespace image_test;
using namespace material_test;
using namespace xmodel_test;

namespace
{
    constexpr auto BSP = "maps/mp/mp_fixture.d3dbsp";
    constexpr auto TREE_MODEL = "fixture_tree";
    constexpr auto ROCK_MODEL = "fixture_rock";
    constexpr auto PROBE_SIZE = 8u;
    constexpr auto STATIC_SURFACES = 6u;
    constexpr auto SURFACES = 8u;
    constexpr auto PRIMARY_LIGHTS = 3u;

    const ModelSpec STATIC_MODEL_SPEC{
        .m_bone_count = 1,
        .m_root_bone_count = 1,
        .m_surfaces = {SurfaceSpec{}},
        .m_lod_count = 1,
        .m_coll_lod = 0,
        .m_coll_surfs = 1,
    };

    std::vector<std::uint8_t> ProbePixels(const std::uint8_t seed)
    {
        std::vector<std::uint8_t> pixels;
        for (auto face = 0u; face < 6u; face++)
        {
            for (auto size = PROBE_SIZE; size >= 1u; size /= 2u)
            {
                for (auto texel = 0u; texel < size * size; texel++)
                {
                    const auto base = static_cast<std::uint8_t>((face * 43u + size * 17u + texel * 29u + seed) % 256u);
                    pixels.insert(pixels.end(), {base, static_cast<std::uint8_t>(255u - base), static_cast<std::uint8_t>(texel % 2u ? 255u : 0u), 60u});
                }
                if (size == 1u)
                    break;
            }
        }
        return pixels;
    }

    XAssetInfoGeneric* AddProbe(Zone& zone, const std::string& name, const std::uint8_t seed)
    {
        ImageSpec spec;
        spec.m_map_type = MAP_CUBE;
        spec.m_width = PROBE_SIZE;
        spec.m_height = PROBE_SIZE;
        spec.m_semantic = 1;
        spec.m_unit = ProbePixels(seed);
        return AddIW3Image(zone, name, spec);
    }

    struct Grid
    {
        std::vector<std::uint16_t> m_row_starts{0};
        std::vector<std::uint8_t> m_raw;
        std::vector<IW3::GfxLightGridEntry> m_entries;
        std::vector<IW3::GfxLightGridColors> m_colors;
    };

    void SetSurface(IW3::GfxSurface& surface, IW3::Material* material, const unsigned index, const char flags)
    {
        surface.tris.firstVertex = static_cast<int>(index * 4u);
        surface.tris.vertexCount = 4;
        surface.tris.triCount = 2;
        surface.tris.baseIndex = static_cast<int>((SURFACES - 1u - index) * 6u);
        surface.material = material;
        surface.lightmapIndex = 0;
        surface.reflectionProbeIndex = static_cast<char>(index % 2u);
        surface.primaryLightIndex = static_cast<char>(index % PRIMARY_LIGHTS);
        surface.flags = flags;
        const auto x = static_cast<float>(index) * 100.0f;
        surface.bounds[0][0] = x;
        surface.bounds[0][1] = 0.0f;
        surface.bounds[0][2] = 0.0f;
        surface.bounds[1][0] = x + 64.0f;
        surface.bounds[1][1] = 64.0f;
        surface.bounds[1][2] = 8.0f;
    }

    void SetTree(IW3::GfxAabbTree& tree,
                 const float x0,
                 const float x1,
                 const std::uint16_t start,
                 const std::uint16_t count,
                 const std::uint16_t noDecalStart,
                 const std::uint16_t noDecalCount)
    {
        tree.mins[0] = x0;
        tree.mins[1] = 0.0f;
        tree.mins[2] = 0.0f;
        tree.maxs[0] = x1;
        tree.maxs[1] = 64.0f;
        tree.maxs[2] = 64.0f;
        tree.startSurfIndex = start;
        tree.surfaceCount = count;
        tree.startSurfIndexNoDecal = noDecalStart;
        tree.surfaceCountNoDecal = noDecalCount;
    }

    struct Fixture
    {
        IW3::GfxWorld* m_world;
        XAssetInfoGeneric* m_asset;
        std::vector<XAssetInfoGeneric*> m_dependencies;
        std::shared_ptr<Grid> m_grid;
    };

    XAssetInfoGeneric* AddWorldModel(Zone& zone, const std::string& name, XAssetInfoGeneric* material)
    {
        return AddIW3Model(zone, name, STATIC_MODEL_SPEC, {material}, nullptr, false);
    }

    Fixture AddFixture(Zone& zone, const std::function<void(IW3::GfxWorld&, Fixture&)>& change = {})
    {
        auto& memory = zone.Memory();
        Fixture fixture{};
        auto& dependencies = fixture.m_dependencies;

        auto* techset = AddIW3Techset2d(zone);
        auto* colour = AddIW3Image(zone, "fixture_world_col", ImageSpec{});
        auto* late = AddIW3Material2d(zone, "fixture_world_late", colour, techset, Material2dSpec{.m_sort_key = 43});
        auto* early = AddIW3Material2d(zone, "fixture_world_early", colour, techset, Material2dSpec{.m_sort_key = 4, .m_state_bits_0 = BLEND_STATE_BITS_IW3});
        auto* other = AddIW3Material2d(zone, "fixture_world_other", colour, techset, Material2dSpec{.m_sort_key = 43});
        auto* tree = AddWorldModel(zone, TREE_MODEL, late);
        auto* rock = AddWorldModel(zone, ROCK_MODEL, late);
        auto* primary = AddIW3Image(zone, "*lightmap0_primary", ImageSpec{.m_width = 8, .m_height = 8, .m_semantic = 0, .m_category = 1, .m_seed = 3});
        auto* secondary = AddIW3Image(zone, "*lightmap0_secondary", ImageSpec{.m_width = 8, .m_height = 8, .m_semantic = 0, .m_category = 1, .m_seed = 4});
        auto* probe0 = AddProbe(zone, "*reflection_probe0", 11);
        auto* probe1 = AddProbe(zone, "*reflection_probe1", 23);
        auto* sky = AddIW3Image(zone, "fixture_sky", ImageSpec{.m_seed = 5});
        auto* outdoor = AddIW3Image(zone, "$outdoor_fixture", ImageSpec{.m_seed = 6});
        dependencies = {late, early, other, tree, rock, primary, secondary, probe0, probe1, sky, outdoor};

        auto* world = memory.Alloc<IW3::GfxWorld>();
        fixture.m_world = world;
        world->name = memory.Dup(BSP);
        world->baseName = memory.Dup("mp_fixture");
        world->planeCount = 1;
        world->nodeCount = 3;
        world->dpvsPlanes.planes = memory.Alloc<IW3::cplane_s>(1);
        world->dpvsPlanes.planes[0].normal[0] = 1.0f;
        world->dpvsPlanes.planes[0].dist = 300.0f;
        world->dpvsPlanes.nodes = memory.Alloc<std::uint16_t>(3);
        world->dpvsPlanes.nodes[0] = 0;
        world->dpvsPlanes.nodes[1] = 0xFFFF;
        world->dpvsPlanes.nodes[2] = 0xFFFE;

        world->vertexCount = SURFACES * 4u;
        world->vd.vertices = memory.Alloc<IW3::GfxWorldVertex>(world->vertexCount);
        for (auto v = 0u; v < world->vertexCount; v++)
        {
            auto& vertex = world->vd.vertices[v];
            vertex.xyz[0] = static_cast<float>(v / 4u) * 100.0f + ((v % 4u) == 1u || (v % 4u) == 2u ? 64.0f : 0.0f);
            vertex.xyz[1] = (v % 4u) >= 2u ? 64.0f : 0.0f;
            vertex.xyz[2] = static_cast<float>(v % 3u);
            vertex.binormalSign = 1.0f;
            vertex.color.packed = 0xFF000000u | v;
            vertex.texCoord[0] = static_cast<float>(v) * 0.25f;
            vertex.lmapCoord[1] = static_cast<float>(v) * 0.125f;
            vertex.normal.packed = 0x7F7FFFu + v;
        }
        world->vertexLayerDataSize = 4;
        world->vld.data = memory.Alloc<char>(4);
        world->indexCount = static_cast<int>(SURFACES * 6u);
        world->indices = memory.Alloc<std::uint16_t>(SURFACES * 6u);
        for (auto s = 0u; s < SURFACES; s++)
        {
            const std::array<std::uint16_t, 6> quad{0, 1, 2, 0, 2, 3};
            for (auto k = 0u; k < quad.size(); k++)
                world->indices[(SURFACES - 1u - s) * 6u + k] = static_cast<std::uint16_t>((quad[k] + s) % 4u);
        }

        auto* lateMaterial = static_cast<IW3::Material*>(late->m_ptr);
        auto* earlyMaterial = static_cast<IW3::Material*>(early->m_ptr);
        auto* otherMaterial = static_cast<IW3::Material*>(other->m_ptr);
        world->surfaceCount = static_cast<int>(SURFACES);
        auto& dpvs = world->dpvs;
        dpvs.staticSurfaceCount = STATIC_SURFACES;
        dpvs.staticSurfaceCountNoDecal = STATIC_SURFACES - 1u;
        dpvs.surfaces = memory.Alloc<IW3::GfxSurface>(SURFACES);
        const std::array<IW3::Material*, SURFACES> materials{
            lateMaterial, earlyMaterial, otherMaterial, lateMaterial, earlyMaterial, otherMaterial, otherMaterial, lateMaterial};
        for (auto s = 0u; s < SURFACES; s++)
            SetSurface(dpvs.surfaces[s], materials[s], s, static_cast<char>(s == 3u ? 3 : 1));

        dpvs.sortedSurfIndex = memory.Alloc<std::uint16_t>(STATIC_SURFACES * 2u - 1u);
        const std::array<std::uint16_t, STATIC_SURFACES * 2u - 1u> sorted{2, 0, 1, 5, 4, 3, 2, 0, 1, 5, 4};
        std::ranges::copy(sorted, dpvs.sortedSurfIndex);
        dpvs.litSurfsBegin = 0;
        dpvs.litSurfsEnd = STATIC_SURFACES;
        dpvs.decalSurfsBegin = STATIC_SURFACES;
        dpvs.decalSurfsEnd = STATIC_SURFACES;
        dpvs.emissiveSurfsBegin = STATIC_SURFACES;
        dpvs.emissiveSurfsEnd = STATIC_SURFACES;
        dpvs.smodelVisDataCount = 4;
        dpvs.surfaceVisDataCount = 4;

        dpvs.smodelCount = 2;
        dpvs.smodelInsts = memory.Alloc<IW3::GfxStaticModelInst>(2);
        dpvs.smodelDrawInsts = memory.Alloc<IW3::GfxStaticModelDrawInst>(2);
        for (auto i = 0u; i < 2u; i++)
        {
            auto& inst = dpvs.smodelInsts[i];
            auto& draw = dpvs.smodelDrawInsts[i];
            inst.mins[0] = 10.0f + 300.0f * static_cast<float>(i);
            inst.mins[1] = -5.0f;
            inst.mins[2] = 0.0f;
            inst.maxs[0] = inst.mins[0] + 30.0f;
            inst.maxs[1] = 25.0f;
            inst.maxs[2] = 40.0f;
            draw.model = static_cast<IW3::XModel*>((i == 0u ? tree : rock)->m_ptr);
            draw.placement.origin[0] = inst.mins[0] + 15.0f;
            draw.placement.origin[1] = 10.0f;
            draw.placement.origin[2] = 0.0f;
            draw.placement.axis[0][1] = 1.0f;
            draw.placement.axis[1][0] = -1.0f;
            draw.placement.axis[2][2] = 1.0f;
            draw.placement.scale = i == 0u ? 1.5f : 0.75f;
            draw.cullDist = i == 0u ? 1000000.0f : 3754.6401f;
            draw.reflectionProbeIndex = static_cast<char>(i);
            draw.primaryLightIndex = static_cast<char>(i + 1u);
            draw.flags = static_cast<char>(i == 0u ? 1 : 0);
        }
        dpvs.smodelInsts[1].groundLighting.packed = 0xFF806040u;

        world->dpvsPlanes.cellCount = 2;
        world->cells = memory.Alloc<IW3::GfxCell>(2);
        auto& cell0 = world->cells[0];
        auto& cell1 = world->cells[1];
        cell0.maxs[0] = 300.0f;
        cell0.maxs[1] = 64.0f;
        cell0.maxs[2] = 64.0f;
        cell1.mins[0] = 300.0f;
        cell1.maxs[0] = 600.0f;
        cell1.maxs[1] = 64.0f;
        cell1.maxs[2] = 64.0f;
        cell0.aabbTreeCount = 3;
        cell0.aabbTree = memory.Alloc<IW3::GfxAabbTree>(3);
        SetTree(cell0.aabbTree[0], 0.0f, 300.0f, 0, 3, 6, 3);
        cell0.aabbTree[0].childCount = 2;
        cell0.aabbTree[0].childrenOffset = 44;
        SetTree(cell0.aabbTree[1], 0.0f, 100.0f, 0, 1, 6, 1);
        SetTree(cell0.aabbTree[2], 100.0f, 300.0f, 1, 2, 7, 2);
        cell0.aabbTree[2].smodelIndexCount = 1;
        cell0.aabbTree[2].smodelIndexes = memory.Alloc<std::uint16_t>(1);
        cell1.aabbTreeCount = 2;
        cell1.aabbTree = memory.Alloc<IW3::GfxAabbTree>(2);
        SetTree(cell1.aabbTree[0], 300.0f, 600.0f, 3, 3, 9, 2);
        cell1.aabbTree[0].smodelIndexCount = 1;
        cell1.aabbTree[0].smodelIndexes = memory.Alloc<std::uint16_t>(1);
        cell1.aabbTree[0].smodelIndexes[0] = 1;
        cell1.aabbTree[1].mins[0] = cell1.aabbTree[1].mins[1] = cell1.aabbTree[1].mins[2] = std::numeric_limits<float>::max();
        cell1.aabbTree[1].maxs[0] = cell1.aabbTree[1].maxs[1] = cell1.aabbTree[1].maxs[2] = -std::numeric_limits<float>::max();
        for (auto c = 0u; c < 2u; c++)
        {
            auto& cell = world->cells[c];
            cell.portalCount = 1;
            cell.portals = memory.Alloc<IW3::GfxPortal>(1);
            auto& portal = cell.portals[0];
            portal.cell = &world->cells[1u - c];
            portal.plane.coeffs[0] = c == 0u ? 1.0f : -1.0f;
            portal.plane.coeffs[3] = c == 0u ? 300.0f : -300.0f;
            portal.vertexCount = 4;
            portal.vertices = memory.Alloc<IW3::vec3_t>(4);
            for (auto v = 0u; v < 4u; v++)
            {
                portal.vertices[v].x = 300.0f;
                portal.vertices[v].y = v >= 2u ? 64.0f : 0.0f;
                portal.vertices[v].z = v == 1u || v == 2u ? 64.0f : 0.0f;
            }
            portal.hullAxis[0][1] = 1.0f;
            portal.hullAxis[1][2] = 1.0f;
            cell.reflectionProbeCount = 1;
            cell.reflectionProbes = memory.Alloc<char>(1);
            cell.reflectionProbes[0] = static_cast<char>(c);
        }

        world->reflectionProbeCount = 2;
        world->reflectionProbes = memory.Alloc<IW3::GfxReflectionProbe>(2);
        world->reflectionProbes[0].reflectionImage = static_cast<IW3::GfxImage*>(probe0->m_ptr);
        world->reflectionProbes[0].origin[0] = 150.0f;
        world->reflectionProbes[1].reflectionImage = static_cast<IW3::GfxImage*>(probe1->m_ptr);
        world->reflectionProbes[1].origin[0] = 450.0f;

        world->lightmapCount = 1;
        world->lightmaps = memory.Alloc<IW3::GfxLightmapArray>(1);
        world->lightmaps[0].primary = static_cast<IW3::GfxImage*>(primary->m_ptr);
        world->lightmaps[0].secondary = static_cast<IW3::GfxImage*>(secondary->m_ptr);

        world->skySurfCount = 1;
        world->skyStartSurfs = memory.Alloc<int>(1);
        world->skyStartSurfs[0] = 1;
        world->skyImage = static_cast<IW3::GfxImage*>(sky->m_ptr);
        world->skySamplerState = static_cast<char>(0xEB);

        world->sunPrimaryLightIndex = 1;
        world->primaryLightCount = PRIMARY_LIGHTS;
        world->shadowGeom = memory.Alloc<IW3::GfxShadowGeometry>(PRIMARY_LIGHTS);
        world->shadowGeom[1].surfaceCount = 3;
        world->shadowGeom[1].sortedSurfIndex = memory.Alloc<std::uint16_t>(3);
        world->shadowGeom[1].sortedSurfIndex[0] = 0;
        world->shadowGeom[1].sortedSurfIndex[1] = 3;
        world->shadowGeom[1].sortedSurfIndex[2] = 4;
        world->shadowGeom[1].smodelCount = 2;
        world->shadowGeom[1].smodelIndex = memory.Alloc<std::uint16_t>(2);
        world->shadowGeom[1].smodelIndex[1] = 1;
        world->shadowGeom[2].surfaceCount = 1;
        world->shadowGeom[2].sortedSurfIndex = memory.Alloc<std::uint16_t>(1);
        world->shadowGeom[2].sortedSurfIndex[0] = 2;
        world->lightRegion = memory.Alloc<IW3::GfxLightRegion>(PRIMARY_LIGHTS);
        world->lightRegion[2].hullCount = 1;
        world->lightRegion[2].hulls = memory.Alloc<IW3::GfxLightRegionHull>(1);
        world->lightRegion[2].hulls[0].kdopHalfSize[0] = 32.0f;
        world->lightRegion[2].hulls[0].axisCount = 1;
        world->lightRegion[2].hulls[0].axis = memory.Alloc<IW3::GfxLightRegionAxis>(1);
        world->lightRegion[2].hulls[0].axis[0].dir[2] = 1.0f;
        world->lightRegion[2].hulls[0].axis[0].halfSize = 12.0f;

        fixture.m_grid = std::make_shared<Grid>();
        auto& grid = *fixture.m_grid;
        for (const auto value : {100, 1, 100, 1, 0, 0})
        {
            grid.m_raw.emplace_back(static_cast<std::uint8_t>(value & 0xFF));
            grid.m_raw.emplace_back(static_cast<std::uint8_t>(value >> 8));
        }
        grid.m_raw.insert(grid.m_raw.end(), {1, 1, 0, 0});
        grid.m_entries.resize(1);
        grid.m_entries[0].primaryLightIndex = 1;
        grid.m_colors.resize(1);
        world->lightGrid.sunPrimaryLightIndex = 1;
        std::ranges::fill(world->lightGrid.mins, 100);
        std::ranges::fill(world->lightGrid.maxs, 100);
        world->lightGrid.rowAxis = 0;
        world->lightGrid.colAxis = 1;
        const auto own = [&memory](const auto& values)
        {
            using Value_t = std::remove_cvref_t<decltype(values[0])>;
            auto* copy = memory.Alloc<Value_t>(values.size());
            std::ranges::copy(values, copy);
            return copy;
        };
        world->lightGrid.rowDataStart = own(grid.m_row_starts);
        world->lightGrid.rawRowDataSize = static_cast<unsigned>(grid.m_raw.size());
        world->lightGrid.rawRowData = reinterpret_cast<char*>(own(grid.m_raw));
        world->lightGrid.entryCount = 1;
        world->lightGrid.entries = own(grid.m_entries);
        world->lightGrid.colorCount = 1;
        world->lightGrid.colors = own(grid.m_colors);

        world->modelCount = 3;
        world->models = memory.Alloc<IW3::GfxBrushModel>(3);
        world->models[0].surfaceCount = STATIC_SURFACES;
        world->models[0].surfaceCountNoDecal = STATIC_SURFACES - 1u;
        world->models[1].startSurfIndex = STATIC_SURFACES;
        world->models[1].surfaceCount = 2;
        world->models[1].surfaceCountNoDecal = 2;
        for (auto i = 0u; i < 3u; i++)
        {
            world->models[i].bounds[0][0] = static_cast<float>(i) * 10.0f;
            world->models[i].bounds[1][0] = static_cast<float>(i) * 10.0f + 3.0f;
            world->models[i].bounds[1][1] = 4.0f;
            world->models[i].bounds[1][2] = 12.0f;
        }
        world->maxs[0] = 800.0f;
        world->maxs[1] = 64.0f;
        world->maxs[2] = 64.0f;

        world->materialMemoryCount = 3;
        world->materialMemory = memory.Alloc<IW3::MaterialMemory>(3);
        world->materialMemory[0] = {lateMaterial, 100};
        world->materialMemory[1] = {earlyMaterial, 200};
        world->materialMemory[2] = {otherMaterial, 300};

        world->outdoorImage = static_cast<IW3::GfxImage*>(outdoor->m_ptr);
        for (auto i = 0u; i < 4u; i++)
            world->outdoorLookupMatrix[i][i] = 1.0f;

        if (change)
            change(*world, fixture);

        fixture.m_asset = zone.m_pools.AddAsset(IW3::ASSET_TYPE_GFXWORLD, BSP, world, dependencies, {}, {});
        return fixture;
    }

    std::unique_ptr<Zone> CreateStock(const bool withTree)
    {
        auto stock = CreateSourceZone(GameId::IW4, "GfxWorldStockIW4");
        auto* techset = AddIW4Techset2d(*stock);
        if (withTree)
        {
            auto* image = AddIW4Image(*stock, "stock_tree_col", ImageSpec{.m_seed = 9});
            auto* material = AddIW4Material2d(*stock, "stock_tree_mtl", image, techset);
            AddIW4Model(*stock, TREE_MODEL, STATIC_MODEL_SPEC, {material}, nullptr, nullptr);
        }
        return stock;
    }

    porting::DestinationStock StockOf(const Zone& stock, const bool iw4x)
    {
        auto destinationStock = porting::DestinationStock({&stock});
        if (iw4x)
            destinationStock = destinationStock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());
        return destinationStock;
    }

    std::string PortRefusal(const std::function<void(IW3::GfxWorld&, Fixture&)>& change)
    {
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source, change);
        const auto stock = CreateStock(false);
        Destination destination(GameId::IW4, "mp_fixture");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
        const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
        REQUIRE(!result);
        CHECK(!destination.m_zone->IsValid());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP));
        return result.error();
    }

    TEST_CASE("An IW3 GfxWorld ports to IW4 with its surfaces reordered and every surface index remapped", "[porting][iw3][iw4][gfxworld]")
    {
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        const auto fixture = AddFixture(*source);
        std::vector<IW3::GfxSurface> sourceSurfaces(fixture.m_world->dpvs.surfaces, fixture.m_world->dpvs.surfaces + SURFACES);
        std::vector<std::uint16_t> sourceIndices(fixture.m_world->indices, fixture.m_world->indices + SURFACES * 6u);
        std::vector<std::uint16_t> sourceSorted(fixture.m_world->dpvs.sortedSurfIndex, fixture.m_world->dpvs.sortedSurfIndex + STATIC_SURFACES * 2u - 1u);
        const auto stock = CreateStock(false);

        Destination destination(GameId::IW4, "mp_fixture");
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
            const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto* asset = loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP);
        REQUIRE(asset);
        const auto& world = *asset->Asset();
        const auto& dpvs = world.dpvs;

        CHECK(std::string(world.baseName) == "mp_fixture");
        CHECK(world.surfaceCount == SURFACES);
        CHECK(dpvs.staticSurfaceCount == STATIC_SURFACES);
        CHECK(dpvs.staticSurfaceCountNoDecal == STATIC_SURFACES - 1u);
        CHECK(world.lastSunPrimaryLightIndex == 1u);
        CHECK(world.primaryLightCount == PRIMARY_LIGHTS);
        CHECK(world.sortKeyLitDecal == 6u);
        CHECK(world.sortKeyEffectDecal == 39u);
        CHECK(world.sortKeyEffectAuto == 48u);
        CHECK(world.sortKeyDistortion == 43u);
        CHECK(world.fogTypesAllowed == 1);
        CHECK(world.mapVtxChecksum == 0u);
        CHECK(world.heroOnlyLightCount == 0u);

        const std::array<unsigned, SURFACES> expectedOrder{1, 4, 0, 2, 3, 5, 6, 7};
        for (auto i = 0u; i < SURFACES; i++)
        {
            CAPTURE(i);
            const auto& surface = dpvs.surfaces[i];
            const auto& from = sourceSurfaces[expectedOrder[i]];
            CHECK(surface.tris.firstVertex == static_cast<unsigned>(from.tris.firstVertex));
            CHECK(surface.tris.baseIndex == i * 6u);
            for (auto k = 0u; k < 3u * from.tris.triCount; k++)
                CHECK(world.draw.indices[surface.tris.baseIndex + k] == sourceIndices[from.tris.baseIndex + k]);
            CHECK(surface.laf.fields.flags == from.flags);
            CHECK(surface.laf.fields.primaryLightIndex == from.primaryLightIndex);
            CHECK(surface.laf.fields.reflectionProbeIndex == from.reflectionProbeIndex);
            CHECK(surface.laf.fields.lightmapIndex == 0);
            CHECK(std::abs(dpvs.surfacesBounds[i].bounds.midPoint.v[0] - (from.bounds[0][0] + 32.0f)) < 0.001f);
        }
        CHECK(dpvs.surfaces[0].material->info.sortKey == 34u);
        CHECK(dpvs.surfaces[2].material->info.sortKey == 47u);
        CHECK(dpvs.shadowCasterSurfsBegin == 0u);
        CHECK(dpvs.shadowCasterSurfsEnd == STATIC_SURFACES);
        CHECK(dpvs.litOpaqueSurfsBegin == 0u);
        CHECK(dpvs.litOpaqueSurfsEnd == 0u);
        CHECK(dpvs.litTransSurfsEnd == 0u);
        CHECK(dpvs.emissiveSurfsBegin == STATIC_SURFACES);
        CHECK(dpvs.emissiveSurfsEnd == STATIC_SURFACES);

        for (auto position = 0u; position < STATIC_SURFACES * 2u - 1u; position++)
        {
            CAPTURE(position);
            CHECK(dpvs.surfaces[dpvs.sortedSurfIndex[position]].tris.firstVertex
                  == static_cast<unsigned>(sourceSurfaces[sourceSorted[position]].tris.firstVertex));
        }

        REQUIRE(world.skyCount == 1);
        CHECK(world.skies[0].skySurfCount == 1);
        CHECK(world.skies[0].skyStartSurfs[0] == 1);
        CHECK(dpvs.surfaces[dpvs.sortedSurfIndex[1]].tris.firstVertex == 0u);
        CHECK(static_cast<unsigned char>(world.skies[0].skySamplerState) == 0xEBu);
        CHECK(std::string(world.skies[0].skyImage->name) == "fixture_sky");

        REQUIRE(world.modelCount == 3);
        CHECK(world.models[0].startSurfIndex == 0u);
        CHECK(world.models[0].surfaceCount == STATIC_SURFACES);
        CHECK(world.models[1].startSurfIndex == STATIC_SURFACES);
        CHECK(world.models[1].surfaceCount == 2u);
        CHECK(world.models[2].surfaceCount == 0u);
        CHECK(std::abs(world.models[1].radius - std::sqrt(1.5f * 1.5f + 2.0f * 2.0f + 6.0f * 6.0f)) < 0.001f);

        const auto shadowSurfaces = [&world](const unsigned light)
        {
            std::set<unsigned> vertices;
            for (auto s = 0u; s < world.shadowGeom[light].surfaceCount; s++)
                vertices.emplace(world.dpvs.surfaces[world.shadowGeom[light].sortedSurfIndex[s]].tris.firstVertex);
            return vertices;
        };
        CHECK(shadowSurfaces(1) == std::set<unsigned>{0u, 12u, 16u});
        CHECK(shadowSurfaces(2) == std::set<unsigned>{8u});
        CHECK(world.shadowGeom[1].sortedSurfIndex[0] < world.shadowGeom[1].sortedSurfIndex[1]);
        CHECK(world.shadowGeom[1].sortedSurfIndex[1] < world.shadowGeom[1].sortedSurfIndex[2]);
        CHECK(world.shadowGeom[1].smodelCount == 2u);
        CHECK(world.shadowGeom[1].smodelIndex[1] == 1u);
        REQUIRE(world.lightRegion);
        REQUIRE(world.lightRegion[2].hullCount == 1u);
        CHECK(world.lightRegion[2].hulls[0].axis[0].halfSize == 12.0f);

        REQUIRE(world.dpvsPlanes.cellCount == 2);
        CHECK(world.aabbTreeCounts[0] == 3);
        CHECK(world.aabbTreeCounts[1] == 2);
        const auto& root = world.aabbTrees[0].aabbTree[0];
        CHECK(root.childCount == 2u);
        CHECK(root.childrenOffset == static_cast<int>(sizeof(IW4::GfxAabbTree)));
        CHECK(world.aabbTrees[0].aabbTree[2].smodelIndexCount == 1u);
        CHECK(world.aabbTrees[0].aabbTree[2].startSurfIndex == 1u);
        CHECK(world.aabbTrees[0].aabbTree[2].startSurfIndexNoDecal == 7u);
        CHECK(world.aabbTrees[1].aabbTree[0].smodelIndexes[0] == 1u);
        const auto& empty = world.aabbTrees[1].aabbTree[1].bounds;
        CHECK(empty.midPoint.v[0] == 0.0f);
        CHECK(empty.halfSize.v[0] == porting::iw3_iw4::IW4_EMPTY_TREE_HALF_SIZE);
        CHECK(empty.halfSize.v[2] == porting::iw3_iw4::IW4_EMPTY_TREE_HALF_SIZE);
        CHECK(world.cells[0].portals[0].cellIndex == 1u);
        CHECK(world.cells[1].portals[0].cellIndex == 0u);
        CHECK(world.cells[0].portals[0].plane.coeffs[3] == 300.0f);
        CHECK(world.cells[1].reflectionProbes[0] == 1);
        CHECK(world.cells[0].bounds.halfSize.v[0] >= 150.0f);

        REQUIRE(dpvs.smodelCount == 2u);
        const auto& tree = dpvs.smodelDrawInsts[0];
        const auto& rock = dpvs.smodelDrawInsts[1];
        CHECK(std::string(tree.model->name) == TREE_MODEL);
        CHECK(tree.model->materialHandles[0] == dpvs.surfaces[2].material);
        CHECK(rock.model->materialHandles[0] == tree.model->materialHandles[0]);
        CHECK(std::string(rock.model->name) == ROCK_MODEL);
        CHECK(tree.placement.scale == 1.5f);
        CHECK(tree.placement.axis[0][1] == 1.0f);
        CHECK(tree.placement.axis[1][0] == -1.0f);
        CHECK(tree.placement.origin[0] == 25.0f);
        CHECK(tree.cullDist == 0u);
        CHECK(rock.cullDist == 3755u);
        CHECK(static_cast<unsigned char>(tree.flags) == porting::iw3_iw4::IW4_SMODEL_NO_SHADOW);
        CHECK(static_cast<unsigned char>(rock.flags) == porting::iw3_iw4::IW4_SMODEL_GROUND_LIGHTING);
        CHECK(rock.groundLighting.packed == 0xFF806040u);
        CHECK(tree.primaryLightIndex == 1);
        CHECK(rock.reflectionProbeIndex == 1);
        CHECK(tree.firstMtlSkinIndex == 0);
        CHECK(dpvs.smodelInsts[0].lightingOrigin[0] == 25.0f);
        CHECK(dpvs.smodelInsts[0].lightingOrigin[1] == 10.0f);
        CHECK(dpvs.smodelInsts[0].lightingOrigin[2] == 20.0f);
        CHECK(dpvs.smodelInsts[1].lightingOrigin[0] == 325.0f);

        CHECK(world.draw.vertexCount == SURFACES * 4u);
        CHECK(world.draw.indexCount == SURFACES * 6u);
        CHECK(world.draw.vd.vertices[5].color.packed == (0xFF000000u | 5u));
        CHECK(world.draw.vd.vertices[7].lmapCoord[1] == 0.875f);
        CHECK(world.draw.vertexLayerDataSize == 4u);
        REQUIRE(world.draw.lightmapCount == 1);
        CHECK(std::string(world.draw.lightmaps[0].primary->name).find("lightmap0_primary") != std::string::npos);
        CHECK(std::string(world.draw.lightmaps[0].secondary->name).find("lightmap0_secondary") != std::string::npos);
        REQUIRE(world.draw.reflectionProbeCount == 2u);
        CHECK(std::string(world.draw.reflectionProbes[1]->name).find("reflection_probe1") != std::string::npos);
        CHECK(world.draw.reflectionProbeOrigins[1].origin[0] == 450.0f);
        CHECK(world.lightGrid.lastSunPrimaryLightIndex == 1u);
        CHECK(world.lightGrid.entryCount == 1u);
        CHECK(world.materialMemoryCount == 3);
        CHECK(world.materialMemory[1].memory == 200);
        CHECK(std::string(world.outdoorImage->name) == "$outdoor_fixture");

        const auto* record = loaded->m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::WorldCompatibilityRecordName(BSP));
        REQUIRE(record);
        const auto compatibility = porting::iw3_iw4::ReadWorldCompatibility(std::string_view(record->Asset()->data.buffer, record->Asset()->len));
        REQUIRE(compatibility);
        CHECK(compatibility->m_iw3_reflection_probes);
        CHECK(compatibility->m_iw3_fog_blend);
        CHECK(compatibility->m_iw3_glow);
    }

    TEST_CASE("A static model with more than 16 surfaces in a level of detail is drawn as parts of at most 16 surfaces", "[porting][iw3][iw4][gfxworld]")
    {
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        auto& zone = *source;
        AddFixture(zone,
                   [&zone](IW3::GfxWorld& world, Fixture& fixture)
                   {
                       ModelSpec spec = STATIC_MODEL_SPEC;
                       spec.m_surfaces.clear();
                       for (auto i = 0u; i < 17u; i++)
                           spec.m_surfaces.emplace_back(SurfaceSpec{.m_material = i % 2u});
                       auto* tower = AddIW3Model(zone, "fixture_tower", spec, {fixture.m_dependencies[0], fixture.m_dependencies[2]}, nullptr, false);
                       fixture.m_dependencies.emplace_back(tower);
                       world.dpvs.smodelDrawInsts[1].model = static_cast<IW3::XModel*>(tower->m_ptr);
                   });
        const auto stock = CreateStock(false);

        Destination destination(GameId::IW4, "mp_fixture");
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
            const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto* asset = loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP);
        REQUIRE(asset);
        const auto& world = *asset->Asset();
        const auto& dpvs = world.dpvs;
        const auto* tower = loaded->m_pools.GetAsset<IW4::AssetXModel>("fixture_tower");
        REQUIRE(tower);
        REQUIRE(tower->Asset()->lodInfo[0].numsurfs == 17u);

        REQUIRE(dpvs.smodelCount == 3u);
        CHECK(dpvs.smodelVisDataCount * 32u >= dpvs.smodelCount);
        CHECK(std::string(dpvs.smodelDrawInsts[0].model->name) == TREE_MODEL);
        const auto* first = dpvs.smodelDrawInsts[1].model;
        const auto* second = dpvs.smodelDrawInsts[2].model;
        REQUIRE(first != tower->Asset());
        REQUIRE(second != tower->Asset());
        CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>(first->name));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>(second->name));
        CHECK(std::string(first->name) != std::string(second->name));
        REQUIRE(first->numLods == 1u);
        REQUIRE(second->numLods == 1u);
        REQUIRE(first->lodInfo[0].numsurfs == 16u);
        REQUIRE(second->lodInfo[0].numsurfs == 1u);
        CHECK(first->numsurfs == 16u);
        CHECK(second->numsurfs == 1u);
        CHECK(first->numCollSurfs == 0);
        CHECK(second->physCollmap == nullptr);
        for (auto i = 0u; i < 16u; i++)
            CHECK(first->materialHandles[i] == tower->Asset()->materialHandles[i]);
        CHECK(second->materialHandles[0] == tower->Asset()->materialHandles[16]);
        CHECK(first->lodInfo[0].modelSurfs->surfs[15].verts0[0].xyz.x == 240.0f);
        CHECK(second->lodInfo[0].modelSurfs->surfs[0].verts0[0].xyz.x == 256.0f);

        for (const auto part : {1u, 2u})
        {
            const auto& draw = dpvs.smodelDrawInsts[part];
            CHECK(draw.placement.origin[0] == 325.0f);
            CHECK(draw.placement.scale == 0.75f);
            CHECK(draw.cullDist == dpvs.smodelDrawInsts[1].cullDist);
            CHECK(draw.primaryLightIndex == 2);
            CHECK(dpvs.smodelInsts[part].lightingOrigin[0] == 325.0f);
            CHECK(draw.groundLighting.packed == 0xFF806040u);
        }

        const auto& tree = world.aabbTrees[1].aabbTree[0];
        REQUIRE(tree.smodelIndexCount == 2u);
        CHECK(tree.smodelIndexes[0] == 1u);
        CHECK(tree.smodelIndexes[1] == 2u);
        CHECK(world.aabbTrees[0].aabbTree[2].smodelIndexCount == 1u);
        CHECK(world.aabbTrees[0].aabbTree[2].smodelIndexes[0] == 0u);
        REQUIRE(world.shadowGeom[1].smodelCount == 3u);
        CHECK(world.shadowGeom[1].smodelIndex[0] == 0u);
        CHECK(world.shadowGeom[1].smodelIndex[1] == 1u);
        CHECK(world.shadowGeom[1].smodelIndex[2] == 2u);
    }

    TEST_CASE("IW3 GfxWorlds that IW4 cannot represent are refused before anything is registered", "[porting][iw3][iw4][gfxworld]")
    {
        SECTION("an index beyond its surface's vertices")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.indices[8] = 4;
                      })
                      .find("index 4 beyond its 4 vertices")
                  != std::string::npos);
        }
        SECTION("a sorted surface that isn't static")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.dpvs.sortedSurfIndex[2] = 6;
                      })
                      .find("isn't static")
                  != std::string::npos);
        }
        SECTION("a decal in the sorted surfaces without decals")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.dpvs.sortedSurfIndex[10] = 3;
                      })
                      .find("decal surface 3")
                  != std::string::npos);
        }
        SECTION("inverted bounds of a tree node with surfaces")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.cells[0].aabbTree[1].maxs[0] = -1.0f;
                      })
                      .find("inverted")
                  != std::string::npos);
        }
        SECTION("children outside their tree")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.cells[0].aabbTree[0].childrenOffset = 88;
                      })
                      .find("beyond the 3 nodes")
                  != std::string::npos);
        }
        SECTION("a children offset that is no node")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.cells[0].aabbTree[0].childrenOffset = 40;
                      })
                      .find("which is no later node")
                  != std::string::npos);
        }
        SECTION("cull groups")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.cullGroupCount = 1;
                      })
                      .find("cull groups")
                  != std::string::npos);
        }
        SECTION("a brush model over part of the static surfaces")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.models[1].startSurfIndex = 4;
                      })
                      .find("doesn't keep together")
                  != std::string::npos);
        }
        SECTION("a portal to no cell")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.cells[0].portals[0].cell = nullptr;
                      })
                      .find("leads to no cell")
                  != std::string::npos);
        }
        SECTION("a static model flag IW3 doesn't compile")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.dpvs.smodelDrawInsts[1].flags = 2;
                      })
                      .find("flags 0x2")
                  != std::string::npos);
        }
        SECTION("a primary light beyond the world's")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.dpvs.surfaces[5].primaryLightIndex = 3;
                      })
                      .find("primary light 3 of 3")
                  != std::string::npos);
        }
        SECTION("a lightmap beyond the world's")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.dpvs.surfaces[2].lightmapIndex = 1;
                      })
                      .find("lightmap 1 of 1")
                  != std::string::npos);
        }
        SECTION("a reflection probe beyond the world's")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.cells[1].reflectionProbes[0] = 2;
                      })
                      .find("reflection probe 2 of 2")
                  != std::string::npos);
        }
        SECTION("a sky start beyond the static surfaces")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.skyStartSurfs[0] = 6;
                      })
                      .find("sky start")
                  != std::string::npos);
        }
        SECTION("a sun other than primary light 1")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld& world, Fixture&)
                      {
                          world.sunPrimaryLightIndex = 2;
                      })
                      .find("sun is primary light 2")
                  != std::string::npos);
        }
        SECTION("a material missing from the recorded dependencies")
        {
            CHECK(PortRefusal(
                      [](IW3::GfxWorld&, Fixture& fixture)
                      {
                          fixture.m_dependencies.erase(fixture.m_dependencies.begin() + 1);
                      })
                      .find("not among the dependencies")
                  != std::string::npos);
        }
    }

    TEST_CASE("Original IW4 binds IW3 probes in their own role without a world record", "[porting][iw3][iw4][gfxworld][probe]")
    {
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source);
        const auto stock = CreateStock(false);
        Destination destination(GameId::IW4, "mp_fixture");
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, false));
            const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
            porter.Complete();
        }
        source.reset();
        const auto loaded = WriteAndLoad(destination);
        const auto& world = *loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP)->Asset();
        CHECK(world.draw.reflectionProbeCount == 2u);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::WorldCompatibilityRecordName(BSP)));
    }

    TEST_CASE("The conversion plan and the GfxWorld agree on every destination identity, probe roles included", "[porting][iw3][iw4][gfxworld][probe][plan]")
    {
        const auto capability = GENERATE(false, true);
        CAPTURE(capability);
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source);
        const auto stock = CreateStock(false);
        const porting::SourceScope scope(*source);
        const auto destinationStock = StockOf(*stock, capability);
        const auto plan = porting::ConversionPlan::Build(scope,
                                                         destinationStock,
                                                         {
                                                             {IW3::ASSET_TYPE_GFXWORLD, BSP, porting::PlanIdentity::MAP_OWNED}
        },
                                                         porting::PlanPolicy{.m_destination_game = GameId::IW4, .m_destination_rule_types = {IW3::ASSET_TYPE_TECHNIQUE_SET}});
        for (const auto& failure : plan.Failures())
            UNSCOPED_INFO(failure.m_message);
        REQUIRE(plan.Failures().empty());

        auto roles = 0;
        Destination destination(GameId::IW4, "mp_fixture");
        porting::AssetPorter porter(scope, destination.m_context, destinationStock);
        for (const auto& planned : plan.Assets())
        {
            if (!planned.m_source || planned.m_disposition != porting::PlanDisposition::CONVERT)
                continue;
            std::vector<std::string> names;
            for (const auto& identity : planned.m_identities)
            {
                roles += identity.m_kind == porting::IdentityKind::ROLE ? 1 : 0;
                names.insert(names.end(), identity.m_accepted_names.begin(), identity.m_accepted_names.end());
            }
            porter.ExpectDestinationNames(*planned.m_source, names);
        }
        porter.RequirePlannedSources();
        CHECK((roles > 0) == !capability);

        const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
        INFO((result ? std::string() : result.error()));
        REQUIRE(result);
        porter.Complete();
        source.reset();
        const auto loaded = WriteAndLoad(destination);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP));
    }

    IW3::clipMap_t* AddClipMap(Zone& zone, const Fixture& fixture)
    {
        auto& memory = zone.Memory();
        auto* cm = memory.Alloc<IW3::clipMap_t>();
        cm->name = memory.Dup(BSP);
        cm->numLeafs = 1;
        cm->leafs = memory.Alloc<IW3::cLeaf_t>(1);
        cm->leafs[0].maxs[0] = cm->leafs[0].maxs[1] = cm->leafs[0].maxs[2] = 64.0f;
        cm->numSubModels = 3;
        cm->cmodels = memory.Alloc<IW3::cmodel_t>(3);
        for (auto i = 0u; i < 3u; i++)
        {
            cm->cmodels[i].maxs[0] = cm->cmodels[i].maxs[1] = cm->cmodels[i].maxs[2] = 8.0f;
            cm->cmodels[i].radius = 14.0f;
            cm->cmodels[i].leaf = cm->leafs[0];
        }
        cm->numStaticModels = 2;
        cm->staticModelList = memory.Alloc<IW3::cStaticModel_s>(2);
        std::vector<XAssetInfoGeneric*> dependencies;
        for (auto i = 0u; i < 2u; i++)
        {
            auto& model = cm->staticModelList[i];
            model.xmodel = fixture.m_world->dpvs.smodelDrawInsts[1u - i].model;
            model.origin[0] = 50.0f * static_cast<float>(i);
            model.invScaledAxis[0][0] = model.invScaledAxis[1][1] = model.invScaledAxis[2][2] = 1.0f;
            model.absmin[0] = model.origin[0] - 8.0f;
            model.absmax[0] = model.origin[0] + 8.0f;
            model.absmax[1] = model.absmax[2] = 16.0f;
        }
        dependencies.emplace_back(fixture.m_dependencies[3]);
        dependencies.emplace_back(fixture.m_dependencies[4]);
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, BSP, cm, dependencies, {}, {});
        return cm;
    }

    TEST_CASE("The clip map and the GfxWorld give a static model one private name in either order", "[porting][iw3][iw4][gfxworld][clipmap][namespace]")
    {
        const auto gfxFirst = GENERATE(false, true);
        CAPTURE(gfxFirst);
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        const auto fixture = AddFixture(*source);
        AddClipMap(*source, fixture);
        const auto stock = CreateStock(true);

        Destination destination(GameId::IW4, "mp_fixture");
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
            const auto portWorld = [&porter]
            {
                const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
                INFO((result ? std::string() : result.error()));
                REQUIRE(result);
            };
            const auto portClipMap = [&porter]
            {
                const auto result = porter.Port<IW3::AssetClipMapPvs>(BSP);
                INFO((result ? std::string() : result.error()));
                REQUIRE(result);
            };
            if (gfxFirst)
            {
                portWorld();
                portClipMap();
            }
            else
            {
                portClipMap();
                portWorld();
            }
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& world = *loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP)->Asset();
        const auto& clipMap = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(BSP)->Asset();
        const std::string treeName = world.dpvs.smodelDrawInsts[0].model->name;
        INFO(treeName);
        CHECK(treeName != TREE_MODEL);
        CHECK(treeName.starts_with("porting_iw3_"));
        CHECK(std::string(clipMap.staticModelList[1].xmodel->name) == treeName);
        CHECK(world.dpvs.smodelDrawInsts[0].model == clipMap.staticModelList[1].xmodel);
        CHECK(std::string(world.dpvs.smodelDrawInsts[1].model->name) == ROCK_MODEL);
        CHECK(std::string(clipMap.staticModelList[0].xmodel->name) == ROCK_MODEL);
        auto trees = 0u;
        for (const auto* model : loaded->m_pools.PoolAssets<IW4::AssetXModel>())
        {
            CHECK(model->m_name != TREE_MODEL);
            trees += model->m_name == treeName ? 1u : 0u;
        }
        CHECK(trees == 1u);
    }

    void AddDynamicEntities(Zone& zone, Fixture& fixture, IW3::clipMap_t& cm, const unsigned worldCount)
    {
        auto& memory = zone.Memory();
        auto* preset = AddIW3PhysPreset(zone, "fixture_wood", 12.0f, "physics_wood");
        cm.dynEntCount[0] = 2;
        cm.dynEntDefList[0] = memory.Alloc<IW3::DynEntityDef>(2);
        cm.dynEntPoseList[0] = memory.Alloc<IW3::DynEntityPose>(2);
        cm.dynEntClientList[0] = memory.Alloc<IW3::DynEntityClient>(2);
        cm.dynEntCollList[0] = memory.Alloc<IW3::DynEntityColl>(2);
        for (auto i = 0u; i < 2u; i++)
        {
            auto& def = cm.dynEntDefList[0][i];
            def.type = IW3::DYNENT_TYPE_CLUTTER;
            def.pose.quat[3] = 1.0f;
            def.pose.origin[0] = 20.0f * static_cast<float>(i);
            def.xModel = cm.staticModelList[i].xmodel;
            def.physPreset = static_cast<IW3::PhysPreset*>(preset->m_ptr);
            def.contents = 0x1;
        }
        auto* clipAsset = zone.m_pools.GetAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, BSP);
        clipAsset->m_dependencies.emplace_back(preset);
        fixture.m_world->dpvsDyn.dynEntClientCount[0] = worldCount;
        fixture.m_world->dpvsDyn.dynEntClientWordCount[0] = (worldCount + 31u) / 32u;
    }

    TEST_CASE("The clip map and the GfxWorld agree on dynamic entities and their models in either order", "[porting][iw3][iw4][gfxworld][clipmap][dynent]")
    {
        const auto gfxFirst = GENERATE(false, true);
        CAPTURE(gfxFirst);
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        auto fixture = AddFixture(*source);
        auto* cm = AddClipMap(*source, fixture);
        AddDynamicEntities(*source, fixture, *cm, 2u);
        const auto stock = CreateStock(true);

        Destination destination(GameId::IW4, "mp_fixture");
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
            const auto port = [&porter](const bool world)
            {
                const auto result = world ? porter.Port<IW3::AssetGfxWorld>(BSP) : porter.Port<IW3::AssetClipMapPvs>(BSP);
                INFO((result ? std::string() : result.error()));
                REQUIRE(result);
            };
            port(gfxFirst);
            port(!gfxFirst);
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& world = *loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP)->Asset();
        const auto& clipMap = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(BSP)->Asset();
        REQUIRE(clipMap.dynEntCount[0] == 2u);
        CHECK(clipMap.dynEntCount[1] == 0u);
        CHECK(world.dpvsDyn.dynEntClientCount[0] == clipMap.dynEntCount[0]);
        CHECK(world.dpvsDyn.dynEntClientCount[1] == clipMap.dynEntCount[1]);
        CHECK(world.dpvsDyn.dynEntClientWordCount[0] == 1u);
        CHECK(world.sceneDynModel);
        CHECK(world.nonSunPrimaryLightForModelDynEnt);
        CHECK(world.primaryLightDynEntShadowVis[0]);
        CHECK(!world.sceneDynBrush);
        CHECK(world.dpvsDyn.dynEntCellBits[0]);
        for (auto i = 0u; i < 2u; i++)
        {
            CAPTURE(i);
            CHECK(clipMap.dynEntDefList[0][i].xModel == clipMap.staticModelList[i].xmodel);
            CHECK(std::ranges::any_of(std::span(world.dpvs.smodelDrawInsts, world.dpvs.smodelCount),
                                      [&clipMap, i](const IW4::GfxStaticModelDrawInst& inst)
                                      {
                                          return inst.model == clipMap.dynEntDefList[0][i].xModel;
                                      }));
        }
        const std::string treeName = clipMap.dynEntDefList[0][1].xModel->name;
        CHECK(treeName.starts_with("porting_iw3_"));
        CHECK(std::string(clipMap.dynEntDefList[0][0].xModel->name) == ROCK_MODEL);
    }

    TEST_CASE("A GfxWorld whose dynamic entity clients the clip map doesn't define is refused in either order",
              "[porting][iw3][iw4][gfxworld][clipmap][dynent]")
    {
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        auto fixture = AddFixture(*source);
        auto* cm = AddClipMap(*source, fixture);
        AddDynamicEntities(*source, fixture, *cm, 3u);
        const auto stock = CreateStock(true);
        Destination destination(GameId::IW4, "mp_fixture");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
        const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
        REQUIRE(!result);
        CHECK(result.error().contains("it keeps 3 dynamic entity clients in list 0 where its clip map defines 2"));
        CHECK(!destination.m_zone->IsValid());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP));
    }

    TEST_CASE("A static model an entity names keeps its public name and its refusal unless the converter rewrites the reference",
              "[porting][iw3][iw4][gfxworld][namespace]")
    {
        const auto named = GENERATE(std::string("\"model\" \"fixture_tree\""), std::string("\"script_model\" \"FIXTURE_TREE\""));
        const auto rewritten = named.starts_with("\"model\"");
        CAPTURE(named);
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source);
        auto& memory = source->Memory();
        auto* entities = memory.Alloc<IW3::MapEnts>();
        entities->name = memory.Dup(BSP);
        const auto text = std::format("{{\n\"classname\" \"worldspawn\"\n}}\n{{\n\"classname\" \"script_model\"\n{}\n}}\n", named);
        entities->entityString = memory.Dup(text.c_str());
        entities->numEntityChars = static_cast<int>(text.size() + 1u);
        source->m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, BSP, entities, {}, {}, {});
        const auto stock = CreateStock(true);

        Destination destination(GameId::IW4, "mp_fixture");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
        const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
        if (rewritten)
        {
            if (!result)
                FAIL(result.error());
            const auto& world = *static_cast<const IW4::GfxWorld*>((*result)->m_ptr);
            CHECK(std::string(world.dpvs.smodelDrawInsts[0].model->name).starts_with("porting_iw3_"));
            return;
        }
        REQUIRE(!result);
        CHECK(result.error().find("fixture_tree") != std::string::npos);
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP));
    }

    TEST_CASE("The planned surface order keeps ranges contiguous and the old order within a sort key", "[porting][iw3][iw4][gfxworld]")
    {
        using porting::iw3_iw4::SurfacePlacement;
        using porting::iw3_iw4::SurfaceRange;
        const std::vector<SurfacePlacement> placements{
            {SurfaceRange::LIT_TRANS,     9 },
            {SurfaceRange::LIT_OPAQUE,    1 },
            {SurfaceRange::EMISSIVE,      43},
            {SurfaceRange::LIT_TRANS,     6 },
            {SurfaceRange::LIT_OPAQUE,    0 },
            {SurfaceRange::SHADOW_CASTER, 34},
            {SurfaceRange::LIT_TRANS,     6 },
            {SurfaceRange::LIT_OPAQUE,    1 },
        };
        const auto order = porting::iw3_iw4::PlanSurfaceOrder(placements, 10);
        const std::vector<std::uint16_t> expected{4, 1, 7, 3, 6, 0, 5, 2, 8, 9};
        CHECK(order.m_old_of_new == expected);
        for (auto i = 0u; i < 10u; i++)
            CHECK(order.m_old_of_new[order.m_new_of_old[i]] == i);
        CHECK(order.m_ranges[0] == std::array<unsigned, 2>{0, 3});
        CHECK(order.m_ranges[1] == std::array<unsigned, 2>{3, 6});
        CHECK(order.m_ranges[2] == std::array<unsigned, 2>{6, 7});
        CHECK(order.m_ranges[3] == std::array<unsigned, 2>{7, 8});
    }

    TEST_CASE("IW3 cull distances become IW4's with no cull beyond 16 bits", "[porting][iw3][iw4][gfxworld]")
    {
        CHECK(porting::iw3_iw4::ConvertCullDistance(1000000.0f) == 0u);
        CHECK(porting::iw3_iw4::ConvertCullDistance(65535.0f) == 65535u);
        CHECK(porting::iw3_iw4::ConvertCullDistance(3600.0002f) == 3601u);
        CHECK(porting::iw3_iw4::ConvertCullDistance(750.0f) == 750u);
        CHECK(porting::iw3_iw4::CheckCullDistance(0.0f));
        CHECK(porting::iw3_iw4::CheckCullDistance(-1.0f));
        CHECK(!porting::iw3_iw4::CheckCullDistance(1.0f));
    }

    struct StockWorld
    {
        std::unique_ptr<Zone> m_vacant;
        std::vector<std::unique_ptr<Zone>> m_dependencies;
        std::vector<const Zone*> m_scope;
        std::vector<std::unique_ptr<Zone>> m_stock;
        std::vector<const Zone*> m_stock_zones;
        std::vector<const Zone*> m_namespace_zones;
        std::unique_ptr<SearchPaths> m_resources;
        std::unique_ptr<SearchPaths> m_destination_resources;
    };

    StockWorld LoadStockWorld(const std::vector<std::string>& techsetMaps = {"mp_underpass", "mp_brecourt"})
    {
        const auto source = std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "zone" / "english";
        const auto destination = std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "zone" / "english";
        StockWorld world;
        world.m_resources = stock_test::LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        world.m_destination_resources = stock_test::LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
        world.m_vacant = stock_test::LoadStockZone(source, "mp_vacant");
        world.m_scope.emplace_back(world.m_vacant.get());
        for (const auto& name : stock_test::DependencyZones("mp_vacant"))
            world.m_scope.emplace_back(world.m_dependencies.emplace_back(stock_test::LoadStockZone(source, name)).get());
        for (const auto& name : {"code_post_gfx_mp", "common_mp"})
            world.m_stock_zones.emplace_back(world.m_stock.emplace_back(stock_test::LoadStockZone(destination, name)).get());
        auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(world.m_stock_zones));
        REQUIRE(iw4x);
        world.m_stock_zones.emplace_back(world.m_stock.emplace_back(std::move(*iw4x)).get());
        world.m_namespace_zones = world.m_stock_zones;
        for (const auto& name : techsetMaps)
            world.m_stock_zones.emplace_back(world.m_stock.emplace_back(stock_test::LoadStockZone(destination, name)).get());
        world.m_stock_zones.emplace_back(world.m_stock.emplace_back(CreateStock(false)).get());
        return world;
    }

    TEST_CASE("IW3 lit, decal, alpha-tested, translucent, sky and water surfaces port into IW4's ranges", "[porting][iw3][iw4][gfxworld][stockzones]")
    {
        if (!std::getenv("OAT_IW3_PATH") || !std::getenv("OAT_IW4_PATH"))
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        const auto iw4x = GENERATE(true, false);
        CAPTURE(iw4x);

        const auto stock = LoadStockWorld();
        const std::array<std::string, STATIC_SURFACES> names{
            "wc/sky_chechnya", "wc/ch_asphalt01", "wc/ch_grass_02_decal", "wc/me_windowfence", "wc/day_water_mud", "wc/ch_cobweb01"};
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source,
                   [&stock, &names](IW3::GfxWorld& world, Fixture& fixture)
                   {
                       for (auto s = 0u; s < SURFACES; s++)
                       {
                           auto* asset = stock.m_vacant->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, names[s < STATIC_SURFACES ? s : 1u]);
                           REQUIRE(asset);
                           world.dpvs.surfaces[s].material = static_cast<IW3::Material*>(asset->m_ptr);
                           if (std::ranges::find(fixture.m_dependencies, asset) == fixture.m_dependencies.end())
                               fixture.m_dependencies.emplace_back(asset);
                       }
                       for (auto i = 0; i < world.materialMemoryCount; i++)
                           world.materialMemory[i].material = world.dpvs.surfaces[i].material;
                   });

        Destination destination(GameId::IW4, "mp_fixture");
        {
            auto destinationStock = porting::DestinationStock(stock.m_stock_zones, stock.m_destination_resources.get(), stock.m_namespace_zones);
            if (iw4x)
                destinationStock = destinationStock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());
            porting::AssetPorter porter(porting::SourceScope(*source, stock.m_scope, stock.m_resources.get()), destination.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& world = *loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP)->Asset();
        const auto& dpvs = world.dpvs;
        CHECK(dpvs.litOpaqueSurfsBegin == 0u);
        CHECK(dpvs.litOpaqueSurfsEnd == 2u);
        CHECK(dpvs.litTransSurfsBegin == 2u);
        CHECK(dpvs.litTransSurfsEnd == STATIC_SURFACES);
        CHECK(dpvs.shadowCasterSurfsBegin == STATIC_SURFACES);
        CHECK(dpvs.emissiveSurfsEnd == STATIC_SURFACES);
        const std::array<unsigned, STATIC_SURFACES> expectedVertices{4, 0, 12, 8, 16, 20};
        for (auto i = 0u; i < STATIC_SURFACES; i++)
        {
            CAPTURE(i);
            CHECK(dpvs.surfaces[i].tris.firstVertex == expectedVertices[i]);
            if (i > 0u && i != dpvs.litTransSurfsBegin)
                CHECK(dpvs.surfaces[i - 1u].material->info.sortKey <= dpvs.surfaces[i].material->info.sortKey);
        }
        CHECK(world.fogTypesAllowed == 1);
        REQUIRE(world.skyCount == 1);
        CHECK(std::string(dpvs.surfaces[dpvs.sortedSurfIndex[world.skies[0].skyStartSurfs[0]]].material->info.name).find("sky_chechnya") != std::string::npos);

        const auto& water = dpvs.surfaces[4];
        CHECK(std::string(water.material->info.name).find("day_water_mud") != std::string::npos);
        const auto* record = loaded->m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::WorldCompatibilityRecordName(BSP));
        if (iw4x)
        {
            CHECK(world.draw.reflectionProbeCount == 2u);
            CHECK(water.laf.fields.reflectionProbeIndex == 0);
            CHECK(record);
        }
        else
        {
            CHECK(world.draw.reflectionProbeCount == 3u);
            CHECK(water.laf.fields.reflectionProbeIndex == 2);
            CHECK(world.draw.reflectionProbeOrigins[2].origin[0] == world.draw.reflectionProbeOrigins[0].origin[0]);
            CHECK(world.draw.reflectionProbes[2] != world.draw.reflectionProbes[0]);
            CHECK(dpvs.surfaces[0].laf.fields.reflectionProbeIndex == 1);
            CHECK(!record);
        }
    }

    TEST_CASE("IW3 world shadow casters and shadow-only tools port into IW4's shadow caster range and godrays stay translucent",
              "[porting][iw3][iw4][gfxworld][shadowcaster][stockzones]")
    {
        if (!std::getenv("OAT_IW3_PATH") || !std::getenv("OAT_IW4_PATH"))
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadStockWorld({"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"});
        const auto broadcast = stock_test::LoadStockZone(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "zone" / "english", "mp_broadcast");
        auto scope = stock.m_scope;
        scope.emplace_back(broadcast.get());
        const std::array<std::string, STATIC_SURFACES> names{
            "wc/ch_asphalt01", "wc/shadowcaster", "wc/me_windowfence", "wc/caulk_shadow", "wc/ch_godray01", "wc/ch_cobweb01"};
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source,
                   [&stock, &broadcast, &names](IW3::GfxWorld& world, Fixture& fixture)
                   {
                       for (auto s = 0u; s < SURFACES; s++)
                       {
                           const auto& name = names[s < STATIC_SURFACES ? s : 0u];
                           auto* asset = stock.m_vacant->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, name);
                           if (!asset || asset->IsReference())
                               asset = broadcast->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, name);
                           REQUIRE(asset);
                           world.dpvs.surfaces[s].material = static_cast<IW3::Material*>(asset->m_ptr);
                           if (std::ranges::find(fixture.m_dependencies, asset) == fixture.m_dependencies.end())
                               fixture.m_dependencies.emplace_back(asset);
                       }
                       for (auto i = 0; i < world.materialMemoryCount; i++)
                           world.materialMemory[i].material = world.dpvs.surfaces[i].material;
                   });

        Destination destination(GameId::IW4, "mp_fixture");
        {
            const auto destinationStock = porting::DestinationStock(stock.m_stock_zones, stock.m_destination_resources.get(), stock.m_namespace_zones)
                                              .WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());
            porting::AssetPorter porter(porting::SourceScope(*source, scope, stock.m_resources.get()), destination.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
            porter.Complete();
        }
        source.reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& world = *loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP)->Asset();
        const auto& dpvs = world.dpvs;
        CHECK(dpvs.litOpaqueSurfsEnd == dpvs.litTransSurfsBegin);
        CHECK(dpvs.litTransSurfsEnd == dpvs.shadowCasterSurfsBegin);
        CHECK(dpvs.shadowCasterSurfsEnd == dpvs.emissiveSurfsBegin);
        CHECK(dpvs.emissiveSurfsEnd == STATIC_SURFACES);
        std::map<std::string, std::string> ranges;
        for (auto i = 0u; i < STATIC_SURFACES; i++)
        {
            const std::string name = dpvs.surfaces[i].material->info.name;
            const auto range = i < dpvs.litOpaqueSurfsEnd      ? "opaque"
                               : i < dpvs.litTransSurfsEnd     ? "translucent"
                               : i < dpvs.shadowCasterSurfsEnd ? "shadow"
                                                               : "emissive";
            ranges[name.substr(name.find("wc/"))] = range;
        }
        CHECK(ranges["wc/ch_asphalt01"] == "opaque");
        CHECK(ranges["wc/shadowcaster"] == "shadow");
        CHECK(ranges["wc/caulk_shadow"] == "shadow");
        CHECK(ranges["wc/ch_godray01"] == "translucent");
        CHECK(ranges.size() == STATIC_SURFACES);
    }

    TEST_CASE("A world takes the fog type every technique set of the zone suits", "[porting][iw3][iw4][gfxworld][fog][stockzones]")
    {
        if (!std::getenv("OAT_IW3_PATH") || !std::getenv("OAT_IW4_PATH"))
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadStockWorld({"mp_boneyard"});
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source,
                   [&stock](IW3::GfxWorld& world, Fixture& fixture)
                   {
                       auto* asset = stock.m_vacant->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, "wc/ch_asphalt01");
                       REQUIRE(asset);
                       for (auto s = 0u; s < SURFACES; s++)
                           world.dpvs.surfaces[s].material = static_cast<IW3::Material*>(asset->m_ptr);
                       for (auto i = 0; i < world.materialMemoryCount; i++)
                           world.materialMemory[i].material = static_cast<IW3::Material*>(asset->m_ptr);
                       world.skySurfCount = 0;
                       fixture.m_dependencies.emplace_back(asset);
                   });

        Destination destination(GameId::IW4, "mp_fixture");
        {
            const auto destinationStock = porting::DestinationStock(stock.m_stock_zones, stock.m_destination_resources.get(), stock.m_namespace_zones)
                                              .WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());
            porting::AssetPorter porter(porting::SourceScope(*source, stock.m_scope, stock.m_resources.get()), destination.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
            porter.Complete();
        }
        source.reset();
        const auto loaded = WriteAndLoad(destination);
        const auto& world = *loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP)->Asset();
        CHECK(world.fogTypesAllowed == 2);
        CHECK(world.skyCount == 1);
        CHECK(world.skies[0].skySurfCount == 0);
    }

    TEST_CASE("A surface whose material samples a lightmap it doesn't have is refused", "[porting][iw3][iw4][gfxworld][stockzones]")
    {
        if (!std::getenv("OAT_IW3_PATH") || !std::getenv("OAT_IW4_PATH"))
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadStockWorld();
        auto source = CreateSourceZone(GameId::IW3, "GfxWorldSource");
        AddFixture(*source,
                   [&stock](IW3::GfxWorld& world, Fixture& fixture)
                   {
                       auto* asset = stock.m_vacant->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, "wc/ch_asphalt01");
                       REQUIRE(asset);
                       for (auto s = 0u; s < SURFACES; s++)
                           world.dpvs.surfaces[s].material = static_cast<IW3::Material*>(asset->m_ptr);
                       for (auto i = 0; i < world.materialMemoryCount; i++)
                           world.materialMemory[i].material = static_cast<IW3::Material*>(asset->m_ptr);
                       world.skySurfCount = 0;
                       world.dpvs.surfaces[3].lightmapIndex = 31;
                       fixture.m_dependencies.emplace_back(asset);
                   });

        Destination destination(GameId::IW4, "mp_fixture");
        const auto destinationStock = porting::DestinationStock(stock.m_stock_zones, stock.m_destination_resources.get(), stock.m_namespace_zones)
                                          .WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());
        porting::AssetPorter porter(porting::SourceScope(*source, stock.m_scope, stock.m_resources.get()), destination.m_context, destinationStock);
        const auto result = porter.Port<IW3::AssetGfxWorld>(BSP);
        REQUIRE(!result);
        CHECK(result.error().find(R"(its surface 3 samples a lightmap through "wc/ch_asphalt01" but names lightmap 31 of 1)") != std::string::npos);
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetGfxWorld>(BSP));
    }

    constexpr auto WORLD_ENTITIES = R"({
"classname" "worldspawn"
}
{
"classname" "script_brushmodel"
"model" "*1"
"targetname" "fixture_door"
}
)";

    void AddRawFile(Zone& zone, const std::string& name, const std::string& text)
    {
        auto& memory = zone.Memory();
        auto* file = memory.Alloc<IW3::RawFile>();
        file->name = memory.Dup(name.c_str());
        file->len = static_cast<int>(text.size());
        file->buffer = memory.Dup(text.c_str());
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
    }

    void AddWholeWorld(Zone& zone, const Fixture& fixture)
    {
        auto& memory = zone.Memory();
        auto* mapEnts = memory.Alloc<IW3::MapEnts>();
        mapEnts->name = memory.Dup(BSP);
        mapEnts->entityString = memory.Dup(WORLD_ENTITIES);
        mapEnts->numEntityChars = static_cast<int>(std::strlen(WORLD_ENTITIES) + 1u);
        auto* mapEntsInfo = zone.m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, BSP, mapEnts, {}, {}, {});

        auto* cm = AddClipMap(zone, fixture);
        cm->mapEnts = mapEnts;
        for (auto i = 0u; i < 2u; i++)
        {
            const auto& origin = fixture.m_world->dpvs.smodelDrawInsts[1u - i].placement.origin;
            auto& model = cm->staticModelList[i];
            for (auto axis = 0u; axis < 3u; axis++)
            {
                model.absmin[axis] += origin[axis] - model.origin[axis];
                model.absmax[axis] += origin[axis] - model.origin[axis];
                model.origin[axis] = origin[axis];
            }
        }
        auto* clipMapInfo = zone.m_pools.GetAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, BSP);
        clipMapInfo->m_dependencies.emplace_back(mapEntsInfo);

        auto* comWorld = memory.Alloc<IW3::ComWorld>();
        comWorld->name = memory.Dup(BSP);
        comWorld->isInUse = 1;
        comWorld->primaryLightCount = PRIMARY_LIGHTS;
        comWorld->primaryLights = memory.Alloc<IW3::ComPrimaryLight>(PRIMARY_LIGHTS);
        comWorld->primaryLights[1].type = 1;
        comWorld->primaryLights[1].color[0] = comWorld->primaryLights[1].color[1] = comWorld->primaryLights[1].color[2] = 1.0f;
        comWorld->primaryLights[1].dir[2] = -1.0f;
        auto& omni = comWorld->primaryLights[2];
        omni.type = 3;
        omni.color[0] = omni.color[1] = omni.color[2] = 0.5f;
        omni.dir[2] = -1.0f;
        omni.canUseShadowMap = 1;
        omni.radius = 256.0f;
        omni.cosHalfFovOuter = 0.5f;
        omni.cosHalfFovInner = 0.866025f;
        omni.cosHalfFovExpanded = 0.5f;
        omni.rotationLimit = 1.0f;
        omni.defName = memory.Dup("fixture_light_def");
        auto* falloff = AddIW3Image(
            zone, "fixture_falloff", ImageSpec{.m_format = oat::D3DFMT_L8, .m_width = 32, .m_height = 1, .m_mip_maps = false, .m_semantic = 1, .m_seed = 8});
        AddIW3LightDef(zone, "fixture_light_def", falloff, 35);
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_COMWORLD, BSP, comWorld, {}, {}, {});

        auto* gameWorld = memory.Alloc<IW3::GameWorldMp>();
        gameWorld->name = memory.Dup(BSP);
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_GAMEWORLD_MP, BSP, gameWorld, {}, {}, {});

        AddRawFile(zone, "maps/mp/mp_fixture.gsc", "main()\n{\n}\n");
        AddRawFile(zone, "mp_fixture", "");

        using Game = fx_test::FxGame<IW3::FxEffectDef>;
        auto elem = fx_test::MakeElem<IW3::FxEffectDef>(zone, Game::OMNI, 1);
        fx_test::AddEffect<IW3::FxEffectDef>(zone, "fx/fixture_impact", {}, {elem});
        auto* effect = zone.m_pools.GetAsset(IW3::ASSET_TYPE_FX, "fx/fixture_impact");
        auto* table = memory.Alloc<IW3::FxImpactTable>();
        table->name = memory.Dup("");
        table->table = memory.Alloc<IW3::FxImpactEntry>(12u);
        table->table[0].nonflesh[1] = static_cast<IW3::FxEffectDef*>(effect->m_ptr);
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_IMPACT_FX, "", table, {effect}, {}, {});
    }

    void AddStockImpactTable(Zone& zone)
    {
        using Game = fx_test::FxGame<IW4::FxEffectDef>;
        auto elem = fx_test::MakeElem<IW4::FxEffectDef>(zone, Game::OMNI, 9);
        fx_test::AddEffect<IW4::FxEffectDef>(zone, "fx/stock_impact", {}, {elem});
        fx_test::AddStockImpactEffects(zone);
        auto* effect = zone.m_pools.GetAsset(IW4::ASSET_TYPE_FX, "fx/stock_impact");
        auto& memory = zone.Memory();
        auto* table = memory.Alloc<IW4::FxImpactTable>();
        table->name = memory.Dup("");
        table->table = memory.Alloc<IW4::FxImpactEntry>(15u);
        table->table[0].nonflesh[1] = static_cast<IW4::FxEffectDef*>(effect->m_ptr);
        zone.m_pools.AddAsset(IW4::ASSET_TYPE_IMPACT_FX, "", table, {effect}, {}, {});
    }

    TEST_CASE("A whole IW3 map fastfile converts as one IW4 map zone with its world, impact table and marker",
              "[porting][iw3][iw4][fastfile][gfxworld][world][impactfx]")
    {
        auto source = CreateSourceZone(GameId::IW3, "mp_fixture");
        const auto fixture = AddFixture(*source);
        AddWholeWorld(*source, fixture);
        const auto entryCount = std::ranges::distance(source->m_pools.begin(), source->m_pools.end());
        const auto stock = CreateStock(false);
        AddIW4CarePackageModel(*stock);
        AddStockImpactTable(*stock);

        Destination destination(GameId::IW4, "mp_iw3_fixture", true);
        porting::ConversionResult result;
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, StockOf(*stock, true));
            porting::iw3_iw4::FastfileRequest request;
            request.m_source_map = "mp_fixture";
            request.m_destination_map = "mp_iw3_fixture";
            result = porting::iw3_iw4::ConvertFastfile(porter, *destination.m_zone, request);
        }
        std::string diagnostics;
        for (const auto& diagnostic : result.m_preflight)
            diagnostics += std::format("preflight [{}] {}\n", porting::FailureKindName(diagnostic.m_kind), diagnostic.m_message);
        for (const auto& diagnostic : result.m_diagnostics)
            diagnostics += std::format("[{}] {}\n", porting::FailureKindName(diagnostic.m_kind), diagnostic.m_message);
        INFO(diagnostics);
        REQUIRE(result.m_success);

        CHECK(static_cast<std::ptrdiff_t>(result.m_entries.size()) == entryCount);
        for (const auto& entry : result.m_entries)
        {
            INFO(std::format("{} \"{}\": {} {}", entry.m_type, entry.m_name, porting::EntryOutcomeName(entry.m_outcome), entry.m_detail));
            CHECK(entry.m_outcome != porting::EntryOutcome::NOT_ATTEMPTED);
            CHECK(entry.m_outcome != porting::EntryOutcome::UNSUPPORTED);
            CHECK(entry.m_outcome != porting::EntryOutcome::FAILED);
        }
        const auto worldEntries = std::ranges::count_if(result.m_entries,
                                                        [](const porting::EntryAccount& entry)
                                                        {
                                                            return entry.m_outcome == porting::EntryOutcome::WORLD;
                                                        });
        CHECK(worldEntries == 6);
        CHECK(std::ranges::any_of(result.m_capabilities,
                                  [](const porting::CapabilityRecord& record)
                                  {
                                      return record.m_capability == porting::RuntimeCapability::IW4X_IW3_REFLECTION_PROBES && record.m_world
                                             && record.m_side == porting::RuntimeSide::RENDERER;
                                  }));
        CHECK(std::ranges::any_of(result.m_capabilities,
                                  [](const porting::CapabilityRecord& record)
                                  {
                                      return record.m_capability == porting::RuntimeCapability::IW4X_IW3_GAMMA_BLEND && record.m_world
                                             && record.m_side == porting::RuntimeSide::RENDERER;
                                  }));

        source.reset();
        const auto loaded = WriteAndLoad(destination);
        CHECK(porting::iw3_iw4::ValidateWorld(*loaded, "mp_iw3_fixture").empty());
        {
            const auto* record = loaded->m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::WorldCompatibilityRecordName("maps/mp/mp_iw3_fixture.d3dbsp"));
            REQUIRE(record);
            const auto compatibility = porting::iw3_iw4::ReadWorldCompatibility(std::string_view(record->Asset()->data.buffer, record->Asset()->len));
            REQUIRE(compatibility);
            CHECK(compatibility->m_iw3_fog_blend);
            CHECK(compatibility->m_iw3_glow);
            std::set<std::string> blended;
            for (const auto* material : loaded->m_pools.PoolAssets<IW4::AssetMaterial>())
            {
                for (auto i = 0u; i < material->Asset()->stateBitsCount; i++)
                {
                    const auto& bits = material->Asset()->stateBitsTable[i].loadBits.structured;
                    if (bits.blendOpRgb != 0u && bits.gammaWrite != 0u)
                        blended.emplace(material->m_name);
                }
            }
            CHECK(std::set<std::string>(compatibility->m_iw3_gamma_blend_materials.begin(), compatibility->m_iw3_gamma_blend_materials.end()) == blended);
        }
        const auto* table = loaded->m_pools.GetAsset<IW4::AssetImpactFx>("");
        REQUIRE(table);
        const auto* effect = table->Asset()->table[0].nonflesh[1];
        REQUIRE(effect);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>(effect->name));
        const auto* marker = loaded->m_pools.GetAsset<IW4::AssetRawFile>("mp_iw3_fixture");
        REQUIRE(marker);
        CHECK(marker->Asset()->len == 0);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetRawFile>("mp_fixture") == nullptr);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetClipMapMp>("maps/mp/mp_iw3_fixture.d3dbsp"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetRawFile>("maps/mp/mp_iw3_fixture.gsc"));
        for (const auto* asset : loaded->m_pools)
        {
            for (const auto* dependency : asset->m_dependencies)
                CHECK(loaded->m_pools.GetAssetOrAssetReference(dependency->m_type, dependency->m_name) == dependency);
        }
    }
} // namespace
