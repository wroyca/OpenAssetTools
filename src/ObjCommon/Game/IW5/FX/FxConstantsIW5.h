#pragma once

#include "Game/IW5/IW5.h"

#include <type_traits>

namespace IW5::fx_constants
{
    inline const char* IMPACT_TYPE_NAMES[]{
        "bullet_small_normal",
        "bullet_small_exit",
        "bullet_large_normal",
        "bullet_large_exit",
        "bullet_explode",
        "shotgun_normal",
        "shotgun_exit",
        "shotgun_explode",
        "bullet_ap_normal",
        "bullet_ap_exit",
        "grenade_bounce",
        "knife_stick",
        "grenade_explode",
        "rocket_explode",
        "projectile_dud",
    };
    inline constexpr auto IMPACT_TYPE_COUNT = std::extent_v<decltype(IMPACT_TYPE_NAMES)>;

    inline const char* SURFACE_TYPE_NAMES[]{
        "default", "bark",    "brick",   "carpet", "cloth",   "concrete", "dirt",         "flesh",      "foliage", "glass", "grass",
        "gravel",  "ice",     "metal",   "mud",    "paper",   "plaster",  "rock",         "sand",       "snow",    "water", "wood",
        "asphalt", "ceramic", "plastic", "rubber", "cushion", "fruit",    "paintedmetal", "riotshield", "slush",
    };
    static_assert(std::extent_v<decltype(SURFACE_TYPE_NAMES)> == SURF_TYPE_COUNT);

    inline const char* FLESH_TYPE_NAMES[]{
        "flesh_body_nonfatal",
        "flesh_body_fatal",
        "flesh_head_nonfatal",
        "flesh_head_fatal",
    };
    static_assert(std::extent_v<decltype(FLESH_TYPE_NAMES)> == std::extent_v<decltype(FxImpactEntry::flesh)>);
} // namespace IW5::fx_constants
