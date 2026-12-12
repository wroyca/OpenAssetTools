#include "XModelSharingZoneStateIW3.h"

#include "Game/IW3/XModel/XModelMemUsageIW3.h"

#include <cstdint>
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
    };

    // Return the data that tells the lod's surfaces apart: the vertex lists
    // of rigid surfaces come from the file and are never shared otherwise.
    // Skinned surfaces don't have them, and their vertices may also be shared
    // by models that only have the same ones, which the memUsage sorts out.
    std::vector<const void*> GetLodKey(const XModel& model, const unsigned lod)
    {
        const auto& lodInfo = model.lodInfo[lod];

        std::vector<const void*> key;
        key.reserve(lodInfo.numsurfs);
        for (auto surfOffset = 0u; surfOffset < lodInfo.numsurfs; surfOffset++)
        {
            const auto& surf = model.surfs[lodInfo.surfIndex + surfOffset];
            key.emplace_back(surf.vertList ? static_cast<const void*>(surf.vertList) : static_cast<const void*>(surf.verts0));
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

    // Find the model that read each file: the one that counted it. A file
    // only one model could have counted belongs to that model, and taking
    // what it counts off often leaves just one for another file, so we go
    // round until nothing changes. A file we can't decide is left to each
    // of its models, which is right for ones that only look shared.
    //
    std::vector<std::pair<SharedFile*, bool>> undecided;
    for (auto& partsFile : partsFiles | std::views::values)
    {
        if (partsFile.members.size() > 1)
            undecided.emplace_back(&partsFile, true);
    }
    for (auto& surfsFile : surfsFiles | std::views::values)
    {
        if (surfsFile.members.size() > 1)
            undecided.emplace_back(&surfsFile, false);
    }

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
                if (uncounted[member.first] >= file->memUsage)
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
