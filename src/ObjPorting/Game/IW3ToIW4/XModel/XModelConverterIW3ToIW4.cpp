#include "XModelConverterIW3ToIW4.h"

#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/WorldModelTransfer.h"
#include "Game/IW3IW4/XModel/PhysicsTransfer.h"
#include "Game/IW3IW4/XModel/XModelTransfer.h"

#include <cstring>
#include <format>

namespace
{
    using namespace porting;

    static_assert(sizeof(IW3::XModelQuat) == sizeof(IW4::XModelQuat));
    static_assert(sizeof(IW3::DObjAnimMat) == sizeof(IW4::DObjAnimMat));
    static_assert(sizeof(IW3::XModelCollTri_s) == sizeof(IW4::XModelCollTri_s));

    bool DrawsReflexSight(const IW3::Material& material)
    {
        if (!material.techniqueSet || !material.techniqueSet->name)
            return false;
        const auto* name = material.techniqueSet->name[0] == ',' ? material.techniqueSet->name + 1 : material.techniqueSet->name;
        const auto* family = iw3_iw4::FindIw3LitFamily(name);
        return family && family->m_shading == iw3_iw4::LitShading::REFLEX_SIGHT;
    }

    std::optional<std::string> ValidateModel(const IW3::XModel& source)
    {
        if (auto error = iw3_iw4::ValidateSkeleton(source))
            return error;

        if (source.numLods < 1u || source.numLods > std::extent_v<decltype(source.lodInfo)>)
            return std::format("it has {} lods", source.numLods);

        if (source.collLod < -1 || source.collLod >= static_cast<int>(source.numLods))
            return std::format("its collision lod {} is not one of its {} lods", source.collLod, source.numLods);

        if (source.numsurfs > 0u && (!source.surfs || !source.materialHandles))
            return std::format("it has {} surfaces but no surface or material array", source.numsurfs);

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

        auto surfIndex = 0u;
        for (auto lod = 0u; lod < source.numLods; lod++)
        {
            const auto& lodInfo = source.lodInfo[lod];
            if (lodInfo.surfIndex != surfIndex)
                return std::format("lod {} starts at surface {} instead of {}", lod, lodInfo.surfIndex, surfIndex);
            surfIndex += lodInfo.numsurfs;
        }

        if (surfIndex != source.numsurfs)
            return std::format("its lods hold {} surfaces but it has {} surfaces", surfIndex, source.numsurfs);

        for (auto i = 0u; i < source.numsurfs; i++)
        {
            if (auto error = iw3_iw4::ValidateSurface(source.surfs[i], source.numBones))
                return std::format("surface {}: {}", i, *error);
        }

        return std::nullopt;
    }
} // namespace

