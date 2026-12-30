#pragma once

#include "Zone/Zone.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace image
{
    inline bool LinkerDelaysPixelsIW5(const Zone& zone)
    {
        const auto equal = [](const std::string_view lhs, const std::string_view rhs)
        {
            return std::ranges::equal(lhs,
                                      rhs,
                                      [](const char a, const char b)
                                      {
                                          return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                                      });
        };

        constexpr std::array<std::string_view, 8> ALWAYS_LOADED{
            "code_post_gfx", "code_post_gfx_mp", "common", "common_mp", "common_specialops", "common_survival", "ui", "ui_mp"};
        const std::string_view name(zone.m_name);
        if (std::ranges::any_of(ALWAYS_LOADED,
                                [&equal, name](const std::string_view zoneName)
                                {
                                    return equal(name, zoneName);
                                }))
            return false;

        return name.size() <= 5u || !equal(name.substr(name.size() - 5u), "_load");
    }
} // namespace image
