#include "Game/IW3IW4/ScriptReferences.h"

#include "Game/IW3IW4/ScriptBuiltins.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <vector>

using namespace porting::iw3_iw4;

namespace
{
    constexpr auto FIXTURE_SCRIPT = R"(#include maps\mp\_utility;
#include common_scripts\utility;

main()
{
	maps\mp\mp_fixture_fx::main();
	precacheModel( "fixture_crate" );
	precacheModel( "fixture_" + "barrel" );
	precacheModel( level.crateModel );
	level._effect[ "burn" ] = loadfx ( "fire/fixture_burn" );
	level.sound = "fixture_alarm";
	/* precacheModel( "fixture_commented" ); */
	// precacheModel( "fixture_commented" );
	crates = getentarray( "crate", "targetname" );
	for ( i = 0; i < crates.size; i++ )
		crates[ i ] thread crate_think( "say \"hi\"" );
	array_thread( crates, ::crate_think );
	self giveWeapon( "fixture_rifle_mp" );
	self playSound( level.sound );
	ambientPlay( "fixture_ambient" );
	return maps\mp\gametypes\_hud_util::createFontString( "default", 1.4 );
}

crate_think( text )
{
	self setModel( "fixture_crate" );
	thread maps\mp\_utility::playSoundOnPlayers( "fixture_alarm" );
	wait 0.05;
}
)";

    template<typename Predicate_t> std::size_t CountIf(const std::vector<ScriptAssetReference>& references, Predicate_t predicate)
    {
        std::size_t count = 0u;
        for (const auto& reference : references)
            count += predicate(reference) ? 1u : 0u;
        return count;
    }
} // namespace

TEST_CASE("GSC scripts tokenize with strings, comments, paths and directives", "[porting][iw3][iw4][scripts]")
{
    const auto tokens = TokenizeScript("#include a\\b;\nx = &\"LOC\" + \"q\\\"\\\\\" + %anim; /* c\n*/ y[[ f ]]( 1.5 );");
    REQUIRE(tokens);
    REQUIRE(tokens->size() >= 10u);
    CHECK((*tokens)[0].m_kind == ScriptTokenKind::DIRECTIVE);
    CHECK((*tokens)[0].m_text == "#include");
    CHECK((*tokens)[2].m_text == "\\");
    const auto localized = std::ranges::find_if(*tokens,
                                                [](const ScriptToken& token)
                                                {
                                                    return token.m_kind == ScriptTokenKind::LOCALIZED_STRING;
                                                });
    REQUIRE(localized != tokens->end());
    CHECK(localized->m_text == "LOC");
    const auto escaped = std::ranges::find_if(*tokens,
                                              [](const ScriptToken& token)
                                              {
                                                  return token.m_kind == ScriptTokenKind::STRING;
                                              });
    REQUIRE(escaped != tokens->end());
    CHECK(escaped->m_text == "q\"\\");
    CHECK(std::ranges::any_of(*tokens,
                              [](const ScriptToken& token)
                              {
                                  return token.m_kind == ScriptTokenKind::ANIMATION && token.m_text == "anim";
                              }));
    CHECK(tokens->back().m_line == 3u);

    CHECK(!TokenizeScript("x = \"open;\n"));
    CHECK(!TokenizeScript("/* open"));
    CHECK(!TokenizeScript("x = `;"));
}

