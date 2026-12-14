#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Zone/Zone.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace xmodel_test
{
    constexpr uint16_t NODE_HAS_LEAFS = 0x8000u;
    constexpr uint16_t LEAF_TWO_TRIANGLES = 0x8000u;

    struct SurfaceSpec
    {
        unsigned m_lod = 0;
        unsigned m_material = 0;
        bool m_skinned = false;
        unsigned m_bone = 0;
        unsigned m_second_bone = 0;
        bool m_tree = true;
    };

    struct ModelSpec
    {
        unsigned m_bone_count = 2;
        unsigned m_root_bone_count = 1;
        std::vector<SurfaceSpec> m_surfaces{SurfaceSpec{}};
        unsigned m_lod_count = 1;
        int m_coll_lod = 0;
        unsigned char m_flags = 0;
        int m_mem_usage = 1234;
        unsigned m_coll_surfs = 1;
    };

    template<typename Vec_t> void SetVec(Vec_t& vector, const float x, const float y, const float z)
    {
        vector.x = x;
        vector.y = y;
        vector.z = z;
    }

    inline std::string BoneName(const unsigned bone)
    {
        return bone == 0u ? "tag_origin" : std::format("j_bone_{}", bone);
    }

    template<size_t Words> void SetBone(int (&partBits)[Words], const unsigned bone)
    {
        partBits[bone / 32u] = static_cast<int>(static_cast<unsigned>(partBits[bone / 32u]) | (1u << (31u - bone % 32u)));
    }

    template<typename Tree_t> Tree_t* MakeTree(MemoryManager& memory, const float offset)
    {
        auto* tree = memory.Alloc<Tree_t>();
        tree->trans.x = -offset;
        tree->trans.y = 0.0f;
        tree->trans.z = 0.0f;
        tree->scale.x = 6553.5f;
        tree->scale.y = 6553.5f;
        tree->scale.z = 6553.5f;
        tree->nodeCount = 1;
        tree->nodes = memory.Alloc<std::remove_pointer_t<decltype(tree->nodes)>>(1);
        tree->nodes[0].aabb.maxs[0] = 65535;
        tree->nodes[0].aabb.maxs[1] = 65535;
        tree->nodes[0].aabb.maxs[2] = 0;
        tree->nodes[0].childBeginIndex = 0;
        tree->nodes[0].childCount = 1 | NODE_HAS_LEAFS;
        tree->leafCount = 1;
        tree->leafs = memory.Alloc<std::remove_pointer_t<decltype(tree->leafs)>>(1);
        tree->leafs[0].triangleBeginIndex = 0 | LEAF_TWO_TRIANGLES;
        return tree;
    }

    template<typename Surface_t> void BuildSurface(MemoryManager& memory, Surface_t& surface, const SurfaceSpec& spec, const unsigned index)
    {
        const auto offset = static_cast<float>(index) * 16.0f;
        surface.tileMode = 0;
        surface.deformed = spec.m_skinned;
        surface.vertCount = 4;
        surface.triCount = 2;

        surface.verts0 = memory.Alloc<std::remove_pointer_t<decltype(surface.verts0)>>(4);
        const float corners[4][2]{
            {0.0f,  0.0f },
            {10.0f, 0.0f },
            {10.0f, 10.0f},
            {0.0f,  10.0f},
        };
        for (auto v = 0u; v < 4u; v++)
        {
            auto& vertex = surface.verts0[v];
            vertex.xyz.x = offset + corners[v][0];
            vertex.xyz.y = corners[v][1];
            vertex.xyz.z = static_cast<float>(index);
            vertex.binormalSign = v % 2u ? -1.0f : 1.0f;
            vertex.color.packed = 0xff808080u + index;
            vertex.texCoord.packed = 0x3c003c00u + v * 0x101u + index;
            vertex.normal.packed = 0x7f7fff7fu ^ (index << 8u);
            vertex.tangent.packed = 0x7fff7f7fu ^ v;
        }

        surface.triIndices = memory.Alloc<std::remove_pointer_t<decltype(surface.triIndices)>>(2);
        surface.triIndices[0].i[0] = 0;
        surface.triIndices[0].i[1] = 1;
        surface.triIndices[0].i[2] = 2;
        surface.triIndices[1].i[0] = 0;
        surface.triIndices[1].i[1] = 2;
        surface.triIndices[1].i[2] = 3;

        if (spec.m_skinned)
        {
            surface.vertInfo.vertCount[0] = 2;
            surface.vertInfo.vertCount[1] = 2;
            surface.vertInfo.vertsBlend = memory.Alloc<uint16_t>(8);
            const auto first = static_cast<uint16_t>(spec.m_bone * 64u);
            const auto second = static_cast<uint16_t>(spec.m_second_bone * 64u);
            const uint16_t blend[8]{first, first, first, second, 0x4000, second, first, 0x8000};
            std::memcpy(surface.vertInfo.vertsBlend, blend, sizeof(blend));
            SetBone(surface.partBits, spec.m_bone);
            SetBone(surface.partBits, spec.m_second_bone);
        }
        else
        {
            using List_t = std::remove_pointer_t<decltype(surface.vertList)>;
            using Tree_t = std::remove_pointer_t<decltype(List_t::collisionTree)>;
            surface.vertListCount = 1;
            surface.vertList = memory.Alloc<List_t>(1);
            surface.vertList[0].boneOffset = static_cast<uint16_t>(spec.m_bone * 64u);
            surface.vertList[0].vertCount = 4;
            surface.vertList[0].triOffset = 0;
            surface.vertList[0].triCount = 2;
            if (spec.m_tree)
                surface.vertList[0].collisionTree = MakeTree<Tree_t>(memory, offset);
            SetBone(surface.partBits, spec.m_bone);
        }
    }

    template<typename Model_t> void BuildSkeleton(Zone& zone, Model_t& model, const ModelSpec& spec)
    {
        auto& memory = zone.Memory();
        model.numBones = static_cast<unsigned char>(spec.m_bone_count);
        model.numRootBones = static_cast<unsigned char>(spec.m_root_bone_count);
        model.boneNames = memory.Alloc<std::remove_pointer_t<decltype(model.boneNames)>>(spec.m_bone_count);
        for (auto i = 0u; i < spec.m_bone_count; i++)
            model.boneNames[i] = static_cast<std::remove_pointer_t<decltype(model.boneNames)>>(zone.m_script_strings.AddOrGetScriptString(BoneName(i)));

        const auto nonRoot = spec.m_bone_count - spec.m_root_bone_count;
        model.parentList = memory.Alloc<unsigned char>(nonRoot);
        model.quats = memory.Alloc<std::remove_pointer_t<decltype(model.quats)>>(nonRoot);
        model.trans = memory.Alloc<float>(nonRoot * 4u);
        for (auto i = 0u; i < nonRoot; i++)
        {
            model.parentList[i] = static_cast<unsigned char>(1u + i % (spec.m_root_bone_count + i));
            model.quats[i].v[0] = static_cast<int16_t>(100 + i);
            model.quats[i].v[1] = static_cast<int16_t>(-200 - static_cast<int>(i));
            model.quats[i].v[2] = 300;
            model.quats[i].v[3] = 32000;
            model.trans[i * 3u] = 1.5f * static_cast<float>(i + 1u);
            model.trans[i * 3u + 1u] = -2.0f;
            model.trans[i * 3u + 2u] = 0.25f;
        }

        model.partClassification = memory.Alloc<unsigned char>(spec.m_bone_count);
        model.baseMat = memory.Alloc<std::remove_pointer_t<decltype(model.baseMat)>>(spec.m_bone_count);
        for (auto i = 0u; i < spec.m_bone_count; i++)
        {
            model.partClassification[i] = static_cast<unsigned char>(i % 19u);
            model.baseMat[i].quat.v[3] = 1.0f;
            model.baseMat[i].quat.v[0] = 0.01f * static_cast<float>(i);
            model.baseMat[i].trans.x = static_cast<float>(i);
            model.baseMat[i].transWeight = 2.0f;
        }
    }

    inline XAssetInfoGeneric* AddIW3Model(Zone& zone,
                                          const std::string& name,
                                          const ModelSpec& spec,
                                          const std::vector<XAssetInfoGeneric*>& materials,
                                          XAssetInfoGeneric* physPreset,
                                          const bool physics)
    {
        auto& memory = zone.Memory();
        auto* model = memory.Alloc<IW3::XModel>();
        model->name = memory.Dup(name.c_str());
        BuildSkeleton(zone, *model, spec);

        model->numsurfs = static_cast<unsigned char>(spec.m_surfaces.size());
        model->surfs = memory.Alloc<IW3::XSurface>(spec.m_surfaces.size());
        model->materialHandles = memory.Alloc<IW3::Material*>(spec.m_surfaces.size());
        std::vector<XAssetInfoGeneric*> dependencies;
        for (auto i = 0u; i < spec.m_surfaces.size(); i++)
        {
            BuildSurface(memory, model->surfs[i], spec.m_surfaces[i], i);
            model->materialHandles[i] = static_cast<IW3::Material*>(materials[spec.m_surfaces[i].m_material]->m_ptr);
        }
        dependencies.insert(dependencies.end(), materials.begin(), materials.end());

        for (auto lod = 0u; lod < 4u; lod++)
        {
            auto& info = model->lodInfo[lod];
            info.dist = lod < spec.m_lod_count ? 250.0f * static_cast<float>(lod + 1u) : 1000000.0f;
            if (lod >= spec.m_lod_count)
                continue;

            info.lod = static_cast<char>(lod);
            for (auto i = 0u; i < spec.m_surfaces.size(); i++)
            {
                if (spec.m_surfaces[i].m_lod < lod)
                    info.surfIndex = static_cast<uint16_t>(i + 1u);
                if (spec.m_surfaces[i].m_lod == lod)
                {
                    info.numsurfs++;
                    for (auto word = 0u; word < 4u; word++)
                        info.partBits[word] |= model->surfs[i].partBits[word];
                }
            }
        }

        model->numLods = static_cast<uint16_t>(spec.m_lod_count);
        model->collLod = static_cast<int16_t>(spec.m_coll_lod);
        model->flags = spec.m_flags;
        model->memUsage = spec.m_mem_usage;
        model->contents = 0x2000001;
        model->radius = 42.0f;
        SetVec(model->mins, -1.0f, -2.0f, -3.0f);
        SetVec(model->maxs, 7.0f, 10.0f, 3.5f);

        model->boneInfo = memory.Alloc<IW3::XBoneInfo>(spec.m_bone_count);
        for (auto i = 0u; i < spec.m_bone_count; i++)
        {
            auto& info = model->boneInfo[i];
            SetVec(info.bounds[0], -1.0f, -0.5f, static_cast<float>(i));
            SetVec(info.bounds[1], 3.0f, 1.5f, static_cast<float>(i) + 2.0f);
            SetVec(info.offset, 1.0f, 0.5f, static_cast<float>(i) + 1.0f);
            info.radiusSquared = 6.0f;
        }

        model->numCollSurfs = static_cast<int>(spec.m_coll_surfs);
        if (spec.m_coll_surfs > 0u)
        {
            model->collSurfs = memory.Alloc<IW3::XModelCollSurf_s>(spec.m_coll_surfs);
            for (auto i = 0u; i < spec.m_coll_surfs; i++)
            {
                auto& surf = model->collSurfs[i];
                surf.numCollTris = 1;
                surf.collTris = memory.Alloc<IW3::XModelCollTri_s>(1);
                surf.collTris[0].plane[2] = 1.0f;
                surf.collTris[0].plane[3] = static_cast<float>(i);
                surf.collTris[0].svec[0] = 0.5f;
                surf.collTris[0].tvec[1] = 0.5f;
                surf.mins[0] = -4.0f;
                surf.maxs[0] = 4.0f;
                surf.maxs[2] = 1.0f;
                surf.boneIdx = -1;
                surf.contents = 1;
                surf.surfFlags = 0x40;
            }
        }

        if (physPreset)
        {
            model->physPreset = static_cast<IW3::PhysPreset*>(physPreset->m_ptr);
            dependencies.emplace_back(physPreset);
        }

        if (physics)
        {
            auto* list = memory.Alloc<IW3::PhysGeomList>();
            list->count = 3;
            list->geoms = memory.Alloc<IW3::PhysGeomInfo>(3);
            list->mass.centerOfMass[2] = 1.25f;
            list->mass.momentsOfInertia[0] = 10.0f;
            list->mass.productsOfInertia[1] = -0.5f;

            for (auto& geom : std::span(list->geoms, 3))
            {
                geom.orientation[0][0] = 1.0f;
                geom.orientation[1][1] = 1.0f;
                geom.orientation[2][2] = 1.0f;
            }

            auto& box = list->geoms[0];
            box.type = 1;
            box.offset[0] = 2.0f;
            box.halfLengths[0] = 4.0f;
            box.halfLengths[1] = 3.0f;
            box.halfLengths[2] = 1.0f;

            auto& cylinder = list->geoms[1];
            cylinder.type = 4;
            cylinder.orientation[0][0] = 0.0f;
            cylinder.orientation[0][2] = 1.0f;
            cylinder.orientation[2][0] = -1.0f;
            cylinder.orientation[2][2] = 0.0f;
            cylinder.offset[2] = 6.0f;
            cylinder.halfLengths[0] = 5.0f;
            cylinder.halfLengths[1] = 2.0f;

            auto& brushGeom = list->geoms[2];
            brushGeom.type = 0;
            auto* brush = memory.Alloc<IW3::BrushWrapper>();
            brush->mins[0] = -1.0f;
            brush->mins[1] = -1.0f;
            brush->mins[2] = 0.0f;
            brush->maxs[0] = 1.0f;
            brush->maxs[1] = 1.0f;
            brush->maxs[2] = 12.0f;
            brush->numsides = 1;
            brush->planes = memory.Alloc<IW3::cplane_s>(1);
            brush->planes[0].normal[0] = 0.6f;
            brush->planes[0].normal[2] = 0.8f;
            brush->planes[0].dist = 4.0f;
            brush->planes[0].type = 3;
            brush->sides = memory.Alloc<IW3::cbrushside_t>(1);
            brush->sides[0].plane = brush->planes;
            brush->sides[0].firstAdjacentSideOffset = 6;
            brush->sides[0].edgeCount = 3;
            brush->axialMaterialNum[1][2] = 0;
            brush->firstAdjacentSideOffsets[0][1] = 2;
            brush->edgeCount[1][0] = 4;
            brush->totalEdgeCount = 9;
            brush->baseAdjacentSide = memory.Alloc<IW3::cbrushedge_t>(9);
            for (auto i = 0; i < 9; i++)
                brush->baseAdjacentSide[i] = static_cast<IW3::cbrushedge_t>(i + 1);
            brushGeom.brush = brush;

            model->physGeoms = list;
        }

        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_XMODEL, name, model, std::move(dependencies), {}, {});
    }

    inline IW4::PhysCollmap* MakeIW4Collmap(Zone& zone, const std::string& name)
    {
        auto& memory = zone.Memory();
        auto* collmap = memory.Alloc<IW4::PhysCollmap>();
        collmap->name = memory.Dup(name.c_str());
        collmap->count = 3;
        collmap->geoms = memory.Alloc<IW4::PhysGeomInfo>(3);
        collmap->mass.centerOfMass[0] = 0.5f;
        collmap->mass.momentsOfInertia[2] = 3.0f;
        SetVec(collmap->bounds.midPoint, 1.0f, 0.0f, 6.0f);
        SetVec(collmap->bounds.halfSize, 5.0f, 3.0f, 6.0f);

        for (auto& geom : std::span(collmap->geoms, 3))
        {
            geom.orientation[0][0] = 1.0f;
            geom.orientation[1][1] = 1.0f;
            geom.orientation[2][2] = 1.0f;
        }

        auto& box = collmap->geoms[0];
        box.type = 1;
        box.bounds.midPoint.x = -1.0f;
        SetVec(box.bounds.halfSize, 2.0f, 3.0f, 4.0f);

        auto& cylinder = collmap->geoms[1];
        cylinder.type = 5;
        cylinder.bounds.midPoint.z = 6.0f;
        SetVec(cylinder.bounds.halfSize, 1.5f, 1.5f, 6.0f);

        auto& brushGeom = collmap->geoms[2];
        brushGeom.type = 0;
        auto* brush = memory.Alloc<IW4::BrushWrapper>();
        SetVec(brush->bounds.midPoint, 0.0f, 0.0f, 2.0f);
        SetVec(brush->bounds.halfSize, 1.0f, 1.0f, 2.0f);
        brush->brush.numsides = 2;
        brush->planes = memory.Alloc<IW4::cplane_s>(2);
        brush->planes[0].normal[1] = -1.0f;
        brush->planes[0].dist = 1.0f;
        brush->planes[0].type = 1;
        brush->planes[1].normal[0] = 1.0f;
        brush->planes[1].dist = 1.0f;
        brush->brush.sides = memory.Alloc<IW4::cbrushside_t>(2);
        brush->brush.sides[0].plane = &brush->planes[0];
        brush->brush.sides[0].firstAdjacentSideOffset = 4;
        brush->brush.sides[0].edgeCount = 2;
        brush->brush.sides[1].plane = &brush->planes[1];
        brush->brush.sides[1].materialNum = 0;
        brush->brush.sides[1].edgeCount = 4;
        brush->brush.firstAdjacentSideOffsets[1][2] = 7;
        brush->brush.edgeCount[0][0] = 3;
        brush->totalEdgeCount = 6;
        brush->brush.baseAdjacentSide = memory.Alloc<IW4::cbrushedge_t>(6);
        for (auto i = 0; i < 6; i++)
            brush->brush.baseAdjacentSide[i] = static_cast<IW4::cbrushedge_t>(10 - i);
        brushGeom.brushWrapper = brush;

        return collmap;
    }

    inline XAssetInfoGeneric* AddIW4Collmap(Zone& zone, const std::string& name)
    {
        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_PHYSCOLLMAP, name, MakeIW4Collmap(zone, name), {}, {}, {});
    }

    inline XAssetInfoGeneric* AddIW4Model(Zone& zone,
                                          const std::string& name,
                                          const ModelSpec& spec,
                                          const std::vector<XAssetInfoGeneric*>& materials,
                                          XAssetInfoGeneric* physPreset,
                                          XAssetInfoGeneric* collmap)
    {
        auto& memory = zone.Memory();
        auto* model = memory.Alloc<IW4::XModel>();
        model->name = memory.Dup(name.c_str());
        model->scale = 1.0f;
        BuildSkeleton(zone, *model, spec);

        model->numsurfs = static_cast<unsigned char>(spec.m_surfaces.size());
        model->materialHandles = memory.Alloc<IW4::Material*>(spec.m_surfaces.size());
        std::vector<XAssetInfoGeneric*> dependencies(materials.begin(), materials.end());
        for (auto i = 0u; i < spec.m_surfaces.size(); i++)
            model->materialHandles[i] = static_cast<IW4::Material*>(materials[spec.m_surfaces[i].m_material]->m_ptr);

        for (auto lod = 0u; lod < 4u; lod++)
        {
            auto& info = model->lodInfo[lod];
            info.dist = lod < spec.m_lod_count ? 300.0f * static_cast<float>(lod + 1u) : 1000000.0f;
            if (lod >= spec.m_lod_count)
                continue;

            info.lod = static_cast<char>(lod);
            for (auto i = 0u; i < spec.m_surfaces.size(); i++)
            {
                if (spec.m_surfaces[i].m_lod < lod)
                    info.surfIndex = static_cast<uint16_t>(i + 1u);
                if (spec.m_surfaces[i].m_lod == lod)
                    info.numsurfs++;
            }

            auto* modelSurfs = memory.Alloc<IW4::XModelSurfs>();
            modelSurfs->name = memory.Dup(std::format("{}_lod{}", name, lod).c_str());
            modelSurfs->numsurfs = info.numsurfs;
            modelSurfs->surfs = memory.Alloc<IW4::XSurface>(info.numsurfs);
            for (auto i = 0u; i < info.numsurfs; i++)
            {
                BuildSurface(memory, modelSurfs->surfs[i], spec.m_surfaces[info.surfIndex + i], info.surfIndex + i);
                for (auto word = 0u; word < 6u; word++)
                    modelSurfs->partBits[word] |= modelSurfs->surfs[i].partBits[word];
            }
            info.modelSurfs = modelSurfs;
        }

        model->numLods = static_cast<unsigned char>(spec.m_lod_count);
        model->collLod = static_cast<char>(spec.m_coll_lod);
        model->flags = spec.m_flags;
        model->memUsage = spec.m_mem_usage;
        model->contents = 0x2000001;
        model->radius = 42.0f;
        SetVec(model->bounds.midPoint, 3.0f, 4.0f, 0.25f);
        SetVec(model->bounds.halfSize, 4.0f, 6.0f, 3.25f);

        model->boneInfo = memory.Alloc<IW4::XBoneInfo>(spec.m_bone_count);
        for (auto i = 0u; i < spec.m_bone_count; i++)
        {
            auto& info = model->boneInfo[i];
            SetVec(info.bounds.midPoint, 1.0f, 0.5f, static_cast<float>(i) + 1.0f);
            SetVec(info.bounds.halfSize, 2.0f, 1.0f, 1.0f);
            info.radiusSquared = 6.0f;
        }

        model->numCollSurfs = static_cast<int>(spec.m_coll_surfs);
        if (spec.m_coll_surfs > 0u)
        {
            model->collSurfs = memory.Alloc<IW4::XModelCollSurf_s>(spec.m_coll_surfs);
            for (auto i = 0u; i < spec.m_coll_surfs; i++)
            {
                auto& surf = model->collSurfs[i];
                surf.numCollTris = 1;
                surf.collTris = memory.Alloc<IW4::XModelCollTri_s>(1);
                surf.collTris[0].plane[2] = 1.0f;
                surf.collTris[0].svec[0] = 0.5f;
                SetVec(surf.bounds.halfSize, 4.0f, 0.0f, 0.5f);
                surf.bounds.midPoint.z = 0.5f;
                surf.boneIdx = 0;
                surf.contents = 1;
                surf.surfFlags = 0x40;
            }
        }

        if (physPreset)
        {
            model->physPreset = static_cast<IW4::PhysPreset*>(physPreset->m_ptr);
            dependencies.emplace_back(physPreset);
        }

        if (collmap)
        {
            model->physCollmap = static_cast<IW4::PhysCollmap*>(collmap->m_ptr);
            dependencies.emplace_back(collmap);
        }

        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_XMODEL, name, model, std::move(dependencies), {}, {});
    }

    template<typename Destination_t, typename Source_t> void CheckSameSurface(const Destination_t& actual, const Source_t& expected)
    {
        CHECK(actual.tileMode == expected.tileMode);
        CHECK(actual.deformed == expected.deformed);
        REQUIRE(actual.vertCount == expected.vertCount);
        REQUIRE(actual.triCount == expected.triCount);
        CHECK(std::memcmp(actual.verts0, expected.verts0, sizeof(*actual.verts0) * actual.vertCount) == 0);
        CHECK(std::memcmp(actual.triIndices, expected.triIndices, sizeof(*actual.triIndices) * actual.triCount) == 0);
        REQUIRE(std::memcmp(actual.vertInfo.vertCount, expected.vertInfo.vertCount, sizeof(actual.vertInfo.vertCount)) == 0);
        const auto blendWords = static_cast<size_t>(actual.vertInfo.vertCount[0] + 3 * actual.vertInfo.vertCount[1] + 5 * actual.vertInfo.vertCount[2]
                                                    + 7 * actual.vertInfo.vertCount[3]);
        if (blendWords > 0u)
            CHECK(std::memcmp(actual.vertInfo.vertsBlend, expected.vertInfo.vertsBlend, sizeof(uint16_t) * blendWords) == 0);

        REQUIRE(actual.vertListCount == expected.vertListCount);
        for (auto i = 0u; i < actual.vertListCount; i++)
        {
            const auto& list = actual.vertList[i];
            const auto& expectedList = expected.vertList[i];
            CHECK(list.boneOffset == expectedList.boneOffset);
            CHECK(list.vertCount == expectedList.vertCount);
            CHECK(list.triOffset == expectedList.triOffset);
            CHECK(list.triCount == expectedList.triCount);
            if (expectedList.collisionTree)
            {
                REQUIRE(list.collisionTree);
                const auto& tree = *list.collisionTree;
                const auto& expectedTree = *expectedList.collisionTree;
                CHECK(std::memcmp(&tree.trans, &expectedTree.trans, sizeof(tree.trans)) == 0);
                CHECK(std::memcmp(&tree.scale, &expectedTree.scale, sizeof(tree.scale)) == 0);
                REQUIRE(tree.nodeCount == expectedTree.nodeCount);
                REQUIRE(tree.leafCount == expectedTree.leafCount);
                CHECK(std::memcmp(tree.nodes, expectedTree.nodes, sizeof(*tree.nodes) * tree.nodeCount) == 0);
                CHECK(std::memcmp(tree.leafs, expectedTree.leafs, sizeof(*tree.leafs) * tree.leafCount) == 0);
            }
        }

        constexpr auto actualWords = std::extent_v<decltype(actual.partBits)>;
        constexpr auto expectedWords = std::extent_v<decltype(expected.partBits)>;
        for (auto word = 0u; word < std::max(actualWords, expectedWords); word++)
            CHECK((word < actualWords ? actual.partBits[word] : 0) == (word < expectedWords ? expected.partBits[word] : 0));
    }

    template<typename Destination_t, typename Source_t>
    void CheckSameSkeleton(const Zone& actualZone, const Destination_t& actual, const Zone& expectedZone, const Source_t& expected)
    {
        REQUIRE(actual.numBones == expected.numBones);
        REQUIRE(actual.numRootBones == expected.numRootBones);
        for (auto i = 0u; i < actual.numBones; i++)
            CHECK(actualZone.m_script_strings.Value(actual.boneNames[i]) == expectedZone.m_script_strings.Value(expected.boneNames[i]));

        const auto nonRoot = static_cast<size_t>(actual.numBones - actual.numRootBones);
        CHECK(std::memcmp(actual.parentList, expected.parentList, nonRoot) == 0);
        CHECK(std::memcmp(actual.quats, expected.quats, sizeof(*actual.quats) * nonRoot) == 0);
        CHECK(std::memcmp(actual.trans, expected.trans, sizeof(float) * 3u * nonRoot) == 0);
        CHECK(std::memcmp(actual.partClassification, expected.partClassification, actual.numBones) == 0);
        CHECK(std::memcmp(actual.baseMat, expected.baseMat, sizeof(*actual.baseMat) * actual.numBones) == 0);
    }
} // namespace xmodel_test
