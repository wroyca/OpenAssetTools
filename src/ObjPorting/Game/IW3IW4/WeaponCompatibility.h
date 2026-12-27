#pragma once

#include <charconv>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW4X_WEAPON_COMPATIBILITY_PREFIX = "iw4x/compatibility/iw3/weapon/";
    constexpr std::string_view IW4X_WEAPON_COMPATIBILITY_HEADER = "iw4x weapon compatibility 2";
    constexpr std::string_view IW4X_GAMEPLAY_SIDE = "gameplay";
    constexpr std::string_view IW4X_RENDERER_SIDE = "renderer";
    constexpr std::string_view IW4X_IW3_DROPPED_CLIP_TOKEN = "iw3_dropped_clip";
    constexpr std::string_view IW4X_IW3_TRACER_TOKEN = "iw3_tracer";
    constexpr std::string_view IW4X_IW3_MISSILE_FIRE_TOKEN = "iw3_missile_fire";
    constexpr std::string_view IW4X_IW3_STICKINESS_TOKEN = "iw3_stickiness";
    constexpr std::string_view IW4X_IW3_ADS_CROSSHAIR_TOKEN = "iw3_ads_crosshair";
    constexpr std::string_view IW4X_IW3_HIDE_TAGS_TOKEN = "iw3_hide_tags";
    constexpr std::string_view IW4X_IW3_TURRET_USE_TOKEN = "iw3_turret_use";

    constexpr float IW3_TRACER_CHANCE = 0.2f;
    constexpr float IW3_FIRST_PERSON_TRACER_CHANCE = 0.5f;
    constexpr float IW3_TRACER_WIDTH = 4.0f;
    constexpr float IW3_TRACER_LENGTH = 160.0f;
    constexpr float IW3_TRACER_SPEED = 7500.0f;
    constexpr float IW3_TRACER_SCREW_DIST = 100.0f;
    constexpr float IW3_TRACER_SCREW_RADIUS = 0.5f;
    constexpr const char* IW3_TRACER_MATERIAL = "gfx_tracer";

    struct Iw3Tracer
    {
        float m_chance;
        float m_first_person_chance;

        bool operator==(const Iw3Tracer&) const = default;
    };

    struct WeaponCompatibility
    {
        bool m_iw3_dropped_clip = false;
        std::optional<Iw3Tracer> m_iw3_tracer;
        bool m_iw3_missile_fire = false;
        bool m_iw3_stickiness = false;
        bool m_iw3_ads_crosshair = false;
        bool m_iw3_hide_tags = false;
        bool m_iw3_turret_use = false;

        [[nodiscard]] bool Empty() const
        {
            return !m_iw3_dropped_clip && !m_iw3_tracer && !m_iw3_missile_fire && !m_iw3_stickiness && !m_iw3_ads_crosshair && !m_iw3_hide_tags
                   && !m_iw3_turret_use;
        }

        bool operator==(const WeaponCompatibility&) const = default;
    };

    inline std::string WeaponCompatibilityRecordName(const std::string_view weaponName)
    {
        return std::format("{}{}", IW4X_WEAPON_COMPATIBILITY_PREFIX, weaponName);
    }

    inline bool IsTracerChance(const float chance)
    {
        return chance >= 0.0f && chance <= 1.0f;
    }

    inline std::string WriteWeaponCompatibility(const WeaponCompatibility& compatibility)
    {
        auto text = std::format("{}\n", IW4X_WEAPON_COMPATIBILITY_HEADER);
        if (compatibility.m_iw3_dropped_clip)
            text += std::format("{} {}\n", IW4X_GAMEPLAY_SIDE, IW4X_IW3_DROPPED_CLIP_TOKEN);
        if (compatibility.m_iw3_missile_fire)
            text += std::format("{} {}\n", IW4X_GAMEPLAY_SIDE, IW4X_IW3_MISSILE_FIRE_TOKEN);
        if (compatibility.m_iw3_stickiness)
            text += std::format("{} {}\n", IW4X_GAMEPLAY_SIDE, IW4X_IW3_STICKINESS_TOKEN);
        if (compatibility.m_iw3_turret_use)
            text += std::format("{} {}\n", IW4X_GAMEPLAY_SIDE, IW4X_IW3_TURRET_USE_TOKEN);
        if (compatibility.m_iw3_ads_crosshair)
            text += std::format("{} {}\n", IW4X_RENDERER_SIDE, IW4X_IW3_ADS_CROSSHAIR_TOKEN);
        if (compatibility.m_iw3_hide_tags)
            text += std::format("{} {}\n", IW4X_RENDERER_SIDE, IW4X_IW3_HIDE_TAGS_TOKEN);
        if (compatibility.m_iw3_tracer)
            text += std::format("{} {} {} {}\n",
                                IW4X_RENDERER_SIDE,
                                IW4X_IW3_TRACER_TOKEN,
                                compatibility.m_iw3_tracer->m_chance,
                                compatibility.m_iw3_tracer->m_first_person_chance);
        return text;
    }

    inline std::expected<WeaponCompatibility, std::string> ReadWeaponCompatibility(const std::string_view text)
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

        if (lines.empty() || lines[0] != IW4X_WEAPON_COMPATIBILITY_HEADER)
            return std::unexpected(std::format("it doesn't start with \"{}\"", IW4X_WEAPON_COMPATIBILITY_HEADER));

        WeaponCompatibility compatibility;
        for (auto index = 1uz; index < lines.size(); index++)
        {
            std::vector<std::string_view> words;
            for (auto rest = lines[index]; !rest.empty();)
            {
                const auto end = rest.find(' ');
                if (end != 0)
                    words.emplace_back(rest.substr(0, end));
                rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
            }

            if (words.size() == 2 && words[0] == IW4X_GAMEPLAY_SIDE && words[1] == IW4X_IW3_DROPPED_CLIP_TOKEN && !compatibility.m_iw3_dropped_clip)
            {
                compatibility.m_iw3_dropped_clip = true;
                continue;
            }

            if (words.size() == 2 && words[0] == IW4X_GAMEPLAY_SIDE && words[1] == IW4X_IW3_MISSILE_FIRE_TOKEN && !compatibility.m_iw3_missile_fire)
            {
                compatibility.m_iw3_missile_fire = true;
                continue;
            }

            if (words.size() == 2 && words[0] == IW4X_GAMEPLAY_SIDE && words[1] == IW4X_IW3_STICKINESS_TOKEN && !compatibility.m_iw3_stickiness)
            {
                compatibility.m_iw3_stickiness = true;
                continue;
            }

            if (words.size() == 2 && words[0] == IW4X_GAMEPLAY_SIDE && words[1] == IW4X_IW3_TURRET_USE_TOKEN && !compatibility.m_iw3_turret_use)
            {
                compatibility.m_iw3_turret_use = true;
                continue;
            }

            if (words.size() == 2 && words[0] == IW4X_RENDERER_SIDE && words[1] == IW4X_IW3_ADS_CROSSHAIR_TOKEN && !compatibility.m_iw3_ads_crosshair)
            {
                compatibility.m_iw3_ads_crosshair = true;
                continue;
            }

            if (words.size() == 2 && words[0] == IW4X_RENDERER_SIDE && words[1] == IW4X_IW3_HIDE_TAGS_TOKEN && !compatibility.m_iw3_hide_tags)
            {
                compatibility.m_iw3_hide_tags = true;
                continue;
            }

            if (words.size() == 4 && words[0] == IW4X_RENDERER_SIDE && words[1] == IW4X_IW3_TRACER_TOKEN && !compatibility.m_iw3_tracer)
            {
                Iw3Tracer tracer{};
                const auto chance = std::from_chars(words[2].data(), words[2].data() + words[2].size(), tracer.m_chance);
                const auto firstPerson = std::from_chars(words[3].data(), words[3].data() + words[3].size(), tracer.m_first_person_chance);
                if (chance.ec == std::errc() && chance.ptr == words[2].data() + words[2].size() && firstPerson.ec == std::errc()
                    && firstPerson.ptr == words[3].data() + words[3].size() && IsTracerChance(tracer.m_chance) && IsTracerChance(tracer.m_first_person_chance))
                {
                    compatibility.m_iw3_tracer = tracer;
                    continue;
                }
            }

            return std::unexpected(std::format("line {} (\"{}\") is not a capability this record format defines", index + 1, lines[index]));
        }
        return compatibility;
    }
} // namespace porting::iw3_iw4