TEST_CASE("GSC script analysis finds literal, concatenated and computed references, file references and calls", "[porting][iw3][iw4][scripts]")
{
    const auto analysis = AnalyzeScript(FIXTURE_SCRIPT);
    REQUIRE(analysis);
    CHECK(analysis->m_functions == std::vector<std::string>{"main", "crate_think"});

    const auto& references = analysis->m_references;
    CHECK(CountIf(references,
                  [](const ScriptAssetReference& r)
                  {
                      return r.m_kind == ScriptAssetKind::XMODEL && r.m_name == std::optional<std::string>("fixture_crate");
                  })
          == 2u);
    CHECK(CountIf(references,
                  [](const ScriptAssetReference& r)
                  {
                      return r.m_kind == ScriptAssetKind::XMODEL && r.m_name == std::optional<std::string>("fixture_barrel");
                  })
          == 1u);
    CHECK(CountIf(references,
                  [](const ScriptAssetReference& r)
                  {
                      return !r.m_name;
                  })
          == 2u);
    CHECK(CountIf(references,
                  [](const ScriptAssetReference& r)
                  {
                      return r.m_kind == ScriptAssetKind::FX && r.m_name == std::optional<std::string>("fire/fixture_burn");
                  })
          == 1u);
    CHECK(CountIf(references,
                  [](const ScriptAssetReference& r)
                  {
                      return r.m_kind == ScriptAssetKind::WEAPON && r.m_name == std::optional<std::string>("fixture_rifle_mp");
                  })
          == 1u);
    CHECK(CountIf(references,
                  [](const ScriptAssetReference& r)
                  {
                      return r.m_name == std::optional<std::string>("fixture_commented");
                  })
          == 0u);

    std::vector<std::string> files;
    for (const auto& file : analysis->m_files)
        files.emplace_back(ScriptPathOf(file.m_path) + (file.m_include ? "" : "::" + file.m_function));
    CHECK(files
          == std::vector<std::string>{
              "maps/mp/_utility.gsc",
              "common_scripts/utility.gsc",
              "maps/mp/mp_fixture_fx.gsc::main",
              "maps/mp/gametypes/_hud_util.gsc::createfontstring",
              "maps/mp/_utility.gsc::playsoundonplayers",
          });

    const auto called = [&analysis](const std::string& name, const bool method)
    {
        return std::ranges::any_of(analysis->m_calls,
                                   [&name, method](const ScriptCall& call)
                                   {
                                       return call.m_name == name && call.m_method == method;
                                   });
    };
    CHECK(called("getentarray", false));
    CHECK(called("crate_think", true));
    CHECK(called("giveweapon", true));
    CHECK(called("setmodel", true));
    CHECK(called("array_thread", false));
    CHECK(called("precachemodel", false));
    CHECK(!called("return", false));
    CHECK(!called("for", false));

    CHECK(!AnalyzeScript("main()\n{\n}\n}\n"));
    CHECK(!AnalyzeScript("main()\n{\n"));
    CHECK(!AnalyzeScript("#include maps\\mp\\_utility\nmain() {}\n"));
}

TEST_CASE("GSC script rewriting changes only resolved references and keeps every other byte", "[porting][iw3][iw4][scripts]")
{
    const std::string text = FIXTURE_SCRIPT;
    const auto analysis = AnalyzeScript(text);
    REQUIRE(analysis);
    const auto rewritten = RewriteScript(
        text,
        *analysis,
        [](const ScriptAssetKind kind, const std::string& name) -> std::optional<std::string>
        {
            if (kind == ScriptAssetKind::XMODEL && name == "fixture_crate")
                return "porting_iw3_crate";
            if (kind == ScriptAssetKind::XMODEL && name == "fixture_barrel")
                return "porting_iw3_barrel";
            if (kind == ScriptAssetKind::WEAPON)
                return "porting_iw3_rifle_mp";
            return std::nullopt;
        },
        [](const std::string& path) -> std::optional<std::string>
        {
            if (path == "maps/mp/mp_fixture_fx.gsc")
                return "maps/mp/mp_renamed_fx.gsc";
            return std::nullopt;
        });
    REQUIRE(rewritten);

    std::string expected = text;
    const auto replace = [&expected](const std::string& from, const std::string& to)
    {
        for (auto at = expected.find(from); at != std::string::npos; at = expected.find(from, at + to.size()))
            expected.replace(at, from.size(), to);
    };
    replace(R"(precacheModel( "fixture_crate" ))", R"(precacheModel( "porting_iw3_crate" ))");
    replace(R"(setModel( "fixture_crate" ))", R"(setModel( "porting_iw3_crate" ))");
    replace(R"("fixture_" + "barrel")", R"("porting_iw3_barrel")");
    replace(R"("fixture_rifle_mp")", R"("porting_iw3_rifle_mp")");
    replace(R"(maps\mp\mp_fixture_fx::main)", R"(maps\mp\mp_renamed_fx::main)");
    CHECK(*rewritten == expected);
    CHECK(rewritten->contains("/* precacheModel( \"fixture_commented\" ); */"));
    CHECK(rewritten->contains("level.sound = \"fixture_alarm\";"));

    const auto unwritable = RewriteScript(
        text,
        *analysis,
        [](ScriptAssetKind, const std::string&) -> std::optional<std::string>
        {
            return std::nullopt;
        },
        [](const std::string&) -> std::optional<std::string>
        {
            return "maps/mp/has space.gsc";
        });
    CHECK(!unwritable);
}

TEST_CASE("The builtin tables separate what IW3 and IW4 define", "[porting][iw3][iw4][scripts]")
{
    CHECK(IsIw3Function("loadfx"));
    CHECK(IsIw4Function("loadfx"));
    CHECK(IsIw3Method("playsound"));
    CHECK(IsIw4Method("playsound"));
    CHECK(IsIw3Method("getstat"));
    CHECK(!IsIw4Method("getstat"));
    CHECK(IsIw3Function("setvotestring"));
    CHECK(!IsIw4Function("setvotestring"));
    CHECK(IsIw4Function("visionsetnaked"));
    CHECK(!IsIw4Function("getorigin"));
    CHECK(IsIw4Method("getorigin"));
}
