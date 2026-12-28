#pragma once

#include "Zone/ZoneTypes.h"

#include <cstdint>
#include <string>

namespace porting
{
    enum class RuntimeCapability : std::uint8_t
    {
        IW4X_SKIN_TECHNIQUE,
        IW4X_IW3_DROPPED_CLIP,
        IW4X_IW3_TRACER,
        IW4X_IW3_MISSILE_FIRE,
        IW4X_IW3_STICKINESS,
        IW4X_IW3_ADS_CROSSHAIR,
        IW4X_IW3_HIDE_TAGS,
        IW4X_IW3_REFLECTION_PROBES,
        IW4X_MIXED_LIT_SORT,
        IW4X_IW3_CHARACTER_SETS,
        IW4X_IW3_DESTRUCTIBLES,
        IW4X_IW3_SOUND_PITCH,
        IW4X_IW3_OLDSCHOOL_PICKUPS,
        IW4X_IW3_TURRET_USE,
        IW4X_IW3_GLOBAL_EFFECTS,
        IW4X_IW3_GAMMA_BLEND,
    };

    constexpr const char* RuntimeCapabilityName(const RuntimeCapability capability)
    {
        switch (capability)
        {
        case RuntimeCapability::IW4X_SKIN_TECHNIQUE:
            return "IW4x skin technique set";
        case RuntimeCapability::IW4X_IW3_DROPPED_CLIP:
            return "IW4x IW3 dropped clip";
        case RuntimeCapability::IW4X_IW3_TRACER:
            return "IW4x IW3 tracer";
        case RuntimeCapability::IW4X_IW3_MISSILE_FIRE:
            return "IW4x IW3 missile fire";
        case RuntimeCapability::IW4X_IW3_STICKINESS:
            return "IW4x IW3 stickiness";
        case RuntimeCapability::IW4X_IW3_ADS_CROSSHAIR:
            return "IW4x IW3 ADS crosshair";
        case RuntimeCapability::IW4X_IW3_HIDE_TAGS:
            return "IW4x IW3 hide tags";
        case RuntimeCapability::IW4X_IW3_REFLECTION_PROBES:
            return "IW4x IW3 reflection probes";
        case RuntimeCapability::IW4X_MIXED_LIT_SORT:
            return "IW4x material sort with and without lit techniques";
        case RuntimeCapability::IW4X_IW3_CHARACTER_SETS:
            return "IW4x IW3 character sets";
        case RuntimeCapability::IW4X_IW3_DESTRUCTIBLES:
            return "IW4x IW3 destructibles service";
        case RuntimeCapability::IW4X_IW3_SOUND_PITCH:
            return "IW4x IW3 sound pitch";
        case RuntimeCapability::IW4X_IW3_OLDSCHOOL_PICKUPS:
            return "IW4x IW3 old-school pickup removal";
        case RuntimeCapability::IW4X_IW3_TURRET_USE:
            return "IW4x IW3 turret use";
        case RuntimeCapability::IW4X_IW3_GLOBAL_EFFECTS:
            return "IW4x IW3 global effects service";
        case RuntimeCapability::IW4X_IW3_GAMMA_BLEND:
            return "IW4x IW3 gamma-space blending";
        }
        return "unknown";
    }

    enum class RuntimeSide : std::uint8_t
    {
        RENDERER,
        GAMEPLAY,
    };

    constexpr RuntimeSide RuntimeCapabilitySide(const RuntimeCapability capability)
    {
        switch (capability)
        {
        case RuntimeCapability::IW4X_IW3_DROPPED_CLIP:
        case RuntimeCapability::IW4X_IW3_MISSILE_FIRE:
        case RuntimeCapability::IW4X_IW3_STICKINESS:
        case RuntimeCapability::IW4X_IW3_CHARACTER_SETS:
        case RuntimeCapability::IW4X_IW3_DESTRUCTIBLES:
        case RuntimeCapability::IW4X_IW3_OLDSCHOOL_PICKUPS:
        case RuntimeCapability::IW4X_IW3_TURRET_USE:
        case RuntimeCapability::IW4X_IW3_GLOBAL_EFFECTS:
            return RuntimeSide::GAMEPLAY;
        default:
            return RuntimeSide::RENDERER;
        }
    }

    constexpr bool RuntimeCapabilityCheckedBeforeUse(const RuntimeCapability capability)
    {
        switch (capability)
        {
        case RuntimeCapability::IW4X_SKIN_TECHNIQUE:
        case RuntimeCapability::IW4X_MIXED_LIT_SORT:
            return false;
        default:
            return true;
        }
    }

    struct RuntimeRequirement
    {
        RuntimeCapability m_capability;
        asset_type_t m_asset_type;
        std::string m_asset_name;
    };
} // namespace porting
