#pragma once

#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW4X_SCRIPT_COMPATIBILITY_PREFIX = "iw4x/compatibility/iw3/script/";
    constexpr std::string_view IW4X_SCRIPT_COMPATIBILITY_HEADER = "iw4x script compatibility 1";
    constexpr std::string_view IW4X_IW3_CHARACTER_SETS_TOKEN = "iw3_character_sets";
    constexpr std::string_view IW4X_IW3_DESTRUCTIBLES_TOKEN = "iw3_destructibles";

    struct ScriptCompatibility
    {
        bool m_iw3_character_sets = false;
        bool m_iw3_destructibles = false;

        [[nodiscard]] bool Empty() const
        {
            return !m_iw3_character_sets && !m_iw3_destructibles;
        }

        bool operator==(const ScriptCompatibility&) const = default;
    };

    inline std::string ScriptCompatibilityRecordName(const std::string_view mapName)
    {
        return std::format("{}{}", IW4X_SCRIPT_COMPATIBILITY_PREFIX, mapName);
    }

    inline std::string WriteScriptCompatibility(const ScriptCompatibility& compatibility)
    {
        auto text = std::format("{}\n", IW4X_SCRIPT_COMPATIBILITY_HEADER);
        if (compatibility.m_iw3_character_sets)
            text += std::format("gameplay {}\n", IW4X_IW3_CHARACTER_SETS_TOKEN);
        if (compatibility.m_iw3_destructibles)
            text += std::format("gameplay {}\n", IW4X_IW3_DESTRUCTIBLES_TOKEN);
        return text;
    }

    inline std::expected<ScriptCompatibility, std::string> ReadScriptCompatibility(const std::string_view text)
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

        if (lines.empty() || lines[0] != IW4X_SCRIPT_COMPATIBILITY_HEADER)
            return std::unexpected(std::format("it doesn't start with \"{}\"", IW4X_SCRIPT_COMPATIBILITY_HEADER));

        ScriptCompatibility compatibility;
        for (auto index = 1uz; index < lines.size(); index++)
        {
            if (lines[index] == std::format("gameplay {}", IW4X_IW3_CHARACTER_SETS_TOKEN) && !compatibility.m_iw3_character_sets)
            {
                compatibility.m_iw3_character_sets = true;
                continue;
            }
            if (lines[index] == std::format("gameplay {}", IW4X_IW3_DESTRUCTIBLES_TOKEN) && !compatibility.m_iw3_destructibles)
            {
                compatibility.m_iw3_destructibles = true;
                continue;
            }
            return std::unexpected(std::format("line {} (\"{}\") is not a capability this record format defines", index + 1, lines[index]));
        }
        return compatibility;
    }
} // namespace porting::iw3_iw4
