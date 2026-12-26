#include "Game/IW3/IW3.h"
#include "Game/IW3/XModel/XModelBaseMatIW3.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/XModel/XModelBaseMatIW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "XModelTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace image_test;
using namespace material_test;
using namespace xmodel_test;

namespace
{
    const ModelSpec MULTI_LOD_SPEC{
        .m_bone_count = 4,
        .m_root_bone_count = 1,
        .m_surfaces =
            {
                         SurfaceSpec{.m_lod = 0, .m_material = 0, .m_bone = 0},
                         SurfaceSpec{.m_lod = 0, .m_material = 1, .m_skinned = true, .m_bone = 1, .m_second_bone = 2},
                         SurfaceSpec{.m_lod = 1, .m_material = 0, .m_bone = 3, .m_tree = false},
                         },
        .m_lod_count = 2,
        .m_coll_lod = 1,
        .m_flags = 1,
    };

    const ModelSpec MINIMAL_SPEC{
        .m_bone_count = 1,
        .m_root_bone_count = 1,
        .m_surfaces = {SurfaceSpec{}},
        .m_lod_count = 1,
        .m_coll_lod = -1,
        .m_coll_surfs = 0,
    };

    std::vector<XAssetInfoGeneric*> AddIW3Materials(Zone& zone, const unsigned count)
    {
        auto* techset = AddIW3Techset2d(zone);
        auto* image = AddIW3Image(zone, "model_col", ImageSpec{});
        std::vector<XAssetInfoGeneric*> materials;
        for (auto i = 0u; i < count; i++)
            materials.emplace_back(AddIW3Material2d(zone, std::format("model_mtl{}", i), image, techset));
        return materials;
    }

    std::vector<XAssetInfoGeneric*> AddIW4Materials(Zone& zone, const unsigned count)
    {
        auto* techset = AddIW4Techset2d(zone);
        auto* image = AddIW4Image(zone, "model_col", ImageSpec{});
        std::vector<XAssetInfoGeneric*> materials;
        for (auto i = 0u; i < count; i++)
            materials.emplace_back(AddIW4Material2d(zone, std::format("model_mtl{}", i), image, techset));
        return materials;
    }

    template<typename Vec_t> void CheckVec(const Vec_t& actual, const float x, const float y, const float z)
    {
        CHECK(actual.x == x);
        CHECK(actual.y == y);
        CHECK(actual.z == z);
    }

    void CheckVec(const float (&actual)[3], const float x, const float y, const float z)
    {
        CHECK(actual[0] == x);
        CHECK(actual[1] == y);
        CHECK(actual[2] == z);
    }

    void CheckIW4Model(const Zone& zone, const IW4::XModel& model, const Zone& expectedZone, const IW3::XModel& expected)
    {
        CheckSameSkeleton(zone, model, expectedZone, expected);
        CHECK(model.scale == 1.0f);
        CHECK(model.numsurfs == expected.numsurfs);
        CHECK(model.numLods == expected.numLods);
        CHECK(model.collLod == expected.collLod);
        CHECK(model.flags == expected.flags);
        CHECK(model.memUsage == expected.memUsage);
        CHECK(model.contents == expected.contents);
        CHECK(model.radius == expected.radius);
        CHECK(model.maxLoadedLod == 0);
        CheckVec(model.bounds.midPoint, 3.0f, 4.0f, 0.25f);
        CheckVec(model.bounds.halfSize, 4.0f, 6.0f, 3.25f);

        for (auto i = 0u; i < model.numBones; i++)
        {
            CheckVec(model.boneInfo[i].bounds.midPoint, 1.0f, 0.5f, static_cast<float>(i) + 1.0f);
            CheckVec(model.boneInfo[i].bounds.halfSize, 2.0f, 1.0f, 1.0f);
            CHECK(model.boneInfo[i].radiusSquared == 6.0f);
        }

        for (auto lod = 0u; lod < 4u; lod++)
        {
            const auto& info = model.lodInfo[lod];
            const auto& expectedInfo = expected.lodInfo[lod];
            CHECK(info.dist == expectedInfo.dist);
            CHECK(info.numsurfs == expectedInfo.numsurfs);
            CHECK(info.surfIndex == expectedInfo.surfIndex);
            CHECK(info.lod == expectedInfo.lod);
            for (const auto bits : info.partBits)
                CHECK(bits == 0);

            if (lod >= model.numLods)
            {
                CHECK(!info.modelSurfs);
                continue;
            }

            REQUIRE(info.modelSurfs);
            CHECK(std::string(info.modelSurfs->name) == std::format("{}_lod{}", model.name, lod));
            REQUIRE(info.modelSurfs->numsurfs == info.numsurfs);
            for (auto word = 0u; word < 6u; word++)
                CHECK(info.modelSurfs->partBits[word] == (word < 4u ? expectedInfo.partBits[word] : 0));

            for (auto i = 0u; i < info.numsurfs; i++)
            {
                const auto index = info.surfIndex + i;
                CAPTURE(index);
                CheckSameSurface(info.modelSurfs->surfs[i], expected.surfs[index]);
                REQUIRE(model.materialHandles[index]);
                CHECK(std::string(model.materialHandles[index]->info.name) == expected.materialHandles[index]->info.name);
            }
        }

        REQUIRE(model.numCollSurfs == expected.numCollSurfs);
        for (auto i = 0; i < model.numCollSurfs; i++)
        {
            const auto& surf = model.collSurfs[i];
            REQUIRE(surf.numCollTris == 1);
            CHECK(std::memcmp(surf.collTris, expected.collSurfs[i].collTris, sizeof(*surf.collTris)) == 0);
            CheckVec(surf.bounds.midPoint, 0.0f, 0.0f, 0.5f);
            CheckVec(surf.bounds.halfSize, 4.0f, 0.0f, 0.5f);
            CHECK(surf.boneIdx == expected.collSurfs[i].boneIdx);
            CHECK(surf.contents == expected.collSurfs[i].contents);
            CHECK(surf.surfFlags == expected.collSurfs[i].surfFlags);
        }
    }

