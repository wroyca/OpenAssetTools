#include "XModelConverterIW4ToIW3.h"

#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/XModel/PhysicsTransfer.h"
#include "Game/IW3IW4/XModel/XModelTransfer.h"

#include <cstring>
#include <format>
#include <vector>

namespace
{
    using namespace porting;

    bool DrawsReflexSight(const IW4::Material& material)
    {
        if (!material.techniqueSet || !material.techniqueSet->name)
            return false;
        const auto* name = material.techniqueSet->name[0] == ',' ? material.techniqueSet->name + 1 : material.techniqueSet->name;
        const auto* family = iw3_iw4::FindIw4LitFamily(name);
        return family && family->m_shading == iw3_iw4::LitShading::REFLEX_SIGHT;
    }

    std::expected<const IW4::XModelSurfs*, std::string> ResolveModelSurfs(const IW4::XModelSurfs& modelSurfs, const std::vector<const Zone*>& zones)
    {
        if (!modelSurfs.name || modelSurfs.name[0] != ',')
            return &modelSurfs;

        const std::string name(modelSurfs.name + 1);
        for (const auto* zone : zones)
        {
            for (const auto* model : zone->m_pools.PoolAssets<IW4::AssetXModel>())
            {
                if (model->IsReference())
                    continue;

                for (const auto& lodInfo : model->Asset()->lodInfo)
                {
                    if (lodInfo.modelSurfs && lodInfo.modelSurfs->surfs && lodInfo.modelSurfs->name && name == lodInfo.modelSurfs->name)
                        return lodInfo.modelSurfs;
                }
            }
        }

        return std::unexpected(std::format(R"(no model of the source scope carries its surface set "{}")", name));
    }

    std::expected<std::vector<const IW4::XSurface*>, std::string> CollectSurfaces(const IW4::XModel& source, const std::vector<const Zone*>& zones)
    {
        std::vector<const IW4::XSurface*> surfaces;
        surfaces.reserve(source.numsurfs);

        for (auto lod = 0u; lod < source.numLods; lod++)
        {
            const auto& lodInfo = source.lodInfo[lod];
            if (lodInfo.surfIndex != surfaces.size())
                return std::unexpected(std::format("lod {} starts at surface {} instead of {}", lod, lodInfo.surfIndex, surfaces.size()));

            if (!lodInfo.modelSurfs)
                return std::unexpected(std::format("lod {} has no surfaces", lod));

            const auto modelSurfs = ResolveModelSurfs(*lodInfo.modelSurfs, zones);
            if (!modelSurfs)
                return std::unexpected(std::format("lod {}: {}", lod, modelSurfs.error()));

            if ((*modelSurfs)->numsurfs != lodInfo.numsurfs)
                return std::unexpected(std::format("lod {} has {} surfaces but its surface set has {}", lod, lodInfo.numsurfs, (*modelSurfs)->numsurfs));

            if (lodInfo.numsurfs > 0u && !(*modelSurfs)->surfs)
                return std::unexpected(std::format("lod {} has {} surfaces but no surface array", lod, lodInfo.numsurfs));

            for (auto i = 0u; i < lodInfo.numsurfs; i++)
                surfaces.emplace_back(&(*modelSurfs)->surfs[i]);
        }

        if (surfaces.size() != source.numsurfs)
            return std::unexpected(std::format("its lods hold {} surfaces but it has {} surfaces", surfaces.size(), source.numsurfs));

        return surfaces;
    }

    std::optional<std::string> ValidateModel(const IW4::XModel& source, const std::vector<const IW4::XSurface*>& surfaces)
    {
        if (auto error = iw3_iw4::ValidateSkeleton(source))
            return error;

        if (source.numBones > iw3_iw4::IW3_MAX_MODEL_BONES)
            return std::format("it has {} bones but IW3 models have at most {}", source.numBones, iw3_iw4::IW3_MAX_MODEL_BONES);

        if (source.scale != 1.0f)
            return std::format("it has the scale {}, which IW3 models don't have", source.scale);

        for (const auto bits : source.noScalePartBits)
        {
            if (bits != 0u)
                return "it has bones that ignore its scale, which IW3 models don't have";
        }

        if (source.collLod < -1 || source.collLod >= static_cast<int>(source.numLods))
            return std::format("its collision lod {} is not one of its {} lods", static_cast<int>(source.collLod), source.numLods);

        if (source.numsurfs > 0u && !source.materialHandles)
            return std::format("it has {} surfaces but no material array", source.numsurfs);

        if (source.numBones > 0u && !source.boneInfo)
            return std::format("it has {} bones but no bone bounds", source.numBones);

        if (source.numCollSurfs < 0 || (source.numCollSurfs > 0 && !source.collSurfs))
            return std::format("it has {} collision surfaces but no collision surface array", source.numCollSurfs);

        for (auto i = 0; i < source.numCollSurfs; i++)
        {
            const auto& collSurf = source.collSurfs[i];
            if (collSurf.numCollTris < 0 || (collSurf.numCollTris > 0 && !collSurf.collTris))
                return std::format("collision surface {} has {} triangles but no triangle array", i, collSurf.numCollTris);

            if (collSurf.boneIdx < -1 || collSurf.boneIdx >= static_cast<int>(source.numBones))
                return std::format("collision surface {} belongs to bone {} but the model has {} bones", i, collSurf.boneIdx, source.numBones);
        }

        for (auto i = 0uz; i < surfaces.size(); i++)
        {
            if (auto error = iw3_iw4::ValidateSurface(*surfaces[i], source.numBones))
                return std::format("surface {}: {}", i, *error);
        }

        return std::nullopt;
    }
} // namespace

