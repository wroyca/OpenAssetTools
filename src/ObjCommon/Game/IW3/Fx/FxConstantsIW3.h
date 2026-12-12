#pragma once

#include "Game/IW3/IW3.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace IW3::fx_constants
{
    inline const char* ELEM_TYPE_NAMES[]{
        "billboardSprite",
        "orientedSprite",
        "tail",
        "trail",
        "cloud",
        "model",
        "light",
        "spotLight",
        "sound",
        "decal",
        "runner",
    };
    static_assert(std::extent_v<decltype(ELEM_TYPE_NAMES)> == FX_ELEM_TYPE_COUNT);

    struct ElemFlag
    {
        const char* name;
        uint32_t mask;
    };

    inline constexpr ElemFlag ELEM_FLAGS[]{
        {"spawnRelative",         0x2u       },
        {"spawnFrustumCull",      0x4u       },
        {"runnerUsesRandRot",     0x8u       },
        {"useCollision",          0x100u     },
        {"dieOnTouch",            0x200u     },
        {"drawPastFog",           0x400u     },
        {"drawWithViewModel",     0x800u     },
        {"blocksSight",           0x1000u    },
        {"hasVelocityGraphLocal", 0x1000000u },
        {"hasVelocityGraphWorld", 0x2000000u },
        {"hasGravity",            0x4000000u },
        {"modelUsesPhysics",      0x8000000u },
        {"nonUniformScale",       0x10000000u},
    };

    inline constexpr uint32_t ELEM_SPAWN_OFFSET_MASK = 0x30u;
    inline constexpr uint32_t ELEM_SPAWN_OFFSET_SHIFT = 4u;
    inline const char* ELEM_SPAWN_OFFSET_NAMES[]{"none", "sphere", "cylinder"};

    inline constexpr uint32_t ELEM_RUN_RELATIVE_MASK = 0xC0u;
    inline constexpr uint32_t ELEM_RUN_RELATIVE_SHIFT = 6u;
    inline const char* ELEM_RUN_RELATIVE_NAMES[]{"world", "spawn", "effect", "offset"};

    inline constexpr unsigned char ATLAS_START_MASK = 0x3u;
    inline const char* ATLAS_START_NAMES[]{"fixed", "random", "indexed"};
    inline constexpr unsigned char ATLAS_PLAY_OVER_LIFE = 0x4u;
    inline constexpr unsigned char ATLAS_LOOP_ONLY_N_TIMES = 0x8u;

    inline const char* IMPACT_TYPE_NAMES[]{
        "bullet_small_normal",
        "bullet_small_exit",
        "bullet_large_normal",
        "bullet_large_exit",
        "shotgun_normal",
        "shotgun_exit",
        "bullet_ap_normal",
        "bullet_ap_exit",
        "grenade_bounce",
        "grenade_explode",
        "rocket_explode",
        "projectile_dud",
    };
    inline constexpr auto IMPACT_TYPE_COUNT = std::extent_v<decltype(IMPACT_TYPE_NAMES)>;

    inline const char* FLESH_TYPE_NAMES[]{
        "flesh_body_nonfatal",
        "flesh_body_fatal",
        "flesh_head_nonfatal",
        "flesh_head_fatal",
    };
    static_assert(std::extent_v<decltype(FLESH_TYPE_NAMES)> == FX_FLESHTYPE_COUNT);

    inline int EffectFlags(const FxEffectDef& effect)
    {
        const auto count = effect.elemDefCountLooping + effect.elemDefCountOneShot + effect.elemDefCountEmission;
        for (auto i = 0; i < count; i++)
        {
            if (effect.elemDefs[i].lightingFrac != 0)
                return 1;
        }

        return 0;
    }

    inline int EffectLoopingLife(const FxEffectDef& effect)
    {
        auto life = 0;
        for (auto i = 0; i < effect.elemDefCountLooping; i++)
        {
            const auto& looping = effect.elemDefs[i].spawn.looping;
            if (looping.count == INT32_MAX)
                return INT32_MAX;

            life = std::max(life, looping.intervalMsec * (looping.count - 1));
        }

        return life;
    }

    inline constexpr int SIZE_EFFECT = 32;
    inline constexpr int SIZE_ELEM = 252;
    inline constexpr int SIZE_VEL_SAMPLE = 96;
    inline constexpr int SIZE_VIS_SAMPLE = 48;
    inline constexpr int SIZE_VISUAL = 4;
    inline constexpr int SIZE_MARK_VISUAL = 8;
    inline constexpr int SIZE_TRAIL = 28;
    inline constexpr int SIZE_TRAIL_VERTEX = 20;
    inline constexpr int SIZE_TRAIL_INDEX = 2;

    inline int EffectTotalSize(const FxEffectDef& effect)
    {
        auto size = SIZE_EFFECT;
        const auto count = effect.elemDefCountLooping + effect.elemDefCountOneShot + effect.elemDefCountEmission;
        for (auto i = 0; i < count; i++)
        {
            const auto& elem = effect.elemDefs[i];
            const auto visualCount = static_cast<unsigned char>(elem.visualCount);

            size += SIZE_ELEM;
            size += SIZE_VEL_SAMPLE * (static_cast<unsigned char>(elem.velIntervalCount) + 1);
            if (elem.visStateIntervalCount != 0)
                size += SIZE_VIS_SAMPLE * (static_cast<unsigned char>(elem.visStateIntervalCount) + 1);

            if (elem.elemType == FX_ELEM_TYPE_DECAL)
                size += SIZE_MARK_VISUAL * visualCount;
            else if (visualCount > 1)
                size += SIZE_VISUAL * visualCount;

            if (elem.trailDef)
                size += SIZE_TRAIL + SIZE_TRAIL_VERTEX * elem.trailDef->vertCount + SIZE_TRAIL_INDEX * elem.trailDef->indCount;
        }

        return size + static_cast<int>(std::strlen(effect.name)) + 1;
    }
} // namespace IW3::fx_constants