    void CheckIW4Collmap(const IW4::PhysCollmap& collmap, const std::string& name)
    {
        CHECK(std::string(collmap.name) == name);
        REQUIRE(collmap.count == 3u);
        CHECK(collmap.mass.centerOfMass[2] == 1.25f);
        CHECK(collmap.mass.momentsOfInertia[0] == 10.0f);
        CHECK(collmap.mass.productsOfInertia[1] == -0.5f);
        CheckVec(collmap.bounds.midPoint, 2.0f, 0.0f, 5.5f);
        CheckVec(collmap.bounds.halfSize, 4.0f, 3.0f, 6.5f);

        const auto& box = collmap.geoms[0];
        CHECK(box.type == 1);
        CHECK(!box.brushWrapper);
        CheckVec(box.bounds.midPoint, 2.0f, 0.0f, 0.0f);
        CheckVec(box.bounds.halfSize, 4.0f, 3.0f, 1.0f);

        const auto& cylinder = collmap.geoms[1];
        CHECK(cylinder.type == 5);
        CHECK(cylinder.orientation[0][2] == 1.0f);
        CHECK(cylinder.orientation[2][0] == -1.0f);
        CheckVec(cylinder.bounds.midPoint, 0.0f, 0.0f, 6.0f);
        CheckVec(cylinder.bounds.halfSize, 2.0f, 2.0f, 5.0f);

        const auto& brushGeom = collmap.geoms[2];
        CHECK(brushGeom.type == 0);
        REQUIRE(brushGeom.brushWrapper);
        const auto& brush = *brushGeom.brushWrapper;
        CheckVec(brush.bounds.midPoint, 0.0f, 0.0f, 6.0f);
        CheckVec(brush.bounds.halfSize, 1.0f, 1.0f, 6.0f);
        REQUIRE(brush.brush.numsides == 1u);
        CHECK(brush.brush.glassPieceIndex == 0u);
        CHECK(brush.brush.sides[0].plane == &brush.planes[0]);
        CHECK(brush.planes[0].normal[0] == 0.6f);
        CHECK(brush.planes[0].normal[2] == 0.8f);
        CHECK(brush.planes[0].dist == 4.0f);
        CHECK(brush.planes[0].type == 3);
        CHECK(brush.brush.sides[0].firstAdjacentSideOffset == 6);
        CHECK(brush.brush.sides[0].edgeCount == 3);
        CHECK(brush.brush.firstAdjacentSideOffsets[0][1] == 2u);
        CHECK(brush.brush.edgeCount[1][0] == 4u);
        REQUIRE(brush.totalEdgeCount == 9);
        for (auto i = 0; i < 9; i++)
            CHECK(brush.brush.baseAdjacentSide[i] == static_cast<IW4::cbrushedge_t>(i + 1));
    }

    void CheckIW3Model(const Zone& zone, const IW3::XModel& model, const Zone& expectedZone, const IW4::XModel& expected)
    {
        CheckSameSkeleton(zone, model, expectedZone, expected);
        const auto nonRoot = static_cast<size_t>(model.numBones - model.numRootBones);
        for (auto i = 0uz; i < nonRoot; i++)
            CHECK(model.trans[nonRoot * 3u + i] == 0.0f);

        CHECK(model.numsurfs == expected.numsurfs);
        CHECK(model.numLods == expected.numLods);
        CHECK(model.collLod == expected.collLod);
        CHECK(model.flags == expected.flags);
        CHECK(model.memUsage == expected.memUsage);
        CHECK(model.contents == expected.contents);
        CHECK(model.radius == expected.radius);
        CHECK(!model.bad);
        CheckVec(model.mins, -1.0f, -2.0f, -3.0f);
        CheckVec(model.maxs, 7.0f, 10.0f, 3.5f);

        for (auto i = 0u; i < model.numBones; i++)
        {
            CheckVec(model.boneInfo[i].bounds[0], -1.0f, -0.5f, static_cast<float>(i));
            CheckVec(model.boneInfo[i].bounds[1], 3.0f, 1.5f, static_cast<float>(i) + 2.0f);
            CheckVec(model.boneInfo[i].offset, 1.0f, 0.5f, static_cast<float>(i) + 1.0f);
            CHECK(model.boneInfo[i].radiusSquared == 6.0f);
        }

        for (auto lod = 0u; lod < 4u; lod++)
        {
            const auto& info = model.lodInfo[lod];
            const auto& expectedInfo = expected.lodInfo[lod];
            CHECK(info.dist == expectedInfo.dist);
            CHECK(info.numsurfs == expectedInfo.numsurfs);
            CHECK(info.surfIndex == expectedInfo.surfIndex);
            CHECK(info.lod == expectedInfo.lod);

            int partBits[4]{};
            for (auto i = 0u; i < info.numsurfs; i++)
            {
                const auto index = info.surfIndex + i;
                CAPTURE(index);
                const auto& surface = model.surfs[index];
                const auto& expectedSurface = expectedInfo.modelSurfs->surfs[i];
                CheckSameSurface(surface, expectedSurface);
                for (auto list = 0u; list < surface.vertListCount; list++)
                {
                    REQUIRE(surface.vertList[list].collisionTree);
                    CHECK(surface.vertList[list].collisionTree->nodeCount > 0u);
                    CHECK(surface.vertList[list].collisionTree->leafCount > 0u);
                }

                for (auto word = 0u; word < 4u; word++)
                    partBits[word] |= surface.partBits[word];

                REQUIRE(model.materialHandles[index]);
                CHECK(std::string(model.materialHandles[index]->info.name) == expected.materialHandles[index]->info.name);
            }

            CHECK(std::memcmp(info.partBits, partBits, sizeof(partBits)) == 0);
        }

        REQUIRE(model.numCollSurfs == expected.numCollSurfs);
        for (auto i = 0; i < model.numCollSurfs; i++)
        {
            const auto& surf = model.collSurfs[i];
            CheckVec(surf.mins, -4.0f, 0.0f, 0.0f);
            CheckVec(surf.maxs, 4.0f, 0.0f, 1.0f);
            CHECK(surf.boneIdx == 0);
            CHECK(std::memcmp(surf.collTris, expected.collSurfs[i].collTris, sizeof(*surf.collTris)) == 0);
        }
    }

