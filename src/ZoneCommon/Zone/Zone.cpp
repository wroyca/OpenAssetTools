#include "Zone.h"

#include "ZoneRegistry.h"

#include <unordered_set>

Zone::Zone(std::string name, const zone_priority_t priority, const GameId gameId, const GamePlatform platform)
    : m_name(std::move(name)),
      m_priority(priority),
      m_language(GameLanguage::LANGUAGE_NONE),
      m_game_id(gameId),
      m_platform(platform),
      m_pools(*this, priority),
      m_memory(std::make_unique<ZoneMemory>()),
      m_registered(false)
{
}

Zone::~Zone()
{
    if (m_registered)
    {
        ZoneRegistry::GetRegistryForGame(m_game_id)->RemoveZone(this);
    }
}

void Zone::Register()
{
    if (!m_registered)
    {
        ZoneRegistry::GetRegistryForGame(m_game_id)->AddZone(this);
        m_registered = true;
    }
}

ZoneMemory& Zone::Memory() const
{
    return *m_memory;
}

std::vector<const XAssetInfoGeneric*> Zone::UnlistedReferences() const
{
    std::vector<const XAssetInfoGeneric*> result;
    if (m_asset_list.empty())
        return result;

    const std::unordered_set<const XAssetInfoGeneric*> listed(m_asset_list.begin(), m_asset_list.end());
    for (const auto* assetInfo : m_pools)
    {
        if (assetInfo->IsReference() && !listed.contains(assetInfo))
            result.emplace_back(assetInfo);
    }

    return result;
}

std::string Zone::UnlistedReferencesName() const
{
    return m_name + "_references";
}

void Zone::Invalidate(std::string reason)
{
    if (!m_invalidation_reason)
        m_invalidation_reason = std::move(reason);
}

bool Zone::IsValid() const
{
    return !m_invalidation_reason.has_value();
}

const std::string& Zone::InvalidationReason() const
{
    static const std::string noReason;

    return m_invalidation_reason ? *m_invalidation_reason : noReason;
}
