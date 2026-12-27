#pragma once

#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW4X_SOUND_COMPATIBILITY_PREFIX = "iw4x/compatibility/iw3/sound/";
    constexpr std::string_view IW4X_SOUND_COMPATIBILITY_HEADER = "iw4x sound compatibility 1";
    constexpr std::string_view IW4X_PLAYBACK_SIDE = "playback";
    constexpr std::string_view IW4X_IW3_PITCH_TOKEN = "iw3_pitch";

    constexpr float IW4X_IW3_MIN_PITCH = 1.0f / 1024.0f;

    struct SoundCompatibility
    {
        bool m_iw3_pitch = false;

        [[nodiscard]] bool Empty() const
        {
            return !m_iw3_pitch;
        }

        bool operator==(const SoundCompatibility&) const = default;
    };

    inline std::string SoundCompatibilityRecordName(const std::string_view aliasName)
    {
        return std::format("{}{}", IW4X_SOUND_COMPATIBILITY_PREFIX, aliasName);
    }

    inline std::string WriteSoundCompatibility(const SoundCompatibility& compatibility)
    {
        auto text = std::format("{}\n", IW4X_SOUND_COMPATIBILITY_HEADER);
        if (compatibility.m_iw3_pitch)
            text += std::format("{} {}\n", IW4X_PLAYBACK_SIDE, IW4X_IW3_PITCH_TOKEN);
        return text;
    }

    inline std::expected<SoundCompatibility, std::string> ReadSoundCompatibility(const std::string_view text)
    {
        std::vector<std::string_view> lines;
        for (auto rest = text; !rest.empty();)
        {
            const auto end = rest.find('\n');
            const auto line = rest.substr(0, end);
            if (!line.empty())
                lines.emplace_back(line);
            rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
        }

        if (lines.empty() || lines[0] != IW4X_SOUND_COMPATIBILITY_HEADER)
            return std::unexpected(std::format("it doesn't start with \"{}\"", IW4X_SOUND_COMPATIBILITY_HEADER));

        SoundCompatibility compatibility;
        for (auto index = 1uz; index < lines.size(); index++)
        {
            if (lines[index] == std::format("{} {}", IW4X_PLAYBACK_SIDE, IW4X_IW3_PITCH_TOKEN) && !compatibility.m_iw3_pitch)
            {
                compatibility.m_iw3_pitch = true;
                continue;
            }

            return std::unexpected(std::format("line {} (\"{}\") is not a capability this record format defines", index + 1, lines[index]));
        }
        return compatibility;
    }
} // namespace porting::iw3_iw4