    void CheckIW3PhysGeoms(const IW3::PhysGeomList& list)
    {
        REQUIRE(list.count == 3u);
        CHECK(list.mass.centerOfMass[0] == 0.5f);
        CHECK(list.mass.momentsOfInertia[2] == 3.0f);

        const auto& box = list.geoms[0];
        CHECK(box.type == 1);
        CheckVec(box.offset, -1.0f, 0.0f, 0.0f);
        CheckVec(box.halfLengths, 2.0f, 3.0f, 4.0f);

        const auto& cylinder = list.geoms[1];
        CHECK(cylinder.type == 4);
        CheckVec(cylinder.offset, 0.0f, 0.0f, 6.0f);
        CheckVec(cylinder.halfLengths, 6.0f, 1.5f, 0.0f);

        const auto& brushGeom = list.geoms[2];
        CHECK(brushGeom.type == 0);
        REQUIRE(brushGeom.brush);
        const auto& brush = *brushGeom.brush;
        CheckVec(brush.mins, -1.0f, -1.0f, 0.0f);
        CheckVec(brush.maxs, 1.0f, 1.0f, 4.0f);
        CHECK(brush.contents == 0);
        REQUIRE(brush.numsides == 2u);
        CHECK(brush.sides[0].plane == &brush.planes[0]);
        CHECK(brush.sides[1].plane == &brush.planes[1]);
        CHECK(brush.planes[0].normal[1] == -1.0f);
        CHECK(brush.planes[0].type == 1);
        CHECK(brush.planes[1].normal[0] == 1.0f);
        CHECK(brush.sides[0].firstAdjacentSideOffset == 4);
        CHECK(brush.sides[1].edgeCount == 4);
        CHECK(brush.firstAdjacentSideOffsets[1][2] == 7);
        CHECK(brush.edgeCount[0][0] == 3);
        REQUIRE(brush.totalEdgeCount == 6);
        for (auto i = 0; i < 6; i++)
            CHECK(brush.baseAdjacentSide[i] == static_cast<IW3::cbrushedge_t>(10 - i));
    }

    TEST_CASE("IW3 models port to IW4 with their surfaces, skeleton and a generated phys collmap", "[porting][iw3][iw4][xmodel]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "XModelStockIW4");
        AddIW4Techset2d(*stock);

        Destination destination(GameId::IW4, "XModelIW4");
        destination.m_zone->m_script_strings.AddOrGetScriptString("");
        destination.m_zone->m_script_strings.AddOrGetScriptString("prepopulated");
        destination.m_zone->m_script_strings.AddOrGetScriptString(BoneName(2));
        {
            auto source = CreateSourceZone(GameId::IW3, "XModelIW3Source");
            const auto materials = AddIW3Materials(*source, 2);
            auto* preset = AddIW3PhysPreset(*source, "wood", 10.0f, "wood");
            AddIW3Model(*source, "crate", MULTI_LOD_SPEC, materials, preset, true);
            AddIW3Model(*source, "pebble", MINIMAL_SPEC, materials, nullptr, false);

            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto crate = porter.Port<IW3::AssetXModel>("crate");
            if (!crate)
                FAIL(crate.error());
            const auto pebble = porter.Port<IW3::AssetXModel>("pebble");
            if (!pebble)
                FAIL(pebble.error());

            const auto again = porter.Port<IW3::AssetXModel>("crate");
            REQUIRE(again);
            CHECK(*again == *crate);
            porter.Complete();

            const auto* collmap = destination.m_zone->m_pools.GetAsset<IW4::AssetPhysCollMap>("crate");
            REQUIRE(collmap);
            CHECK(static_cast<IW4::XModel*>((*crate)->m_ptr)->physCollmap == collmap->Asset());
            CHECK(std::ranges::find((*crate)->m_dependencies, collmap) != (*crate)->m_dependencies.end());
            CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetPhysCollMap>("pebble"));
        }

        const auto loadedZone = WriteAndLoad(destination);
        stock.reset();

        auto expected = CreateSourceZone(GameId::IW3, "XModelIW3Expected");
        const auto expectedMaterials = AddIW3Materials(*expected, 2);
        const auto* expectedCrate = AddIW3Model(*expected, "crate", MULTI_LOD_SPEC, expectedMaterials, nullptr, true);
        const auto* expectedPebble = AddIW3Model(*expected, "pebble", MINIMAL_SPEC, expectedMaterials, nullptr, false);

        const auto* crate = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("crate");
        const auto* pebble = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("pebble");
        const auto* collmap = loadedZone->m_pools.GetAsset<IW4::AssetPhysCollMap>("crate");
        REQUIRE(crate);
        REQUIRE(pebble);
        REQUIRE(collmap);

