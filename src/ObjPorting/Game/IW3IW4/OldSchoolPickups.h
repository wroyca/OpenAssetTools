#pragma once

#include <cctype>
#include <optional>
#include <string>
#include <string_view>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW3_OLDSCHOOL_TARGETNAME = "oldschool_pickup";
    constexpr std::string_view IW3_OLDSCHOOL_SCRIPT = "maps/mp/gametypes/_oldschool.gsc";
    constexpr std::string_view IW4X_OLDSCHOOL_SERVICE = "iw4x\\compatibility\\iw3\\oldschool";

    constexpr std::string_view IW3_OLDSCHOOL_INIT = "init(){if(!level.oldschool){deletePickups();return;}";
    constexpr std::string_view IW3_OLDSCHOOL_DELETE =
        "deletePickups(){pickups=getentarray(\"oldschool_pickup\",\"targetname\");for(i=0;i<pickups.size;i++){if(isdefined(pickups[i].target))getent("
        "pickups[i].target,\"targetname\")delete();pickups[i]delete();}}";

    inline std::string WithoutWhitespace(const std::string_view text)
    {
        std::string result;
        for (const auto c : text)
        {
            if (!std::isspace(static_cast<unsigned char>(c)))
                result += c;
        }
        return result;
    }

    inline std::optional<std::string> CheckIw3OldSchoolScript(const std::string_view text)
    {
        const auto compact = WithoutWhitespace(text);
        if (!compact.contains(IW3_OLDSCHOOL_INIT))
            return std::string("its init() doesn't start by deleting the pickups and returning when level.oldschool is false");
        if (!compact.contains(IW3_OLDSCHOOL_DELETE))
            return std::string("its deletePickups() isn't the one IW4x runs in its place");
        return std::nullopt;
    }

    inline std::string OldSchoolDeleteStatement()
    {
        return std::string(IW4X_OLDSCHOOL_SERVICE) + "::deletePickups();";
    }
} // namespace porting::iw3_iw4
