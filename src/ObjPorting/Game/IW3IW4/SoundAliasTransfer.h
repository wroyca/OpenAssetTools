#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace porting::iw3_iw4
{
    constexpr float ALIAS_MIN_PITCH = 0.5f;
    constexpr float ALIAS_MAX_PITCH = 2.0f;

    enum class AliasAudio : std::uint8_t
    {
        UNKNOWN,
        LOADED,
        STREAMED,
        VOICED
    };

    struct SoundChannel
    {
        std::string_view m_name;
        bool m_spatialized;
    };

    struct AliasFlags
    {
        bool m_looping;
        bool m_master;
        bool m_slave;
        bool m_full_dry_level;
        bool m_no_wet_level;
        bool m_random_start;
        bool m_min_distance_cull;
        AliasAudio m_audio;
        std::string_view m_channel;
    };

    [[nodiscard]] std::span<const SoundChannel> SoundChannelsIW3();
    [[nodiscard]] std::span<const SoundChannel> SoundChannelsIW4();
    [[nodiscard]] std::optional<SoundChannel> FindSoundChannelIW4(std::string_view name);

    [[nodiscard]] std::expected<AliasFlags, std::string> RecoverAliasFlagsIW3(int flags);
    [[nodiscard]] std::expected<AliasFlags, std::string> RecoverAliasFlagsIW4(int flags);

    [[nodiscard]] std::expected<int, std::string> BuildAliasFlagsIW3(const AliasFlags& flags);
    [[nodiscard]] std::expected<int, std::string> BuildAliasFlagsIW4(const AliasFlags& flags);

    [[nodiscard]] std::optional<std::string> CheckAliasPitch(float minimum, float maximum);
    [[nodiscard]] std::string_view DescribeAliasAudio(AliasAudio audio);
} // namespace porting::iw3_iw4
