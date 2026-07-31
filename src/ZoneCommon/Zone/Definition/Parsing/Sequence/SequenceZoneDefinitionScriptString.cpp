#include "SequenceZoneDefinitionScriptString.h"

#include "Zone/Definition/Parsing/Matcher/ZoneDefinitionMatcherFactory.h"

SequenceZoneDefinitionScriptString::SequenceZoneDefinitionScriptString()
{
    const ZoneDefinitionMatcherFactory create(this);

    AddMatchers({
        create.Keyword("scriptstring"),
        create.Char(','),
        create
            .Or({
                create.String(),
                create.Field(),
            })
            .Capture(CAPTURE_VALUE),
    });
}

void SequenceZoneDefinitionScriptString::ProcessMatch(ZoneDefinitionParserState* state, SequenceResult<ZoneDefinitionParserValue>& result) const
{
    const auto& valueToken = result.NextCapture(CAPTURE_VALUE);
    state->m_definition->m_script_strings.emplace_back(valueToken.m_type == ZoneDefinitionParserValueType::STRING ? valueToken.StringValue()
                                                                                                                 : valueToken.FieldValue());
}
