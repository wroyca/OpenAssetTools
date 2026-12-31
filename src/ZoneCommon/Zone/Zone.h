#pragma once

#include "Game/GameLanguage.h"
#include "Game/IGame.h"
#include "Pool/AssetPool.h"
#include "Zone/ZoneTypes.h"
#include "ZoneMemory.h"
#include "ZoneScriptStrings.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class Zone
{
public:
    Zone(std::string name, zone_priority_t priority, GameId gameId, GamePlatform platform);
    ~Zone();
    Zone(const Zone& other) = delete;
    Zone(Zone&& other) noexcept = delete;
    Zone& operator=(const Zone& other) = delete;
    Zone& operator=(Zone&& other) noexcept = delete;

    void Register();

    [[nodiscard]] ZoneMemory& Memory() const;

    [[nodiscard]] std::vector<const XAssetInfoGeneric*> UnlistedReferences() const;

    [[nodiscard]] std::string UnlistedReferencesName() const;

    void Invalidate(std::string reason);
    [[nodiscard]] bool IsValid() const;
    [[nodiscard]] const std::string& InvalidationReason() const;

    std::string m_name;
    zone_priority_t m_priority;
    GameLanguage m_language;
    GameId m_game_id;
    GamePlatform m_platform;
    ZoneScriptStrings m_script_strings;
    ZoneAssetPools m_pools;

    std::vector<XAssetInfoGeneric*> m_asset_list;

    std::vector<std::uint8_t> m_timestamp;
    std::vector<std::uint8_t> m_signature;
    std::unordered_map<std::string, std::string> m_script_draws;

private:
    std::unique_ptr<ZoneMemory> m_memory;

    bool m_registered;
    std::optional<std::string> m_invalidation_reason;
};
