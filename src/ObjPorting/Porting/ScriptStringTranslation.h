#pragma once

#include "Zone/Zone.h"

#include <expected>
#include <string>

namespace porting
{
    class ScriptStringTranslation
    {
    public:
        ScriptStringTranslation(const Zone& sourceZone, Zone& destinationZone);

        [[nodiscard]] std::expected<scr_string_t, std::string> Translate(scr_string_t sourceScriptString) const;

    private:
        const Zone& m_source_zone;
        Zone& m_destination_zone;
    };
} // namespace porting