        CheckIW4Model(*loadedZone, *crate->Asset(), *expected, *static_cast<const IW3::XModel*>(expectedCrate->m_ptr));
        CheckIW4Model(*loadedZone, *pebble->Asset(), *expected, *static_cast<const IW3::XModel*>(expectedPebble->m_ptr));
        CHECK(crate->Asset()->physCollmap == collmap->Asset());
        CheckIW4Collmap(*collmap->Asset(), "crate");
        REQUIRE(crate->Asset()->physPreset);
        CHECK(std::string(crate->Asset()->physPreset->name) == "wood");
        CHECK(!pebble->Asset()->physPreset);
        CHECK(!pebble->Asset()->physCollmap);
        CHECK(crate->Asset()->materialHandles[0] == crate->Asset()->materialHandles[2]);
    }

    TEST_CASE("IW4 models port to IW3 with embedded physics from a collmap shared through another zone", "[porting][iw4][iw3][xmodel]")
    {
        auto stock = CreateSourceZone(GameId::IW3, "XModelStockIW3");
        AddIW3Techset2d(*stock);

        Destination destination(GameId::IW3, "XModelIW3");
        destination.m_zone->m_script_strings.AddOrGetScriptString("");
        destination.m_zone->m_script_strings.AddOrGetScriptString(BoneName(3));
        {
            auto shared = CreateSourceZone(GameId::IW4, "XModelSharedCollmaps");
            AddIW4Collmap(*shared, "barrels");

            auto source = CreateSourceZone(GameId::IW4, "XModelIW4Source");
            const auto materials = AddIW4Materials(*source, 2);
            auto* preset = AddIW4PhysPreset(*source, "metal", 30.0f, "metal", true);
            auto& memory = source->Memory();
            auto* stub = memory.Alloc<IW4::PhysCollmap>();
            stub->name = memory.Dup(",barrels");
            auto* reference = source->m_pools.AddAsset(IW4::ASSET_TYPE_PHYSCOLLMAP, ",barrels", stub, {}, {}, {});
            AddIW4Model(*source, "barrel_a", MULTI_LOD_SPEC, materials, preset, reference);
            AddIW4Model(*source, "barrel_b", MINIMAL_SPEC, materials, nullptr, reference);

            const porting::SourceScope scope(*source, {shared.get()});
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock({stock.get()}));
            for (const auto* name : {"barrel_a", "barrel_b"})
            {
                const auto model = porter.Port<IW4::AssetXModel>(name);
                if (!model)
                    FAIL(model.error());
            }
            porter.Complete();
            CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 10u);
        }

        const auto loadedZone = WriteAndLoad(destination);
        stock.reset();

        auto expected = CreateSourceZone(GameId::IW4, "XModelIW4Expected");
        const auto expectedMaterials = AddIW4Materials(*expected, 2);
        const auto* expectedA = AddIW4Model(*expected, "barrel_a", MULTI_LOD_SPEC, expectedMaterials, nullptr, nullptr);
        const auto* expectedB = AddIW4Model(*expected, "barrel_b", MINIMAL_SPEC, expectedMaterials, nullptr, nullptr);

        const auto* barrelA = loadedZone->m_pools.GetAsset<IW3::AssetXModel>("barrel_a");
        const auto* barrelB = loadedZone->m_pools.GetAsset<IW3::AssetXModel>("barrel_b");
        REQUIRE(barrelA);
        REQUIRE(barrelB);
        CheckIW3Model(*loadedZone, *barrelA->Asset(), *expected, *static_cast<const IW4::XModel*>(expectedA->m_ptr));
        CheckIW3Model(*loadedZone, *barrelB->Asset(), *expected, *static_cast<const IW4::XModel*>(expectedB->m_ptr));

        REQUIRE(barrelA->Asset()->physGeoms);
        REQUIRE(barrelB->Asset()->physGeoms);
        CheckIW3PhysGeoms(*barrelA->Asset()->physGeoms);
        CheckIW3PhysGeoms(*barrelB->Asset()->physGeoms);
        REQUIRE(barrelA->Asset()->physPreset);
        CHECK(std::string(barrelA->Asset()->physPreset->name) == "metal");
        CHECK(!barrelB->Asset()->physPreset);
    }

    TEST_CASE("IW4 models whose surface set lives in another zone take it from the source scope", "[porting][iw4][iw3][xmodel]")
    {
        const auto withCarrier = GENERATE(true, false);
        CAPTURE(withCarrier);

        auto stock = CreateSourceZone(GameId::IW3, "XModelSurfsStockIW3");
        AddIW3Techset2d(*stock);

        auto shared = CreateSourceZone(GameId::IW4, "XModelSurfsShared");
        const auto* carrier = AddIW4Model(*shared, "carrier", MINIMAL_SPEC, AddIW4Materials(*shared, 1), nullptr, nullptr);

        auto source = CreateSourceZone(GameId::IW4, "XModelSurfsSource");
        auto* user = AddIW4Model(*source, "user", MINIMAL_SPEC, AddIW4Materials(*source, 1), nullptr, nullptr);
        auto& memory = source->Memory();
        auto* stub = memory.Alloc<IW4::XModelSurfs>();
        stub->name = memory.Dup(",carrier_lod0");
        static_cast<IW4::XModel*>(user->m_ptr)->lodInfo[0].modelSurfs = stub;

        Destination destination(GameId::IW3, "XModelSurfsIW3");
        const porting::SourceScope scope = withCarrier ? porting::SourceScope(*source, {shared.get()}) : porting::SourceScope(*source);
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock({stock.get()}));
        const auto model = porter.Port<IW4::AssetXModel>("user");
        if (withCarrier)
        {
            if (!model)
                FAIL(model.error());
            const auto& ported = *static_cast<IW3::XModel*>((*model)->m_ptr);
            REQUIRE(ported.numsurfs == 1u);
            CheckSameSurface(ported.surfs[0], static_cast<const IW4::XModel*>(carrier->m_ptr)->lodInfo[0].modelSurfs->surfs[0]);
        }
        else
        {
            REQUIRE(!model);
            CHECK(
                destination.m_zone->InvalidationReason()
                == R"(Could not port IW4 xmodel "user" of zone "XModelSurfsSource": lod 0: no model of the source scope carries its surface set "carrier_lod0")");
        }
    }

    TEST_CASE("IW3 models whose last bone fills the IW3 part bits port to IW4", "[porting][iw3][iw4][xmodel]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "XModelBonesStockIW4");
        AddIW4Techset2d(*stock);

        const ModelSpec spec{
            .m_bone_count = 128,
            .m_root_bone_count = 2,
            .m_surfaces = {SurfaceSpec{.m_bone = 127}, SurfaceSpec{.m_skinned = true, .m_bone = 31, .m_second_bone = 32}},
            .m_coll_surfs = 0,
        };

        Destination destination(GameId::IW4, "XModelBonesIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "XModelBonesSource");
            AddIW3Model(*source, "skeleton", spec, AddIW3Materials(*source, 1), nullptr, false);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto model = porter.Port<IW3::AssetXModel>("skeleton");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* model = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("skeleton");
        REQUIRE(model);
        REQUIRE(model->Asset()->numBones == 128u);
        const auto& surfs = *model->Asset()->lodInfo[0].modelSurfs;
        CHECK(surfs.surfs[0].partBits[3] == 1);
        CHECK(surfs.surfs[0].partBits[4] == 0);
        CHECK(surfs.surfs[0].partBits[5] == 0);
        CHECK(static_cast<unsigned>(surfs.surfs[1].partBits[0]) == 1u);
        CHECK(static_cast<unsigned>(surfs.surfs[1].partBits[1]) == 0x80000000u);
        CHECK(surfs.partBits[3] == 1);
        CHECK(std::string(loadedZone->m_script_strings.Value(model->Asset()->boneNames[127])) == BoneName(127));
    }

    TEST_CASE("IW4 models port to IW3 up to the IW3 bone limit", "[porting][iw4][iw3][xmodel]")
    {
        const auto bones = GENERATE(127u, 128u);
        CAPTURE(bones);

        auto stock = CreateSourceZone(GameId::IW3, "XModelLimitStockIW3");
        AddIW3Techset2d(*stock);

        const ModelSpec spec{
            .m_bone_count = bones,
            .m_root_bone_count = 1,
            .m_surfaces = {SurfaceSpec{.m_bone = bones - 1u}},
            .m_coll_surfs = 0,
        };

        Destination destination(GameId::IW3, "XModelLimitIW3");
        auto source = CreateSourceZone(GameId::IW4, "XModelLimitSource");
        AddIW4Model(*source, "skeleton", spec, AddIW4Materials(*source, 1), nullptr, nullptr);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto model = porter.Port<IW4::AssetXModel>("skeleton");
        if (bones == 127u)
        {
            REQUIRE(model);
            CHECK(static_cast<IW3::XModel*>((*model)->m_ptr)->surfs[0].partBits[3] == 2);
            CHECK(static_cast<IW3::XModel*>((*model)->m_ptr)->lodInfo[0].partBits[3] == 2);
        }
        else
        {
            REQUIRE(!model);
            CHECK(destination.m_zone->InvalidationReason()
                  == R"(Could not port IW4 xmodel "skeleton" of zone "XModelLimitSource": it has 128 bones but IW3 models have at most 127)");
        }
    }

    TEST_CASE("An IW3 model whose phys collmap name is taken is refused and the zone keeps the diagnostic", "[porting][iw3][iw4][xmodel]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "XModelTakenStockIW4");
        AddIW4Techset2d(*stock);

        Destination destination(GameId::IW4, "XModelTakenIW4");
        destination.m_context.AddAsset<IW4::AssetPhysCollMap>("crate", MakeIW4Collmap(*destination.m_zone, "crate"));

        auto source = CreateSourceZone(GameId::IW3, "XModelTakenSource");
        const auto materials = AddIW3Materials(*source, 2);
        AddIW3Model(*source, "crate", MULTI_LOD_SPEC, materials, nullptr, true);
        AddIW3Model(*source, "pebble", MINIMAL_SPEC, materials, nullptr, false);

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetXModel>("crate"));
        const std::string expected =
            R"(Could not port IW3 xmodel "crate" of zone "XModelTakenSource": its phys collmap can't be created: zone "XModelTakenIW4" already contains IW4 physcollmap "crate")";
        CHECK(destination.m_zone->InvalidationReason() == expected);
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetXModel>("crate"));

        const auto pebble = porter.Port<IW3::AssetXModel>("pebble");
        REQUIRE(!pebble);
        CHECK(destination.m_zone->InvalidationReason() == expected);
    }

    TEST_CASE("An IW3 model with an unsupported material names the surface and the material", "[porting][iw3][iw4][xmodel]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "XModelMaterialStockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "XModelMaterialSource");
        auto materials = AddIW3Materials(*source, 1);
        auto* techset = AddIW3Techset2d(*source);
        static_cast<IW3::MaterialTechniqueSet*>(techset->m_ptr)->name = "mc_l_sm_a0c0";
        materials.emplace_back(AddIW3Material2d(*source, "model_bumped", AddIW3Image(*source, "bumped_col", ImageSpec{}), techset));
        AddIW3Model(*source, "crate", MULTI_LOD_SPEC, materials, nullptr, true);

        Destination destination(GameId::IW4, "XModelMaterialIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetXModel>("crate"));
        CHECK(destination.m_zone->InvalidationReason().starts_with(
            R"(Could not port IW3 material "model_bumped" of zone "XModelMaterialSource": its technique set "mc_l_sm_a0c0" has no IW4 counterpart yet)"));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetXModel>("crate"));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetPhysCollMap>("crate"));
    }

    TEST_CASE("Malformed IW3 models are refused before anything is added", "[porting][iw3][iw4][xmodel]")
    {
        using Mutation = std::function<void(IW3::XModel&)>;
        const auto [mutation, error] =
            GENERATE(std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.surfs[0].triIndices[1].i[2] = 9;
                                                      },
                                                      "surface 0: triangle 1 uses vertex 9 but the surface has 4 vertices"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.surfs[1].vertInfo.vertsBlend[3] = 65;
                                                      },
                                                      "surface 1: blend bone offset 65 is not a multiple of 64"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.surfs[1].vertInfo.vertsBlend[0] = 4 * 64;
                                                      },
                                                      "surface 1: blend bone offset 256 names bone 4 but the model has 4 bones"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.surfs[0].partBits[0] |= 1 << 20;
                                                      },
                                                      "surface 0: its part bits name bone 11 but the model has 4 bones"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.parentList[1] = 0;
                                                      },
                                                      "bone 2 has an invalid parent offset 0"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.lodInfo[1].surfIndex = 1;
                                                      },
                                                      "lod 1 starts at surface 1 instead of 2"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.collLod = 2;
                                                      },
                                                      "its collision lod 2 is not one of its 2 lods"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.surfs[2].vertList[0].triCount = 3;
                                                      },
                                                      "surface 2: rigid vertex list 0 refers past the end of the triangles"},
                     std::pair<Mutation, std::string>{[](IW3::XModel& model)
                                                      {
                                                          model.surfs[0].vertList[0].collisionTree->leafs[0].triangleBeginIndex = 1 | 0x8000;
                                                      },
                                                      "surface 0: rigid vertex list 0: collision tree leaf 0 refers outside its triangles"});
        CAPTURE(error);

        auto source = CreateSourceZone(GameId::IW3, "XModelMalformedSource");
        auto* model = AddIW3Model(*source, "crate", MULTI_LOD_SPEC, AddIW3Materials(*source, 2), nullptr, true);
        auto& xmodel = *static_cast<IW3::XModel*>(model->m_ptr);
        xmodel.surfs[2].vertList[0].collisionTree = MakeTree<IW3::XSurfaceCollisionTree>(source->Memory(), 32.0f);
        mutation(xmodel);

        Destination destination(GameId::IW4, "XModelMalformedIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(!porter.Port<IW3::AssetXModel>("crate"));
        CHECK(destination.m_zone->InvalidationReason() == std::format(R"(Could not port IW3 xmodel "crate" of zone "XModelMalformedSource": {})", error));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }

    TEST_CASE("IW3 physics geometry without an IW4 counterpart is refused", "[porting][iw3][iw4][xmodel]")
    {
        using Mutation = std::function<void(IW3::PhysGeomList&)>;
        const auto [mutation, error] =
            GENERATE(std::pair<Mutation, std::string>{[](IW3::PhysGeomList& list)
                                                      {
                                                          list.geoms[0].type = 2;
                                                      },
                                                      "physics geometry 0 has the type 2, which has no IW4 counterpart"},
                     std::pair<Mutation, std::string>{[](IW3::PhysGeomList& list)
                                                      {
                                                          list.geoms[1].halfLengths[2] = 1.0f;
                                                      },
                                                      "physics cylinder 1 has a third half length 1"},
                     std::pair<Mutation, std::string>{[](IW3::PhysGeomList& list)
                                                      {
                                                          list.geoms[2].brush->contents = 1;
                                                      },
                                                      "the brush of physics geometry 2 can't be converted: its contents 0x1 have no place in IW4"},
                     std::pair<Mutation, std::string>{
                         [](IW3::PhysGeomList& list)
                         {
                             list.geoms[2].brush->sides[0].firstAdjacentSideOffset = 200;
                         },
                         "the brush of physics geometry 2 can't be converted: side 0 has the edge offset 200, which does not fit in a signed byte"},
                     std::pair<Mutation, std::string>{[](IW3::PhysGeomList& list)
                                                      {
                                                          list.geoms[0].brush = list.geoms[2].brush;
                                                      },
                                                      "physics geometry 0 of type 1 has a brush"});
        CAPTURE(error);

        auto stock = CreateSourceZone(GameId::IW4, "XModelPhysicsStockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "XModelPhysicsSource");
        auto* model = AddIW3Model(*source, "crate", MINIMAL_SPEC, AddIW3Materials(*source, 1), nullptr, true);
        mutation(*static_cast<IW3::XModel*>(model->m_ptr)->physGeoms);

        Destination destination(GameId::IW4, "XModelPhysicsIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetXModel>("crate"));
        CHECK(destination.m_zone->InvalidationReason() == std::format(R"(Could not port IW3 xmodel "crate" of zone "XModelPhysicsSource": {})", error));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetPhysCollMap>("crate"));
    }

    TEST_CASE("IW4 models outside what IW3 models hold are refused", "[porting][iw4][iw3][xmodel]")
    {
        using Mutation = std::function<void(Zone&, IW4::XModel&)>;
        const auto [mutation, error] =
            GENERATE(std::pair<Mutation, std::string>{[](Zone&, IW4::XModel& model)
                                                      {
                                                          model.scale = 2.0f;
                                                      },
                                                      "it has the scale 2, which IW3 models don't have"},
                     std::pair<Mutation, std::string>{[](Zone&, IW4::XModel& model)
                                                      {
                                                          model.noScalePartBits[0] = 1;
                                                      },
                                                      "it has bones that ignore its scale, which IW3 models don't have"},
                     std::pair<Mutation, std::string>{[](Zone&, IW4::XModel& model)
                                                      {
                                                          model.lodInfo[0].modelSurfs->numsurfs = 1;
                                                      },
                                                      "lod 0 has 2 surfaces but its surface set has 1"},
                     std::pair<Mutation, std::string>{[](Zone& zone, IW4::XModel& model)
                                                      {
                                                          model.physCollmap = MakeIW4Collmap(zone, "crate");
                                                      },
                                                      "its phys collmap could not be resolved: it refers to an asset that is not among the dependencies "
                                                      "recorded for IW4 xmodel \"crate\" of zone \"XModelIW4RefusedSource\""});
        CAPTURE(error);

        auto source = CreateSourceZone(GameId::IW4, "XModelIW4RefusedSource");
        auto* model = AddIW4Model(*source, "crate", MULTI_LOD_SPEC, AddIW4Materials(*source, 2), nullptr, nullptr);
        mutation(*source, *static_cast<IW4::XModel*>(model->m_ptr));

        Destination destination(GameId::IW3, "XModelIW4RefusedIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(!porter.Port<IW4::AssetXModel>("crate"));
        CHECK(destination.m_zone->InvalidationReason() == std::format(R"(Could not port IW4 xmodel "crate" of zone "XModelIW4RefusedSource": {})", error));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }

    TEST_CASE("IW4 collmap geometry without an IW3 counterpart is refused", "[porting][iw4][iw3][xmodel]")
    {
        using Mutation = std::function<void(IW4::PhysCollmap&)>;
        const auto [mutation, error] =
            GENERATE(std::pair<Mutation, std::string>{[](IW4::PhysCollmap& collmap)
                                                      {
                                                          collmap.geoms[1].type = 6;
                                                      },
                                                      "physics geometry 1 has the type 6, which has no IW3 counterpart"},
                     std::pair<Mutation, std::string>{[](IW4::PhysCollmap& collmap)
                                                      {
                                                          collmap.geoms[1].type = 2;
                                                      },
                                                      "physics geometry 1 has the type 2, which has no IW3 counterpart"},
                     std::pair<Mutation, std::string>{[](IW4::PhysCollmap& collmap)
                                                      {
                                                          collmap.geoms[1].bounds.halfSize.y = 2.0f;
                                                      },
                                                      "physics cylinder 1 has two radii 1.5 and 2"},
                     std::pair<Mutation, std::string>{[](IW4::PhysCollmap& collmap)
                                                      {
                                                          std::swap(collmap.geoms[2].brushWrapper->brush.sides[0].plane,
                                                                    collmap.geoms[2].brushWrapper->brush.sides[1].plane);
                                                      },
                                                      "the brush of physics geometry 2 can't be converted: side 0 does not use plane 0"},
                     std::pair<Mutation, std::string>{[](IW4::PhysCollmap& collmap)
                                                      {
                                                          collmap.geoms[2].brushWrapper->brush.glassPieceIndex = 3;
                                                      },
                                                      "the brush of physics geometry 2 can't be converted: it belongs to glass piece 3"});
        CAPTURE(error);

        auto stock = CreateSourceZone(GameId::IW3, "XModelCollmapStockIW3");
        AddIW3Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW4, "XModelCollmapSource");
        auto* collmap = AddIW4Collmap(*source, "crate");
        mutation(*static_cast<IW4::PhysCollmap*>(collmap->m_ptr));
        AddIW4Model(*source, "crate", MINIMAL_SPEC, AddIW4Materials(*source, 1), nullptr, collmap);

        Destination destination(GameId::IW3, "XModelCollmapIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW4::AssetXModel>("crate"));
        CHECK(destination.m_zone->InvalidationReason()
              == std::format(R"(Could not port IW4 xmodel "crate" of zone "XModelCollmapSource": its phys collmap "crate" can't be converted: {})", error));
    }

    struct RigBone
    {
        const char* m_name;
        int m_parent;
        int16_t m_quat[4];
        float m_trans[3];
    };

    const std::vector<RigBone> IW3_VIEW_RIG{
        {"tag_view",     -1, {0, 0, 0, 32767},              {}                  },
        {"tag_torso",    0,  {0, 0, 0, 32767},              {1.0f, 0.0f, 0.0f}  },
        {"tag_camera",   0,  {0, 0, 0, 32767},              {0.0f, 0.0f, 2.0f}  },
        {"j_wrist_le",   1,  {0, 0, 12539, 30273},          {10.0f, 4.0f, 0.0f} },
        {"j_wrist_ri",   1,  {0, 0, -12539, 30273},         {10.0f, -4.0f, 0.0f}},
        {"j_webbing_ri", 4,  {-22035, -1184, -5507, 23588}, {-4.0f, -0.5f, 0.5f}},
    };

    const std::vector<RigBone> IW4_VIEW_RIG{
        {"tag_origin",       -1, {0, 0, 0, 32767},              {}                  },
        {"tag_sync",         0,  {0, 0, 0, 32767},              {}                  },
        {"tag_view",         0,  {0, 0, 0, 32767},              {0.0f, 0.0f, 60.0f} },
        {"tag_torso",        2,  {0, 0, 0, 32767},              {1.0f, 0.0f, 0.0f}  },
        {"tag_camera",       2,  {0, 0, 0, 32767},              {0.0f, 0.0f, 2.0f}  },
        {"j_wrist_le",       3,  {0, 0, 12539, 30273},          {10.0f, 4.0f, 0.0f} },
        {"j_wrist_ri",       3,  {0, 0, -12539, 30273},         {10.0f, -4.0f, 0.0f}},
        {"j_webbing_ri",     6,  {-22035, -1184, -5507, 23588}, {3.0f, 1.5f, 0.5f}  },
        {"tag_weapon_right", 6,  {15574, -17238, 15077, 17512}, {2.5f, -6.0f, -8.0f}},
        {"tag_player",       4,  {0, 0, 0, 32767},              {}                  },
    };

    template<typename Model_t, typename Mat_t>
    void SetRig(Zone& zone,
                Model_t& model,
                const std::vector<RigBone>& rig,
                Mat_t (*boneMat)(const Mat_t&, const std::remove_pointer_t<decltype(model.quats)>&, const float (&)[3]))
    {
        auto& memory = zone.Memory();
        const auto count = static_cast<unsigned>(rig.size());
        model.numBones = static_cast<unsigned char>(count);
        model.numRootBones = 1u;
        model.boneNames = memory.Alloc<std::remove_pointer_t<decltype(model.boneNames)>>(count);
        model.parentList = memory.Alloc<unsigned char>(count - 1u);
        model.quats = memory.Alloc<std::remove_pointer_t<decltype(model.quats)>>(count - 1u);
        model.trans = memory.Alloc<float>((count - 1u) * 4u);
        model.partClassification = memory.Alloc<unsigned char>(count);
        model.baseMat = memory.Alloc<Mat_t>(count);
        model.boneInfo = memory.Alloc<std::remove_pointer_t<decltype(model.boneInfo)>>(count);
        model.baseMat[0].quat.w = 1.0f;
        model.baseMat[0].transWeight = 2.0f;
        for (auto i = 0u; i < count; i++)
        {
            model.boneNames[i] = static_cast<std::remove_pointer_t<decltype(model.boneNames)>>(zone.m_script_strings.AddOrGetScriptString(rig[i].m_name));
            if (i == 0u)
                continue;
            model.parentList[i - 1u] = static_cast<unsigned char>(i - static_cast<unsigned>(rig[i].m_parent));
            std::ranges::copy(rig[i].m_quat, model.quats[i - 1u].v);
            model.baseMat[i] = boneMat(model.baseMat[rig[i].m_parent], model.quats[i - 1u], rig[i].m_trans);
        }
    }

    XAssetInfoGeneric* AddIW3ViewArms(Zone& zone, const unsigned weightedBone)
    {
        const ModelSpec spec{
            .m_bone_count = static_cast<unsigned>(IW3_VIEW_RIG.size()),
            .m_surfaces = {SurfaceSpec{.m_skinned = true, .m_bone = 3, .m_second_bone = weightedBone}},
            .m_coll_lod = -1,
            .m_coll_surfs = 0,
        };
        auto* info = AddIW3Model(zone, "viewhands_test", spec, AddIW3Materials(zone, 1), nullptr, false);
        SetRig(zone, *static_cast<IW3::XModel*>(info->m_ptr), IW3_VIEW_RIG, &IW3::xmodel_base_mat::LinkerBoneBaseMat);
        return info;
    }

    std::unique_ptr<Zone> CreateViewRigStock(const bool withReference)
    {
        auto stock = CreateSourceZone(GameId::IW4, "ViewRigStockIW4");
        AddIW4Techset2d(*stock);
        if (withReference)
        {
            const ModelSpec spec{
                .m_bone_count = static_cast<unsigned>(IW4_VIEW_RIG.size()),
                .m_surfaces = {SurfaceSpec{.m_bone = 5}},
                .m_coll_lod = -1,
                .m_coll_surfs = 0,
            };
            auto* info = AddIW4Model(*stock, "viewmodel_base_viewhands", spec, AddIW4Materials(*stock, 1), nullptr, nullptr);
            SetRig(*stock, *static_cast<IW4::XModel*>(info->m_ptr), IW4_VIEW_RIG, &IW4::xmodel_base_mat::LinkerBoneBaseMat);
        }
        return stock;
    }

    std::optional<unsigned> FindRigBone(const Zone& zone, const IW4::XModel& model, const std::string& name)
    {
        for (auto i = 0u; i < model.numBones; i++)
        {
            if (zone.m_script_strings[model.boneNames[i]] == name)
                return i;
        }
        return std::nullopt;
    }

    void CheckRigBone(const Zone& zone, const IW4::XModel& model, const std::string& name, const std::string& parent, const float (&expected)[3])
    {
        INFO(name);
        const auto bone = FindRigBone(zone, model, name);
        REQUIRE(bone);
        REQUIRE(*bone >= model.numRootBones);
        const auto parentIndex = *bone - model.parentList[*bone - model.numRootBones];
        CHECK(zone.m_script_strings[model.boneNames[parentIndex]] == parent);
        float local[3];
        IW4::xmodel_base_mat::FindLinkerBoneTrans(model.baseMat[parentIndex], model.baseMat[*bone], local);
        for (auto i = 0u; i < 3u; i++)
            CHECK(std::abs(local[i] - expected[i]) < 0.001f);
    }

    TEST_CASE("An IW3 view rig ports to IW4 with the tags IW4's viewmodel animations drive placed as IW4's rig places them",
              "[porting][iw3][iw4][xmodel][viewrig]")
    {
        auto stock = CreateViewRigStock(true);
        Destination destination(GameId::IW4, "ViewRigIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "ViewRigSource");
            AddIW3ViewArms(*source, 4);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto arms = porter.Port<IW3::AssetXModel>("viewhands_test");
            if (!arms)
                FAIL(arms.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* arms = loaded->m_pools.GetAsset<IW4::AssetXModel>("viewhands_test");
        REQUIRE(arms);
        const auto& model = *arms->Asset();
        CHECK(model.numBones == 8u);
        CHECK(FindRigBone(*loaded, model, "tag_view") == 0u);
        CHECK(!FindRigBone(*loaded, model, "tag_origin"));
        CHECK(!FindRigBone(*loaded, model, "tag_sync"));
        CheckRigBone(*loaded, model, "j_wrist_ri", "tag_torso", {10.0f, -4.0f, 0.0f});
        CheckRigBone(*loaded, model, "j_webbing_ri", "j_wrist_ri", {3.0f, 1.5f, 0.5f});
        CheckRigBone(*loaded, model, "tag_weapon_right", "j_wrist_ri", {2.5f, -6.0f, -8.0f});
        CheckRigBone(*loaded, model, "tag_player", "tag_camera", {0.0f, 0.0f, 0.0f});
        for (auto i = 0u; i < (model.numBones - model.numRootBones) * 3u; i++)
            CHECK(model.trans[i] == 0.0f);
    }

    TEST_CASE("A bone of an IW3 view rig that its vertices are weighted to keeps its placement", "[porting][iw3][iw4][xmodel][viewrig]")
    {
        auto stock = CreateViewRigStock(true);
        Destination destination(GameId::IW4, "ViewRigWeightedIW4");
        auto source = CreateSourceZone(GameId::IW3, "ViewRigWeightedSource");
        AddIW3ViewArms(*source, 5);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto arms = porter.Port<IW3::AssetXModel>("viewhands_test");
        if (!arms)
            FAIL(arms.error());
        const auto& model = *static_cast<const IW4::XModel*>((*arms)->m_ptr);
        CheckRigBone(*destination.m_zone, model, "j_webbing_ri", "j_wrist_ri", {-4.0f, -0.5f, 0.5f});
        CheckRigBone(*destination.m_zone, model, "tag_weapon_right", "j_wrist_ri", {2.5f, -6.0f, -8.0f});
    }

    TEST_CASE("An IW3 view rig is refused when the destination stock has no IW4 view rig", "[porting][iw3][iw4][xmodel][viewrig]")
    {
        auto stock = CreateViewRigStock(false);
        Destination destination(GameId::IW4, "ViewRigMissingIW4");
        auto source = CreateSourceZone(GameId::IW3, "ViewRigMissingSource");
        AddIW3ViewArms(*source, 4);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetXModel>("viewhands_test"));
        CHECK(
            destination.m_zone->InvalidationReason()
            == R"(Could not port IW3 xmodel "viewhands_test" of zone "ViewRigMissingSource": it is a view rig, and no zone of the destination stock contains IW4 xmodel "viewmodel_base_viewhands", the rig IW4's viewmodel animations are made for)");
    }
} // namespace
