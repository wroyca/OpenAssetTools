#include "SoundAliasTransfer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::array IW3_SOUND_CHANNELS{
            SoundChannel{"physics",        true },
            SoundChannel{"auto",           true },
            SoundChannel{"auto2",          true },
            SoundChannel{"autodog",        true },
            SoundChannel{"bulletimpact",   true },
            SoundChannel{"bulletwhizby",   true },
            SoundChannel{"element",        true },
            SoundChannel{"auto2d",         false},
            SoundChannel{"vehicle",        true },
            SoundChannel{"vehiclelimited", true },
            SoundChannel{"menu",           false},
            SoundChannel{"body",           true },
            SoundChannel{"body2d",         false},
            SoundChannel{"reload",         true },
            SoundChannel{"reload2d",       false},
            SoundChannel{"item",           true },
            SoundChannel{"effects1",       true },
            SoundChannel{"effects2",       true },
            SoundChannel{"weapon",         true },
            SoundChannel{"weapon2d",       false},
            SoundChannel{"nonshock",       true },
            SoundChannel{"voice",          true },
            SoundChannel{"local",          false},
            SoundChannel{"local2",         false},
            SoundChannel{"ambient",        false},
            SoundChannel{"hurt",           false},
            SoundChannel{"player1",        false},
            SoundChannel{"player2",        false},
            SoundChannel{"music",          false},
            SoundChannel{"musicnopause",   false},
            SoundChannel{"mission",        true },
            SoundChannel{"announcer",      false},
            SoundChannel{"shellshock",     false},
        };

        constexpr std::array IW4_SOUND_CHANNELS{
            SoundChannel{"physics",         true },
            SoundChannel{"ambdist1",        true },
            SoundChannel{"ambdist2",        true },
            SoundChannel{"auto",            true },
            SoundChannel{"auto2",           true },
            SoundChannel{"autodog",         true },
            SoundChannel{"bulletimpact",    true },
            SoundChannel{"bulletwhizby",    true },
            SoundChannel{"explosiveimpact", true },
            SoundChannel{"element",         true },
            SoundChannel{"auto2d",          false},
            SoundChannel{"vehicle",         true },
            SoundChannel{"vehiclelimited",  true },
            SoundChannel{"menu",            false},
            SoundChannel{"body",            true },
            SoundChannel{"body2d",          false},
            SoundChannel{"reload",          true },
            SoundChannel{"reload2d",        false},
            SoundChannel{"item",            true },
            SoundChannel{"effects1",        true },
            SoundChannel{"effects2",        true },
            SoundChannel{"weapon",          true },
            SoundChannel{"weapon2d",        false},
            SoundChannel{"nonshock",        true },
            SoundChannel{"voice",           true },
            SoundChannel{"local",           false},
            SoundChannel{"local2",          false},
            SoundChannel{"local3",          false},
            SoundChannel{"ambient",         false},
            SoundChannel{"hurt",            false},
            SoundChannel{"player1",         false},
            SoundChannel{"player2",         false},
            SoundChannel{"music",           false},
            SoundChannel{"musicnopause",    false},
            SoundChannel{"mission",         true },
            SoundChannel{"announcer",       false},
            SoundChannel{"shellshock",      false},
        };

        constexpr unsigned FLAG_LOOPING = 0x1u;
        constexpr unsigned FLAG_MASTER = 0x2u;
        constexpr unsigned FLAG_SLAVE = 0x4u;
        constexpr unsigned FLAG_FULL_DRY_LEVEL = 0x8u;
        constexpr unsigned FLAG_NO_WET_LEVEL = 0x10u;
        constexpr unsigned FLAG_RANDOM_START = 0x20u;
        constexpr unsigned FLAG_IW4_MIN_DISTANCE_CULL = 0x40u;

        constexpr unsigned IW3_TYPE_SHIFT = 6u;
        constexpr unsigned IW3_CHANNEL_SHIFT = 8u;
        constexpr unsigned IW4_TYPE_SHIFT = 7u;
        constexpr unsigned IW4_CHANNEL_SHIFT = 9u;
        constexpr unsigned TYPE_MASK = 0x3u;
        constexpr unsigned CHANNEL_MASK = 0x3Fu;

        constexpr unsigned IW3_KNOWN_FLAGS = 0x3Fu | (TYPE_MASK << IW3_TYPE_SHIFT) | (CHANNEL_MASK << IW3_CHANNEL_SHIFT);
        constexpr unsigned IW4_KNOWN_FLAGS = 0x7Fu | (TYPE_MASK << IW4_TYPE_SHIFT) | (CHANNEL_MASK << IW4_CHANNEL_SHIFT);

        AliasFlags RecoverCommon(const unsigned flags)
        {
            return AliasFlags{
                .m_looping = (flags & FLAG_LOOPING) != 0u,
                .m_master = (flags & FLAG_MASTER) != 0u,
                .m_slave = (flags & FLAG_SLAVE) != 0u,
                .m_full_dry_level = (flags & FLAG_FULL_DRY_LEVEL) != 0u,
                .m_no_wet_level = (flags & FLAG_NO_WET_LEVEL) != 0u,
                .m_random_start = (flags & FLAG_RANDOM_START) != 0u,
                .m_min_distance_cull = false,
                .m_audio = AliasAudio::UNKNOWN,
                .m_channel = {},
            };
        }

        unsigned BuildCommon(const AliasFlags& flags)
        {
            return (flags.m_looping ? FLAG_LOOPING : 0u) | (flags.m_master ? FLAG_MASTER : 0u) | (flags.m_slave ? FLAG_SLAVE : 0u)
                   | (flags.m_full_dry_level ? FLAG_FULL_DRY_LEVEL : 0u) | (flags.m_no_wet_level ? FLAG_NO_WET_LEVEL : 0u)
                   | (flags.m_random_start ? FLAG_RANDOM_START : 0u);
        }

        std::optional<unsigned> FindChannel(const std::span<const SoundChannel> channels, const std::string_view name)
        {
            const auto channel = std::ranges::find(channels, name, &SoundChannel::m_name);
            if (channel == channels.end())
                return std::nullopt;

            return static_cast<unsigned>(channel - channels.begin());
        }
    } // namespace

    std::span<const SoundChannel> SoundChannelsIW3()
    {
        return IW3_SOUND_CHANNELS;
    }

    std::span<const SoundChannel> SoundChannelsIW4()
    {
        return IW4_SOUND_CHANNELS;
    }

    std::optional<SoundChannel> FindSoundChannelIW4(const std::string_view name)
    {
        const auto index = FindChannel(IW4_SOUND_CHANNELS, name);
        if (!index)
            return std::nullopt;

        return IW4_SOUND_CHANNELS[*index];
    }

    std::expected<AliasFlags, std::string> RecoverAliasFlagsIW3(const int flags)
    {
        const auto bits = static_cast<unsigned>(flags);
        if ((bits & ~IW3_KNOWN_FLAGS) != 0u)
            return std::unexpected(std::format("its flags {:#x} have bits {:#x} that IW3 doesn't define", bits, bits & ~IW3_KNOWN_FLAGS));

        const auto channel = (bits >> IW3_CHANNEL_SHIFT) & CHANNEL_MASK;
        if (channel >= IW3_SOUND_CHANNELS.size())
            return std::unexpected(std::format("its channel {} is not one of the {} channels IW3 defines", channel, IW3_SOUND_CHANNELS.size()));

        auto result = RecoverCommon(bits);
        result.m_audio = static_cast<AliasAudio>((bits >> IW3_TYPE_SHIFT) & TYPE_MASK);
        result.m_channel = IW3_SOUND_CHANNELS[channel].m_name;
        if (result.m_audio == AliasAudio::VOICED)
            return std::unexpected("its flags give an audio type 3 that IW3 doesn't define");

        return result;
    }

    std::expected<AliasFlags, std::string> RecoverAliasFlagsIW4(const int flags)
    {
        const auto bits = static_cast<unsigned>(flags);
        if ((bits & ~IW4_KNOWN_FLAGS) != 0u)
            return std::unexpected(std::format("its flags {:#x} have bits {:#x} that IW4 doesn't define", bits, bits & ~IW4_KNOWN_FLAGS));

        const auto channel = (bits >> IW4_CHANNEL_SHIFT) & CHANNEL_MASK;
        if (channel >= IW4_SOUND_CHANNELS.size())
            return std::unexpected(std::format("its channel {} is not one of the {} channels IW4 defines", channel, IW4_SOUND_CHANNELS.size()));

        auto result = RecoverCommon(bits);
        result.m_min_distance_cull = (bits & FLAG_IW4_MIN_DISTANCE_CULL) != 0u;
        result.m_audio = static_cast<AliasAudio>((bits >> IW4_TYPE_SHIFT) & TYPE_MASK);
        result.m_channel = IW4_SOUND_CHANNELS[channel].m_name;

        return result;
    }

    std::expected<int, std::string> BuildAliasFlagsIW3(const AliasFlags& flags)
    {
        if (flags.m_min_distance_cull)
            return std::unexpected("it doesn't start within its minimum distance, which IW3 can't express");
        if (flags.m_audio == AliasAudio::VOICED)
            return std::unexpected("its audio type voiced doesn't exist in IW3");

        const auto channel = FindChannel(IW3_SOUND_CHANNELS, flags.m_channel);
        if (!channel)
            return std::unexpected(std::format(R"(its channel "{}" has no IW3 counterpart)", flags.m_channel));

        return static_cast<int>(BuildCommon(flags) | (static_cast<unsigned>(flags.m_audio) << IW3_TYPE_SHIFT) | (*channel << IW3_CHANNEL_SHIFT));
    }

    std::expected<int, std::string> BuildAliasFlagsIW4(const AliasFlags& flags)
    {
        const auto channel = FindChannel(IW4_SOUND_CHANNELS, flags.m_channel);
        if (!channel)
            return std::unexpected(std::format(R"(its channel "{}" has no IW4 counterpart)", flags.m_channel));

        return static_cast<int>(BuildCommon(flags) | (flags.m_min_distance_cull ? FLAG_IW4_MIN_DISTANCE_CULL : 0u)
                                | (static_cast<unsigned>(flags.m_audio) << IW4_TYPE_SHIFT) | (*channel << IW4_CHANNEL_SHIFT));
    }

    std::optional<std::string> CheckAliasPitch(const float minimum, const float maximum)
    {
        if (!std::isfinite(minimum) || !std::isfinite(maximum))
            return std::format("its pitch range {} to {} is not finite", minimum, maximum);
        if (minimum < ALIAS_MIN_PITCH || maximum < ALIAS_MIN_PITCH || minimum > ALIAS_MAX_PITCH || maximum > ALIAS_MAX_PITCH)
        {
            return std::format("its pitch range {} to {} leaves the {} to {} IW4 clamps its playback rate to, while IW3 plays any pitch unclamped",
                               minimum,
                               maximum,
                               ALIAS_MIN_PITCH,
                               ALIAS_MAX_PITCH);
        }

        return std::nullopt;
    }

    std::string_view DescribeAliasAudio(const AliasAudio audio)
    {
        switch (audio)
        {
        case AliasAudio::LOADED:
            return "loaded";
        case AliasAudio::STREAMED:
            return "streamed";
        case AliasAudio::VOICED:
            return "voiced";
        default:
            return "unknown";
        }
    }
} // namespace porting::iw3_iw4
