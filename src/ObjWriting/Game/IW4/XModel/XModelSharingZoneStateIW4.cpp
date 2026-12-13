#include "XModelSharingZoneStateIW4.h"

using namespace IW4;

void XModelSharingZoneState::SetZone(const Zone& zone)
{
    std::unordered_map<const void*, const XModel*> loaders;
    for (const auto* assetInfo : zone.m_pools)
    {
        if (assetInfo->m_type != ASSET_TYPE_XMODEL || assetInfo->IsReference())
            continue;

        const auto* model = static_cast<const XAssetInfo<XModel>*>(assetInfo)->Asset();
        if (!model->boneNames)
            continue;

        const auto [loader, inserted] = loaders.try_emplace(model->boneNames, model);
        if (!inserted)
            m_parts_loaders.emplace(model, loader->second);
    }
}

const XModel* XModelSharingZoneState::GetPartsLoader(const XModel* model) const
{
    const auto found = m_parts_loaders.find(model);
    return found != m_parts_loaders.end() ? found->second : nullptr;
}
