#include "XModelConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/WorldModelTransfer.h"
#include "Game/IW3IW4/XModel/PhysicsTransfer.h"
#include "Game/IW3IW4/XModel/XModelTransfer.h"
#include "Game/IW4/XModel/XModelBaseMatIW4.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <vector>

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

    constexpr auto VIEW_RIG_REFERENCE = "viewmodel_base_viewhands";

    template<typename ScriptString_t> std::vector<std::string> BoneNamesOf(const Zone& zone, const ScriptString_t* names, const unsigned count)
    {
        std::vector<std::string> result;
        result.reserve(count);
        for (auto i = 0u; i < count; i++)
            result.emplace_back(names[i] < zone.m_script_strings.Count() ? zone.m_script_strings[names[i]] : std::string());
        return result;
    }

    std::optional<unsigned> FindBone(const std::vector<std::string>& names, const std::string& name)
    {
        const auto found = std::ranges::find(names, name);
        if (found == names.end())
            return std::nullopt;
        return static_cast<unsigned>(found - names.begin());
    }

    bool IsViewRig(const std::vector<std::string>& names, const unsigned numRootBones)
    {
        return numRootBones == 1u && !names.empty() && names[0] == "tag_view" && FindBone(names, "tag_torso") && FindBone(names, "j_wrist_le")
               && FindBone(names, "j_wrist_ri");
    }

    std::set<unsigned> WeightedBones(const IW3::XModel& model)
    {
        std::set<unsigned> result;
        for (auto s = 0u; s < model.numsurfs; s++)
        {
            const auto& surface = model.surfs[s];
            auto word = 0uz;
            for (auto influences = 0u; influences < 4u; influences++)
            {
                for (auto vertex = 0; vertex < surface.vertInfo.vertCount[influences]; vertex++)
                {
                    for (auto bone = 0u; bone <= influences; bone++)
                    {
                        result.emplace(surface.vertInfo.vertsBlend[word] / iw3_iw4::SKELETON_MATRIX_SIZE);
                        word += bone == 0u ? 1u : 2u;
                    }
                }
            }
            for (auto i = 0u; i < surface.vertListCount; i++)
                result.emplace(surface.vertList[i].boneOffset / iw3_iw4::SKELETON_MATRIX_SIZE);
        }
        return result;
    }

    struct BonePlacement
    {
        IW4::XModelQuat m_quat;
        float m_trans[3];
    };

    BonePlacement PlacementOf(const IW4::DObjAnimMat& parent, const IW4::DObjAnimMat& bone, const IW4::XModelQuat& quat)
    {
        BonePlacement placement{.m_quat = quat, .m_trans = {}};
        IW4::xmodel_base_mat::FindLinkerBoneTrans(parent, bone, placement.m_trans);
        return placement;
    }

    bool SamePlacement(const BonePlacement& a, const BonePlacement& b)
    {
        for (auto i = 0u; i < 4u; i++)
        {
            if (std::abs(a.m_quat.v[i] - b.m_quat.v[i]) > 1)
                return false;
        }
        for (auto i = 0u; i < 3u; i++)
        {
            if (std::abs(a.m_trans[i] - b.m_trans[i]) > 0.01f)
                return false;
        }
        return true;
    }

    std::optional<std::string>
        ConformViewRig(ConversionContext& conversion, const XAssetInfo<IW3::XModel>& sourceAsset, IW4::XModel& model, GenericAssetRegistration& registration)
    {
        const auto& source = *sourceAsset.Asset();
        auto names = BoneNamesOf(*sourceAsset.m_zone, source.boneNames, source.numBones);
        if (!IsViewRig(names, source.numRootBones))
            return std::nullopt;

        const auto stock = conversion.FindDestinationStock(IW4::ASSET_TYPE_XMODEL, VIEW_RIG_REFERENCE);
        if (stock.empty())
            return std::format(
                R"(it is a view rig, and no zone of the destination stock contains IW4 xmodel "{}", the rig IW4's viewmodel animations are made for)",
                VIEW_RIG_REFERENCE);
        const auto& referenceInfo = *stock.front();
        const auto& reference = *static_cast<const IW4::XModel*>(referenceInfo.m_ptr);
        const auto referenceNames = BoneNamesOf(*referenceInfo.m_zone, reference.boneNames, reference.numBones);
        if (!FindBone(referenceNames, "tag_view") || !FindBone(referenceNames, "j_wrist_le") || !FindBone(referenceNames, "j_wrist_ri"))
            return std::format(R"(it is a view rig, and the destination's "{}" is not one)", VIEW_RIG_REFERENCE);
        const auto weighted = WeightedBones(source);

        const auto roots = static_cast<unsigned>(model.numRootBones);
        const auto nonRoot = static_cast<size_t>(model.numBones - roots);
        std::vector<IW4::ScriptString> boneNames(model.boneNames, model.boneNames + model.numBones);
        std::vector<unsigned char> parents(model.parentList, model.parentList + nonRoot);
        std::vector<IW4::XModelQuat> quats(model.quats, model.quats + nonRoot);
        std::vector<float> trans(model.trans, model.trans + nonRoot * 3u);
        std::vector<unsigned char> classes;
        if (model.partClassification)
            classes.assign(model.partClassification, model.partClassification + model.numBones);
        std::vector<IW4::DObjAnimMat> mats(model.baseMat, model.baseMat + model.numBones);
        std::vector<IW4::XBoneInfo> infos(model.boneInfo, model.boneInfo + model.numBones);
        std::vector<std::optional<BonePlacement>> placements(model.numBones);
        const auto nulledTrans = std::ranges::all_of(trans,
                                                     [](const float value)
                                                     {
                                                         return value == 0.0f;
                                                     });

        const auto parentOf = [roots, &parents](const unsigned bone)
        {
            return bone - parents[bone - roots];
        };

        for (auto r = static_cast<unsigned>(reference.numRootBones); r < reference.numBones; r++)
        {
            const auto referenceLocal = r - reference.numRootBones;
            const auto referenceParent = r - reference.parentList[referenceLocal];
            const auto target = PlacementOf(reference.baseMat[referenceParent], reference.baseMat[r], reference.quats[referenceLocal]);
            const auto parent = FindBone(names, referenceNames[referenceParent]);

            if (const auto bone = FindBone(names, referenceNames[r]))
            {
                if (*bone < roots || *bone >= source.numBones || !parent || parentOf(*bone) != *parent || weighted.contains(*bone))
                    continue;
                if (SamePlacement(PlacementOf(mats[*parent], mats[*bone], quats[*bone - roots]), target))
                    continue;
                placements[*bone] = target;
                continue;
            }

            if (!parent)
                continue;
            const auto index = static_cast<unsigned>(names.size());
            if (index >= 255u || index - *parent > 255u)
                return std::format(R"(it is a view rig, and the tag "{}" IW4's viewmodel animations drive doesn't fit its {} bones)", referenceNames[r], index);

            const auto name = conversion.GetDestinationZone().m_script_strings.AddOrGetScriptString(referenceNames[r]);
            registration.AddScriptString(name);
            names.emplace_back(referenceNames[r]);
            boneNames.emplace_back(static_cast<IW4::ScriptString>(name));
            parents.emplace_back(static_cast<unsigned char>(index - *parent));
            quats.emplace_back(target.m_quat);
            trans.insert(trans.end(), {0.0f, 0.0f, 0.0f});
            if (model.partClassification)
                classes.emplace_back(0u);
            mats.emplace_back();
            infos.emplace_back();
            placements.emplace_back(target);
        }

        if (std::ranges::none_of(placements,
                                 [](const std::optional<BonePlacement>& placement)
                                 {
                                     return placement.has_value();
                                 }))
            return std::nullopt;

        std::vector<bool> moved(names.size(), false);
        for (auto bone = roots; bone < names.size(); bone++)
        {
            const auto parent = parentOf(bone);
            if (!placements[bone] && !moved[parent])
                continue;
            moved[bone] = true;
            const auto local = bone - roots;
            auto placement = placements[bone] ? *placements[bone] : PlacementOf(model.baseMat[parent], model.baseMat[bone], quats[local]);
            quats[local] = placement.m_quat;
            if (!nulledTrans)
                std::ranges::copy(placement.m_trans, trans.begin() + static_cast<std::ptrdiff_t>(local * 3u));
            mats[bone] = IW4::xmodel_base_mat::LinkerBoneBaseMat(mats[parent], placement.m_quat, placement.m_trans);
        }

        auto& memory = conversion.GetDestinationZone().Memory();
        const auto count = names.size();
        model.numBones = static_cast<unsigned char>(count);
        model.boneNames = memory.Alloc<IW4::ScriptString>(count);
        std::ranges::copy(boneNames, model.boneNames);
        model.parentList = memory.Alloc<unsigned char>(parents.size());
        std::ranges::copy(parents, model.parentList);
        model.quats = memory.Alloc<IW4::XModelQuat>(quats.size());
        std::ranges::copy(quats, model.quats);
        model.trans = memory.Alloc<float>(trans.size());
        std::ranges::copy(trans, model.trans);
        if (model.partClassification)
        {
            model.partClassification = memory.Alloc<unsigned char>(count);
            std::ranges::copy(classes, model.partClassification);
        }
        model.baseMat = memory.Alloc<IW4::DObjAnimMat>(count);
        std::ranges::copy(mats, model.baseMat);
        model.boneInfo = memory.Alloc<IW4::XBoneInfo>(count);
        std::ranges::copy(infos, model.boneInfo);
        return std::nullopt;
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

        if (auto error = ConformViewRig(conversion, sourceAsset, *model, registration))
            return std::unexpected(std::move(*error));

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
            source.physPreset, IsolationOf(iw3_iw4::PhysPresetNaming()), registration);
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

    std::vector<DependencyIdentity> XModelConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_MATERIAL)
            return {Isolated(iw3_iw4::MaterialNaming())};
        if (dependencyType == IW3::ASSET_TYPE_PHYSPRESET)
            return {Isolated(iw3_iw4::PhysPresetNaming())};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
