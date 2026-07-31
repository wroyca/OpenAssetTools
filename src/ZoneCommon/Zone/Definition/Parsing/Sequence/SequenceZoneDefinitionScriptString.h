#pragma once

#include "Zone/Definition/Parsing/ZoneDefinitionParser.h"

class SequenceZoneDefinitionScriptString final : public ZoneDefinitionParser::sequence_t
{
    static constexpr auto CAPTURE_VALUE = 1;

protected:
    void ProcessMatch(ZoneDefinitionParserState* state, SequenceResult<ZoneDefinitionParserValue>& result) const override;

public:
    SequenceZoneDefinitionScriptString();
};
