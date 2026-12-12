#include "XModelSharingZoneStateIW3.h"

#include "Game/IW3/XModel/XModelMemUsageIW3.h"
#include "Pool/GlobalAssetPool.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ranges>
#include <vector>

using namespace IW3;

namespace
{
    using LodRef = std::pair<const XModel*, unsigned>;

    struct SharedFile
    {
        int64_t memUsage;
        std::vector<LodRef> members;
        std::vector<LodRef> counters;
    };

    std::vector<const void*> GetLodKey(const XModel& model, const unsigned lod)
    {
        const auto& lodInfo = model.lodInfo[lod];

        std::vector<const void*> key;
        key.reserve(lodInfo.numsurfs);
        for (auto surfOffset = 0u; surfOffset < lodInfo.numsurfs; surfOffset++)
        {
            const auto& surf = model.surfs[lodInfo.surfIndex + surfOffset];
            if (surf.vertList)
                key.emplace_back(surf.vertList);
            else if (surf.vertInfo.vertsBlend)
                key.emplace_back(surf.vertInfo.vertsBlend);
            else
                key.emplace_back(surf.verts0);
        }

        return key;
    }
} // namespace

void XModelSharingZoneState::SetZone(const Zone& zone)
{
    std::map<const void*, SharedFile> partsFiles;
    std::map<std::vector<const void*>, SharedFile> surfsFiles;
    std::unordered_map<const XModel*, int64_t> uncounted;
    for (const auto* assetInfo : zone.m_pools)
    {
        if (assetInfo->m_type != ASSET_TYPE_XMODEL || assetInfo->IsReference())
            continue;

        const auto* model = static_cast<const XAssetInfo<XModel>*>(assetInfo)->Asset();
        if (!model->surfs || !model->boneNames)
            continue;

        uncounted[model] = model->memUsage - static_cast<int64_t>(xmodel_mem_usage::ModelMemUsage(model->numBones));

        auto& partsFile = partsFiles[model->boneNames];
        partsFile.memUsage = static_cast<int64_t>(xmodel_mem_usage::PartsMemUsage(model->numBones, model->numRootBones));
        partsFile.members.emplace_back(model, 0u);

        for (auto lod = 0u; lod < model->numLods; lod++)
        {
            const auto& lodInfo = model->lodInfo[lod];
            auto& surfsFile = surfsFiles[GetLodKey(*model, lod)];
            surfsFile.memUsage = static_cast<int64_t>(xmodel_mem_usage::SurfsMemUsage(&model->surfs[lodInfo.surfIndex], lodInfo.numsurfs));
            surfsFile.members.emplace_back(model, lod);
        }
    }

    std::vector<std::pair<SharedFile*, bool>> undecided;
    const auto settle = [this, &uncounted, &undecided](SharedFile& file, const bool isParts)
    {
        const auto& loader = file.members.front();
        if (std::ranges::any_of(file.members,
                                [&loader](const LodRef& member)
                                {
                                    return member.first != loader.first;
                                }))
        {
            undecided.emplace_back(&file, isParts);
            return;
        }

        uncounted[loader.first] -= file.memUsage;
        file.counters.emplace_back(loader);
        for (const auto& member : file.members | std::views::drop(1))
            m_surfs_loaders.emplace(member, loader);
    };

    for (auto& partsFile : partsFiles | std::views::values)
        settle(partsFile, true);
    for (auto& surfsFile : surfsFiles | std::views::values)
        settle(surfsFile, false);

    for (auto changed = true; changed;)
    {
        changed = false;
        for (auto it = undecided.begin(); it != undecided.end();)
        {
            const auto& [file, isParts] = *it;

            const LodRef* loader = nullptr;
            auto candidates = 0u;
            for (const auto& member : file->members)
            {
                if (uncounted[member.first] >= file->memUsage && (!loader || loader->first != member.first))
                {
                    loader = &member;
                    candidates++;
                }
            }

            if (candidates != 1)
            {
                ++it;
                continue;
            }

            uncounted[loader->first] -= file->memUsage;
            file->counters.emplace_back(*loader);
            for (const auto& member : file->members)
            {
                if (member == *loader)
                    continue;

                if (isParts)
                    m_parts_loaders.emplace(member.first, loader->first);
                else
                    m_surfs_loaders.emplace(member, *loader);
            }

            it = undecided.erase(it);
            changed = true;
        }
    }

    for (const auto& [file, isParts] : undecided)
    {
        for (const auto& member : file->members)
        {
            if (std::ranges::none_of(file->counters,
                                     [&member](const LodRef& counter)
                                     {
                                         return counter.first == member.first;
                                     }))
            {
                uncounted[member.first] -= file->memUsage;
                file->counters.emplace_back(member);
            }
        }
    }

    std::vector<const XModel*> referenced;
    const auto* globalPools = GameGlobalAssetPools::GetGlobalPoolsForGame(zone.m_game_id);
    for (const auto* assetInfo : zone.m_pools)
    {
        if (assetInfo->m_type != ASSET_TYPE_XMODEL || !assetInfo->IsReference())
            continue;

        const auto* other = globalPools->GetAsset(ASSET_TYPE_XMODEL, assetInfo->ReferencedAssetName());
        if (other && other->m_zone && other->m_zone != &zone)
        {
            const auto* model = static_cast<const XAssetInfo<XModel>*>(other)->Asset();
            if (model->surfs && model->boneNames)
                referenced.emplace_back(model);
        }
    }

    if (referenced.empty())
        return;

    const auto sameSurfs = [](const XModel& lhs, const unsigned lhsLod, const XModel& rhs, const unsigned rhsLod)
    {
        const auto& lhsInfo = lhs.lodInfo[lhsLod];
        const auto& rhsInfo = rhs.lodInfo[rhsLod];
        if (lhsInfo.numsurfs != rhsInfo.numsurfs)
            return false;

        for (auto surfOffset = 0u; surfOffset < lhsInfo.numsurfs; surfOffset++)
        {
            const auto& lhsSurf = lhs.surfs[lhsInfo.surfIndex + surfOffset];
            const auto& rhsSurf = rhs.surfs[rhsInfo.surfIndex + surfOffset];
            if (lhsSurf.vertCount != rhsSurf.vertCount || lhsSurf.triCount != rhsSurf.triCount || !lhsSurf.verts0 != !rhsSurf.verts0
                || !lhsSurf.triIndices != !rhsSurf.triIndices)
                return false;
            if (lhsSurf.verts0 && std::memcmp(lhsSurf.verts0, rhsSurf.verts0, sizeof(GfxPackedVertex) * lhsSurf.vertCount) != 0)
                return false;
            if (lhsSurf.triIndices && std::memcmp(lhsSurf.triIndices, rhsSurf.triIndices, sizeof(XSurfaceTri16) * lhsSurf.triCount) != 0)
                return false;
        }

        return true;
    };

    const auto sameParts = [](const XModel& lhs, const XModel& rhs)
    {
        if (lhs.numBones != rhs.numBones || lhs.numRootBones != rhs.numRootBones)
            return false;

        const auto childCount = static_cast<size_t>(lhs.numBones - lhs.numRootBones);
        return (childCount == 0u || (lhs.quats && rhs.quats && std::memcmp(lhs.quats, rhs.quats, sizeof(XModelQuat) * childCount) == 0))
               && (childCount == 0u || (lhs.trans && rhs.trans && std::memcmp(lhs.trans, rhs.trans, sizeof(float) * 4u * childCount) == 0));
    };

    struct Candidate
    {
        SharedFile* file;
        bool isParts;
        LodRef counter;
        LodRef found;
    };

    std::map<const XModel*, std::vector<Candidate>> candidates;
    const auto findCandidates = [&uncounted, &referenced, &sameSurfs, &sameParts, &candidates](SharedFile& file, const bool isParts)
    {
        for (const auto& counter : file.counters)
        {
            if (uncounted[counter.first] >= 0)
                continue;

            for (const auto* other : referenced)
            {
                if (isParts && sameParts(*counter.first, *other))
                {
                    candidates[counter.first].emplace_back(&file, isParts, counter, LodRef(other, 0u));
                    break;
                }

                auto found = false;
                for (auto lod = 0u; !isParts && lod < other->numLods; lod++)
                {
                    if (sameSurfs(*counter.first, counter.second, *other, lod))
                    {
                        candidates[counter.first].emplace_back(&file, isParts, counter, LodRef(other, lod));
                        found = true;
                        break;
                    }
                }

                if (found)
                    break;
            }
        }
    };

    for (auto& partsFile : partsFiles | std::views::values)
        findCandidates(partsFile, true);
    for (auto& surfsFile : surfsFiles | std::views::values)
        findCandidates(surfsFile, false);

    for (const auto& [model, modelCandidates] : candidates)
    {
        if (modelCandidates.size() > 16u)
            continue;

        const auto missing = -uncounted[model];
        for (auto subset = 1u; subset < 1u << modelCandidates.size(); subset++)
        {
            int64_t sum = 0;
            for (auto index = 0u; index < modelCandidates.size(); index++)
            {
                if (subset & 1u << index)
                    sum += modelCandidates[index].file->memUsage;
            }

            if (sum != missing)
                continue;

            for (auto index = 0u; index < modelCandidates.size(); index++)
            {
                if (!(subset & 1u << index))
                    continue;

                const auto& candidate = modelCandidates[index];
                if (candidate.isParts)
                    m_parts_loaders[model] = candidate.found.first;
                else
                    m_surfs_loaders[candidate.counter] = candidate.found;
            }

            uncounted[model] = 0;
            break;
        }
    }
}

const XModel* XModelSharingZoneState::GetPartsLoader(const XModel* model) const
{
    const auto found = m_parts_loaders.find(model);
    return found != m_parts_loaders.end() ? found->second : nullptr;
}

const std::pair<const XModel*, unsigned>* XModelSharingZoneState::GetSurfsLoader(const XModel* model, const unsigned lod) const
{
    const auto found = m_surfs_loaders.find(LodRef(model, lod));
    return found != m_surfs_loaders.end() ? &found->second : nullptr;
}
