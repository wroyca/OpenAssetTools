#include "SequenceZoneDefinitionScriptStrings.h"

#include "Zone/Definition/Parsing/Matcher/ZoneDefinitionMatcherFactory.h"

SequenceZoneDefinitionScriptStrings::SequenceZoneDefinitionScriptStrings()
{
    const ZoneDefinitionMatcherFactory create(this);

    AddMatchers({
        create.Keyword("scriptstrings"),
        create.Char(','),
        create.Field().Capture(CAPTURE_TYPE_NAME),
        create.Char(','),
        create
            .Or({
                create.String(),
                create.Field(),
            })
            .Capture(CAPTURE_ASSET_NAME),
    });
}

void SequenceZoneDefinitionScriptStrings::ProcessMatch(ZoneDefinitionParserState* state, SequenceResult<ZoneDefinitionParserValue>& result) const
{
    const auto& typeNameToken = result.NextCapture(CAPTURE_TYPE_NAME);

    const auto maybeAssetType = state->m_game.and_then(
        [&typeNameToken](const IGame* game)
        {
            return game->FindAssetTypeByName(typeNameToken.FieldValue());
        });

    if (!maybeAssetType)
        throw ParsingException(typeNameToken.GetPos(), "Unknown asset type");

    const auto& assetNameToken = result.NextCapture(CAPTURE_ASSET_NAME);
    auto assetName = assetNameToken.m_type == ZoneDefinitionParserValueType::STRING ? assetNameToken.StringValue() : assetNameToken.FieldValue();

    state->m_definition->m_script_strings_assets.emplace_back(*maybeAssetType, std::move(assetName), state->m_definition->m_assets.size());
}
