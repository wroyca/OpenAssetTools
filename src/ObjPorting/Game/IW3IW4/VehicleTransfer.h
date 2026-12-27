#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <array>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace porting::iw3_iw4
{
    constexpr std::size_t IW3_VEHICLE_SOUND_COUNT = 6u;

    inline constexpr std::array<IW4::SndAliasCustom IW4::VehicleDef::*, IW3_VEHICLE_SOUND_COUNT> IW3_VEHICLE_SOUND_SLOTS{
        &IW4::VehicleDef::idleLowSnd,
        &IW4::VehicleDef::idleHighSnd,
        &IW4::VehicleDef::engineLowSnd,
        &IW4::VehicleDef::engineHighSnd,
        &IW4::VehicleDef::turretSpinSnd,
        &IW4::VehicleDef::turretStopSnd,
    };

    struct TranslatedVehicle
    {
        IW4::VehicleDef m_def;
        std::string m_turret_weapon;
        std::array<std::string, IW3_VEHICLE_SOUND_COUNT> m_sounds;
    };

    [[nodiscard]] bool IsIw3VehicleFile(std::string_view name, std::string_view contents);
    [[nodiscard]] std::string Iw3VehicleType(std::string_view name);
    [[nodiscard]] std::expected<TranslatedVehicle, std::string> TranslateIw3Vehicle(std::string_view contents);
    [[nodiscard]] std::optional<std::string> Iw3SoundBlendRefusal(const IW3::snd_alias_list_t& low, const IW3::snd_alias_list_t& high);
} // namespace porting::iw3_iw4
