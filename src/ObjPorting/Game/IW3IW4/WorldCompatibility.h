#pragma once

#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW4X_WORLD_COMPATIBILITY_PREFIX = "iw4x/compatibility/iw3/world/";
    constexpr std::string_view IW4X_WORLD_COMPATIBILITY_HEADER = "iw4x world compatibility 1";
    constexpr std::string_view IW4X_IW3_REFLECTION_PROBES_TOKEN = "iw3_reflection_probes";

    struct WorldCompatibility
    {
        bool m_iw3_reflection_probes = false;

        [[nodiscard]] bool Empty() const
        {
            return !m_iw3_reflection_probes;
        }

        bool operator==(const WorldCompatibility&) const = default;
    };

    inline std::string WorldCompatibilityRecordName(const std::string_view worldName)
    {
        return std::format("{}{}", IW4X_WORLD_COMPATIBILITY_PREFIX, worldName);
    }

    inline std::string WriteWorldCompatibility(const WorldCompatibility& compatibility)
    {
        auto text = std::format("{}\n", IW4X_WORLD_COMPATIBILITY_HEADER);
        if (compatibility.m_iw3_reflection_probes)
            text += std::format("renderer {}\n", IW4X_IW3_REFLECTION_PROBES_TOKEN);
        return text;
    }

    inline std::expected<WorldCompatibility, std::string> ReadWorldCompatibility(const std::string_view text)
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

        if (lines.empty() || lines[0] != IW4X_WORLD_COMPATIBILITY_HEADER)
            return std::unexpected(std::format("it doesn't start with \"{}\"", IW4X_WORLD_COMPATIBILITY_HEADER));

        WorldCompatibility compatibility;
        for (auto index = 1uz; index < lines.size(); index++)
        {
            if (lines[index] == std::format("renderer {}", IW4X_IW3_REFLECTION_PROBES_TOKEN) && !compatibility.m_iw3_reflection_probes)
            {
                compatibility.m_iw3_reflection_probes = true;
                continue;
            }
            return std::unexpected(std::format("line {} (\"{}\") is not a capability this record format defines", index + 1, lines[index]));
        }
        return compatibility;
    }
} // namespace porting::iw3_iw4
