#pragma once

#include "Game/IW4/IW4.h"
#include "Porting/DestinationStock.h"
#include "Zone/Zone.h"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    inline constexpr auto IW4X_SKIN_TECHSET = "mc_l_sm_skin_r0c0n0s0";
    inline constexpr auto IW4X_SKIN_BASE_TECHSET = "mc_l_sm_r0c0n0s0";
    inline constexpr auto IW4X_STOCK_ZONE = "iw4x";
    inline constexpr std::array IW4X_RUNTIME_CAPABILITIES{RuntimeCapability::IW4X_SKIN_TECHNIQUE,
                                                          RuntimeCapability::IW4X_IW3_DROPPED_CLIP,
                                                          RuntimeCapability::IW4X_IW3_TRACER,
                                                          RuntimeCapability::IW4X_IW3_MISSILE_FIRE,
                                                          RuntimeCapability::IW4X_IW3_STICKINESS,
                                                          RuntimeCapability::IW4X_IW3_ADS_CROSSHAIR,
                                                          RuntimeCapability::IW4X_IW3_HIDE_TAGS,
                                                          RuntimeCapability::IW4X_IW3_REFLECTION_PROBES,
                                                          RuntimeCapability::IW4X_MIXED_LIT_SORT,
                                                          RuntimeCapability::IW4X_IW3_CHARACTER_SETS,
                                                          RuntimeCapability::IW4X_IW3_DESTRUCTIBLES,
                                                          RuntimeCapability::IW4X_IW3_SOUND_PITCH,
                                                          RuntimeCapability::IW4X_IW3_OLDSCHOOL_PICKUPS,
                                                          RuntimeCapability::IW4X_IW3_TURRET_USE,
                                                          RuntimeCapability::IW4X_IW3_GLOBAL_EFFECTS,
                                                          RuntimeCapability::IW4X_IW3_GAMMA_BLEND};

    inline std::vector<RuntimeCapability> Iw4xRuntimeCapabilities()
    {
        return {IW4X_RUNTIME_CAPABILITIES.begin(), IW4X_RUNTIME_CAPABILITIES.end()};
    }

    [[nodiscard]] std::expected<std::optional<std::vector<std::uint32_t>>, std::string> ScaleProbeByEnvMapW(std::span<const std::uint32_t> program);
    [[nodiscard]] std::expected<std::string, std::string> Iw4xSkinName(const char* name);
    [[nodiscard]] std::expected<std::unique_ptr<Zone>, std::string> CreateIw4xStockZone(const DestinationStock& stock);
} // namespace porting::iw3_iw4
