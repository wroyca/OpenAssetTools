#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Zone/Zone.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    enum class AmmoPoolKind : std::uint8_t
    {
        AMMO,
        CLIP,
        SHARED_AMMO_CAP,
    };

    constexpr std::string_view AmmoPoolKindName(const AmmoPoolKind kind)
    {
        switch (kind)
        {
        case AmmoPoolKind::AMMO:
            return "ammo";
        case AmmoPoolKind::CLIP:
            return "clip";
        case AmmoPoolKind::SHARED_AMMO_CAP:
            return "cap";
        }
        return "unknown";
    }

    struct AmmoPoolScope
    {
        std::string m_source_game;
        std::string m_destination_zone;
        std::vector<std::string> m_namespace_zones;
    };

    struct Iw4AmmoPools
    {
        std::string m_ammo;
        std::string m_clip;
        std::string m_shared_ammo_cap;
    };

    [[nodiscard]] std::string FoldPoolName(std::string_view name);
    [[nodiscard]] std::string AmmoPoolName(const AmmoPoolScope& scope, AmmoPoolKind kind, std::string_view identity);

    [[nodiscard]] std::expected<std::string, std::string> Iw4DefinitionIdentity(const IW4::WeaponCompleteDef& weapon, std::span<const Zone* const> sourceZones);
    [[nodiscard]] std::expected<Iw4AmmoPools, std::string> Iw4AmmoPoolIdentities(const IW4::WeaponCompleteDef& weapon,
                                                                                 std::span<const Zone* const> sourceZones);
    [[nodiscard]] std::expected<Iw4AmmoPools, std::string>
        Iw4AmmoPoolNames(const IW4::WeaponCompleteDef& weapon, std::span<const Zone* const> sourceZones, const AmmoPoolScope& scope);

    [[nodiscard]] bool IsIw3NeverHeldWithoutPools(const IW3::WeaponDef& weapon);
    [[nodiscard]] std::expected<Iw4AmmoPools, std::string> Iw3AmmoPoolIdentities(const IW3::WeaponDef& weapon, std::span<const Zone* const> sourceZones);
    [[nodiscard]] std::expected<Iw4AmmoPools, std::string>
        Iw3AmmoPoolNames(const IW3::WeaponDef& weapon, std::span<const Zone* const> sourceZones, const AmmoPoolScope& scope);
} // namespace porting::iw3_iw4
