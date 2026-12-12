#pragma once

#include <cstddef>

namespace IW3
{
    static constexpr auto SND_ALIAS_FLAG_LOOPING = 0x1u;
    static constexpr auto SND_ALIAS_FLAG_MASTER = 0x2u;
    static constexpr auto SND_ALIAS_FLAG_SLAVE = 0x4u;
    static constexpr auto SND_ALIAS_FLAG_FULL_DRY_LEVEL = 0x8u;
    static constexpr auto SND_ALIAS_FLAG_NO_WET_LEVEL = 0x10u;
    static constexpr auto SND_ALIAS_FLAG_RANDOM_LOOPING = 0x20u;

    static constexpr auto SND_ALIAS_FLAG_TYPE_SHIFT = 6u;
    static constexpr auto SND_ALIAS_FLAG_TYPE_MASK = 0xC0u;
    static constexpr auto SND_ALIAS_FLAG_CHANNEL_SHIFT = 8u;
    static constexpr auto SND_ALIAS_FLAG_CHANNEL_MASK = 0x3F00u;

    inline constexpr const char* SOUND_CHANNEL_NAMES[]{
        "physics", "auto",   "auto2",   "autodog",  "bulletimpact", "bulletwhizby", "element",  "auto2d",       "vehicle",  "vehiclelimited", "menu",
        "body",    "body2d", "reload",  "reload2d", "item",         "effects1",     "effects2", "weapon",       "weapon2d", "nonshock",       "voice",
        "local",   "local2", "ambient", "hurt",     "player1",      "player2",      "music",    "musicnopause", "mission",  "announcer",      "shellshock",
    };

    inline constexpr const char* SOUND_ALIAS_COLUMNS[]{
        "name",
        "sequence",
        "file",
        "vol_min",
        "vol_max",
        "vol_mod",
        "pitch_min",
        "pitch_max",
        "dist_min",
        "dist_max",
        "channel",
        "type",
        "probability",
        "loop",
        "masterslave",
        "loadspec",
        "subtitle",
        "compression",
        "secondaryaliasname",
        "chainaliasname",
        "volumefalloffcurve",
        "startdelay",
        "speakermap",
        "reverb",
        "lfe percentage",
        "center percentage",
        "platform",
        "envelop_min",
        "envelop_max",
        "envelop percentage",
        "conversion",
        "slave percentage",
        "own file",
    };

    inline constexpr const char* SPEAKER_MAP_SOURCE_NAMES[]{
        "MONOSOURCE",
        "LEFTSOURCE",
        "RIGHTSOURCE",
    };

    inline constexpr const char* SPEAKER_MAP_SPEAKER_NAMES[]{
        "LEFTSPEAKER",
        "RIGHTSPEAKER",
        "CENTERSPEAKER",
        "LFESPEAKER",
        "LEFTSURROUNDSPEAKER",
        "RIGHTSURROUNDSPEAKER",
    };

    static constexpr auto SPEAKER_MAP_MAGIC = "SPKRMAP";
} // namespace IW3