namespace porting::iw3_to_iw4
{
    std::expected<XAssetInfo<IW4::XModel>*, std::string> XModelConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::XModel>& sourceAsset,
                                                                                               ConversionContext& conversion) const
    {
        const auto& destinationName = conversion.GetDestinationName();
        auto& context = conversion.GetCreationContext();
        auto& destinationZone = conversion.GetDestinationZone();
        auto& memory = destinationZone.Memory();
        const auto& source = *sourceAsset.Asset();

        if (auto error = ValidateModel(source))
            return std::unexpected(std::move(*error));

        if (source.physGeoms)
        {
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_PHYSCOLLMAP, destinationName))
                return std::unexpected(std::format("its phys collmap can't be created: {}", *error));
        }

        AssetRegistration<IW4::AssetXModel> registration(destinationName);
        auto* model = memory.Alloc<IW4::XModel>();
        model->name = memory.Dup(destinationName.c_str());
        model->numBones = source.numBones;
        model->numRootBones = source.numRootBones;
        model->numsurfs = source.numsurfs;
        model->lodRampType = source.lodRampType;
        model->scale = 1.0f;

        auto boneNames = iw3_iw4::TranslateBoneNames<IW4::ScriptString>(source.boneNames, source.numBones, *sourceAsset.m_zone, destinationZone, registration);
        if (!boneNames)
            return std::unexpected(std::move(boneNames).error());
        model->boneNames = *boneNames;

        const auto nonRootBones = static_cast<size_t>(source.numBones - source.numRootBones);
        if (nonRootBones > 0u)
        {
            model->parentList = memory.Alloc<unsigned char>(nonRootBones);
            std::memcpy(model->parentList, source.parentList, nonRootBones);
            model->quats = memory.Alloc<IW4::XModelQuat>(nonRootBones);
            std::memcpy(model->quats, source.quats, sizeof(IW4::XModelQuat) * nonRootBones);
            model->trans = memory.Alloc<float>(nonRootBones * 3u);
            std::memcpy(model->trans, source.trans, sizeof(float) * 3u * nonRootBones);
        }

        if (source.numBones > 0u)
        {
            if (source.partClassification)
            {
                model->partClassification = memory.Alloc<unsigned char>(source.numBones);
                std::memcpy(model->partClassification, source.partClassification, source.numBones);
            }

            model->baseMat = memory.Alloc<IW4::DObjAnimMat>(source.numBones);
            std::memcpy(model->baseMat, source.baseMat, sizeof(IW4::DObjAnimMat) * source.numBones);

            model->boneInfo = memory.Alloc<IW4::XBoneInfo>(source.numBones);
            for (auto i = 0u; i < source.numBones; i++)
            {
                const auto& sourceInfo = source.boneInfo[i];
                auto& info = model->boneInfo[i];
                iw3_iw4::ToBounds(sourceInfo.bounds[0].v, sourceInfo.bounds[1].v, info.bounds);
                info.radiusSquared = sourceInfo.radiusSquared;
            }
        }

        auto* surfaces = source.numsurfs > 0u ? memory.Alloc<IW4::XSurface>(source.numsurfs) : nullptr;
        if (source.numsurfs > 0u)
            model->materialHandles = memory.Alloc<IW4::Material*>(source.numsurfs);

        for (auto i = 0u; i < source.numsurfs; i++)
        {
            if (auto error = iw3_iw4::CopySurface(memory, surfaces[i], source.surfs[i], iw3_iw4::MissingCollisionTrees::KEEP))
                return std::unexpected(std::format("surface {}: {}", i, *error));

            const auto* sourceMaterial = source.materialHandles[i];
            if (!sourceMaterial)
                return std::unexpected(std::format("surface {} has no material", i));

            auto material =
                conversion.PortIsolatedDependency<IW3::AssetMaterial, IW4::AssetMaterial>(sourceMaterial, iw3_iw4::MaterialIsolation(), registration);
            if (!material)
                return std::unexpected(std::format(R"(the material "{}" of surface {} could not be ported: {})",
                                                   sourceMaterial->info.name ? sourceMaterial->info.name : "",
                                                   i,
                                                   material.error()));
            model->materialHandles[i] = *material;

            if (DrawsReflexSight(*sourceMaterial))
            {
                auto& surface = surfaces[i];
                for (auto v = 0u; v < surface.vertCount; v++)
                {
                    auto& vertex = surface.verts0[v];
                    if (vertex.binormalSign == 1.0f)
                        continue;
                    if (vertex.binormalSign != -1.0f)
                        return std::unexpected(std::format(
                            R"(surface {} draws the reflex sight material "{}" with binormal sign {} at vertex {}, which IW4's reflex sight shader doesn't read)",
                            i,
                            sourceMaterial->info.name,
                            vertex.binormalSign,
                            v));

                    for (auto component = 0u; component < 3u; component++)
                    {
                        const auto packed = static_cast<unsigned char>(vertex.normal.array[component]);
                        if (packed == 255u)
                            return std::unexpected(std::format(
                                R"(surface {} draws the reflex sight material "{}" with binormal sign -1 at vertex {}, whose normal can't be negated in its packed form)",
                                i,
                                sourceMaterial->info.name,
                                v));
                        vertex.normal.array[component] = static_cast<char>(254u - packed);
                    }
                    vertex.binormalSign = 1.0f;
                }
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

            auto* modelSurfs = memory.Alloc<IW4::XModelSurfs>();
            modelSurfs->name = memory.Dup(std::format("{}_lod{}", destinationName, lod).c_str());
            modelSurfs->numsurfs = sourceInfo.numsurfs;
            if (sourceInfo.numsurfs > 0u)
            {
                modelSurfs->surfs = &surfaces[sourceInfo.surfIndex];
                for (auto i = 0u; i < sourceInfo.numsurfs; i++)
                    iw3_iw4::AddPartBits(modelSurfs->partBits, modelSurfs->surfs[i].partBits);
            }

            info.modelSurfs = modelSurfs;
        }

        model->numLods = static_cast<unsigned char>(source.numLods);
        model->collLod = static_cast<char>(source.collLod);
        model->flags = source.flags;
        model->contents = source.contents;
        model->radius = source.radius;
        model->memUsage = source.memUsage;
        iw3_iw4::ToBounds(source.mins.v, source.maxs.v, model->bounds);

        model->numCollSurfs = source.numCollSurfs;
        if (source.numCollSurfs > 0)
        {
            model->collSurfs = memory.Alloc<IW4::XModelCollSurf_s>(static_cast<size_t>(source.numCollSurfs));
            for (auto i = 0; i < source.numCollSurfs; i++)
            {
                const auto& sourceSurf = source.collSurfs[i];
                auto& surf = model->collSurfs[i];
                surf.numCollTris = sourceSurf.numCollTris;
                if (sourceSurf.numCollTris > 0)
                {
                    surf.collTris = memory.Alloc<IW4::XModelCollTri_s>(static_cast<size_t>(sourceSurf.numCollTris));
                    std::memcpy(surf.collTris, sourceSurf.collTris, sizeof(IW4::XModelCollTri_s) * static_cast<size_t>(sourceSurf.numCollTris));
                }
                iw3_iw4::ToBounds(sourceSurf.mins, sourceSurf.maxs, surf.bounds);
                surf.boneIdx = sourceSurf.boneIdx;
                surf.contents = sourceSurf.contents;
                surf.surfFlags = sourceSurf.surfFlags;
            }
        }

        auto physPreset = conversion.PortIsolatedDependency<IW3::AssetPhysPreset, IW4::AssetPhysPreset>(
            source.physPreset, IsolationRule{.m_max_name_length = 63u}, registration);
        if (!physPreset)
            return std::unexpected(std::format("its phys preset could not be ported: {}", physPreset.error()));
        model->physPreset = *physPreset;

        if (source.physGeoms)
        {
            auto collmap = iw3_iw4::CreatePhysCollmap(memory, *source.physGeoms, destinationName);
            if (!collmap)
                return std::unexpected(std::move(collmap).error());

            auto collmapAsset = conversion.AddOutput(destinationName, AssetRegistration<IW4::AssetPhysCollMap>(destinationName, *collmap));
            if (!collmapAsset)
                return std::unexpected(std::format("its phys collmap could not be added: {}", collmapAsset.error()));

            registration.AddDependency(*collmapAsset);
            model->physCollmap = *collmap;
        }

        registration.SetAsset(model);
        return context.AddAsset(std::move(registration));
    }
} // namespace porting::iw3_to_iw4
