#include "ScriptStringTranslation.h"

#include <format>

using namespace porting;

ScriptStringTranslation::ScriptStringTranslation(const Zone& sourceZone, Zone& destinationZone)
    : m_source_zone(sourceZone),
      m_destination_zone(destinationZone)
{
}

std::expected<scr_string_t, std::string> ScriptStringTranslation::Translate(const scr_string_t sourceScriptString) const
{
    const auto& sourceStrings = m_source_zone.m_script_strings;
    if (sourceScriptString >= sourceStrings.Count())
    {
        return std::unexpected(
            std::format(R"(script string {} is outside the {} script strings of zone "{}")", sourceScriptString, sourceStrings.Count(), m_source_zone.m_name));
    }

    bool isNull = false;
    const auto& value = sourceStrings.Value(sourceScriptString, isNull);
    if (isNull)
        return m_destination_zone.m_script_strings.AddOrGetScriptString(nullptr);

    return m_destination_zone.m_script_strings.AddOrGetScriptString(value);
}