namespace porting::iw4_to_iw3
{
    std::expected<XAssetInfo<IW3::XModel>*, std::string> XModelConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::XModel>& sourceAsset,
                                                                                               ConversionContext& conversion) const
    {
        const auto& destinationName = conversion.GetDestinationName();
        auto& context = conversion.GetCreationContext();
        auto& destinationZone = conversion.GetDestinationZone();
        auto& memory = destinationZone.Memory();
        const auto& source = *sourceAsset.Asset();

        if (source.numLods < 1u || source.numLods > std::extent_v<decltype(source.lodInfo)>)
            return std::unexpected(std::format("it has {} lods", source.numLods));

        const auto surfaces = CollectSurfaces(source, conversion.SourceZones());
        if (!surfaces)
            return std::unexpected(surfaces.error());

        if (auto error = ValidateModel(source, *surfaces))
            return std::unexpected(std::move(*error));

        const IW4::PhysCollmap* sourceCollmap = nullptr;
        if (source.physCollmap)
        {
            const auto collmapAsset = conversion.ResolveSourceDependency(IW4::ASSET_TYPE_PHYSCOLLMAP, source.physCollmap);
            if (!collmapAsset)
                return std::unexpected(std::format("its phys collmap could not be resolved: {}", collmapAsset.error()));
            sourceCollmap = static_cast<const IW4::PhysCollmap*>((*collmapAsset)->m_ptr);
        }

        AssetRegistration<IW3::AssetXModel> registration(destinationName);
        auto* model = memory.Alloc<IW3::XModel>();
        model->name = memory.Dup(destinationName.c_str());
        model->numBones = source.numBones;
        model->numRootBones = source.numRootBones;
        model->numsurfs = source.numsurfs;
        model->lodRampType = source.lodRampType;

        auto boneNames = iw3_iw4::TranslateBoneNames<IW3::ScriptString>(source.boneNames, source.numBones, *sourceAsset.m_zone, destinationZone, registration);
        if (!boneNames)
            return std::unexpected(std::move(boneNames).error());
        model->boneNames = *boneNames;

        const auto nonRootBones = static_cast<size_t>(source.numBones - source.numRootBones);
        if (nonRootBones > 0u)
        {
            model->parentList = memory.Alloc<unsigned char>(nonRootBones);
            std::memcpy(model->parentList, source.parentList, nonRootBones);
            model->quats = memory.Alloc<IW3::XModelQuat>(nonRootBones);
            std::memcpy(model->quats, source.quats, sizeof(IW3::XModelQuat) * nonRootBones);
            model->trans = memory.Alloc<float>(nonRootBones * 4u);
            std::memcpy(model->trans, source.trans, sizeof(float) * 3u * nonRootBones);
        }

        if (source.numBones > 0u)
        {
            if (source.partClassification)
            {
                model->partClassification = memory.Alloc<unsigned char>(source.numBones);
                std::memcpy(model->partClassification, source.partClassification, source.numBones);
            }

            model->baseMat = memory.Alloc<IW3::DObjAnimMat>(source.numBones);
            std::memcpy(model->baseMat, source.baseMat, sizeof(IW3::DObjAnimMat) * source.numBones);

            model->boneInfo = memory.Alloc<IW3::XBoneInfo>(source.numBones);
            for (auto i = 0u; i < source.numBones; i++)
            {
                const auto& sourceInfo = source.boneInfo[i];
                auto& info = model->boneInfo[i];
                iw3_iw4::FromBounds(sourceInfo.bounds, info.bounds[0].v, info.bounds[1].v);
                info.offset.x = sourceInfo.bounds.midPoint.x;
                info.offset.y = sourceInfo.bounds.midPoint.y;
                info.offset.z = sourceInfo.bounds.midPoint.z;
                info.radiusSquared = sourceInfo.radiusSquared;
            }
        }

        if (source.numsurfs > 0u)
        {
            model->surfs = memory.Alloc<IW3::XSurface>(source.numsurfs);
            model->materialHandles = memory.Alloc<IW3::Material*>(source.numsurfs);
        }

        for (auto i = 0u; i < source.numsurfs; i++)
        {
            if (auto error = iw3_iw4::CopySurface(memory, model->surfs[i], *(*surfaces)[i], iw3_iw4::MissingCollisionTrees::CREATE))
                return std::unexpected(std::format("surface {}: {}", i, *error));

            const auto* sourceMaterial = source.materialHandles[i];
            if (!sourceMaterial)
                return std::unexpected(std::format("surface {} has no material", i));

            auto material = conversion.PortIsolatedDependency<IW4::AssetMaterial, IW3::AssetMaterial>(
                sourceMaterial,
                IsolationRule{
                    .m_max_name_length = 63u, .m_kept_prefixes = {"m/", "mc/", "w/", "wc/"}
            },
                registration);
            if (!material)
                return std::unexpected(std::format(R"(the material "{}" of surface {} could not be ported: {})",
                                                   sourceMaterial->info.name ? sourceMaterial->info.name : "",
                                                   i,
                                                   material.error()));
            model->materialHandles[i] = *material;

            if (DrawsReflexSight(*sourceMaterial))
            {
                auto& surface = model->surfs[i];
                for (auto v = 0u; v < surface.vertCount; v++)
                    surface.verts0[v].binormalSign = 1.0f;
            }
        }

        for (auto lod = 0u; lod < std::extent_v<decltype(source.lodInfo)>; lod++)
        {
            const auto& sourceInfo = source.lodInfo[lod];
            auto& info = model->lodInfo[lod];
            info.dist = sourceInfo.dist;
            info.numsurfs = sourceInfo.numsurfs;
            info.surfIndex = sourceInfo.surfIndex;
            info.lod = sourceInfo.lod;

            if (lod >= source.numLods)
                continue;

            for (auto i = 0u; i < sourceInfo.numsurfs; i++)
                iw3_iw4::AddPartBits(info.partBits, model->surfs[sourceInfo.surfIndex + i].partBits);
        }

        model->numLods = source.numLods;
        model->collLod = source.collLod;
        model->flags = source.flags;
        model->contents = source.contents;
        model->radius = source.radius;
        model->memUsage = source.memUsage;
        iw3_iw4::FromBounds(source.bounds, model->mins.v, model->maxs.v);

        model->numCollSurfs = source.numCollSurfs;
        if (source.numCollSurfs > 0)
        {
            model->collSurfs = memory.Alloc<IW3::XModelCollSurf_s>(static_cast<size_t>(source.numCollSurfs));
            for (auto i = 0; i < source.numCollSurfs; i++)
            {
                const auto& sourceSurf = source.collSurfs[i];
                auto& surf = model->collSurfs[i];
                surf.numCollTris = sourceSurf.numCollTris;
                if (sourceSurf.numCollTris > 0)
                {
                    surf.collTris = memory.Alloc<IW3::XModelCollTri_s>(static_cast<size_t>(sourceSurf.numCollTris));
                    std::memcpy(surf.collTris, sourceSurf.collTris, sizeof(IW3::XModelCollTri_s) * static_cast<size_t>(sourceSurf.numCollTris));
                }
                iw3_iw4::FromBounds(sourceSurf.bounds, surf.mins, surf.maxs);
                surf.boneIdx = sourceSurf.boneIdx;
                surf.contents = sourceSurf.contents;
                surf.surfFlags = sourceSurf.surfFlags;
            }
        }

        auto physPreset = conversion.PortIsolatedDependency<IW4::AssetPhysPreset, IW3::AssetPhysPreset>(
            source.physPreset, IsolationRule{.m_max_name_length = 63u}, registration);
        if (!physPreset)
            return std::unexpected(std::format("its phys preset could not be ported: {}", physPreset.error()));
        model->physPreset = *physPreset;

        if (sourceCollmap)
        {
            auto geoms = iw3_iw4::CreatePhysGeomList(memory, *sourceCollmap);
            if (!geoms)
                return std::unexpected(
                    std::format(R"(its phys collmap "{}" can't be converted: {})", sourceCollmap->name ? sourceCollmap->name : "", geoms.error()));
            model->physGeoms = *geoms;
        }

        registration.SetAsset(model);
        return context.AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
