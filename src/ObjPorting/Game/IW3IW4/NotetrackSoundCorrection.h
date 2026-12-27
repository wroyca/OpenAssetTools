#pragma once

#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace porting::iw3_iw4
{
    inline constexpr std::array<std::pair<std::string_view, std::string_view>, 1> IW3_NOTETRACK_SOUND_CORRECTIONS{
        {
         {"weap_m14sniper_chamber_close_plrv", "weap_m14sniper_chamber_close_plr"},
         }
    };

    inline std::string CorrectedNotetrackSound(std::string alias)
    {
        for (const auto& [misspelled, intended] : IW3_NOTETRACK_SOUND_CORRECTIONS)
        {
            if (alias == misspelled)
                return std::string(intended);
        }
        return alias;
    }
} // namespace porting::iw3_iw4
