#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/GlobalEffects.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW4/IW4.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace porting::iw3_iw4;

namespace
{
    constexpr auto TABLE_TEXT = R"(#include common_scripts\utility;

main()
{
	startDelay = randomfloatrange( -12, -8.5 );
	pulse = -2;

	global_FX( "xw_lamp_origin", "xw_lamp_glow", "xw/lamp_glow", startDelay );
	global_FX( "xw_brazier_origin", "xw_brazier_fire", "xw/brazier_fire", startDelay, "xw_brazier_crackle" );
	global_FX( "xw_beacon_origin", "xw_beacon_blink", "xw/beacon_blink", pulse );
	global_FX( "xw_post_origin", "xw_lamp_glow", "xw/post_glow", 0 );
	global_FX( "xw_lamp_origin", "xw_lamp_glow_twice", "xw/lamp_glow", startDelay );
}

global_FX( targetname, fxName, fxFile, delay, soundalias )
{
}

global_FX_create( fxName, fxFile, delay, soundalias )
{
}
)";

    std::string With(std::string text, const std::string& from, const std::string& to)
    {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }

    std::string Refusal(const std::string& text)
    {
        const auto result = EvaluateGlobalEffects(text);
        REQUIRE(!result);
        return result.error();
    }

    std::optional<std::string> StockScript(const char* variable, const std::string& path)
    {
        const auto* root = std::getenv(variable);
        if (!root)
            return std::nullopt;
        const auto zone = stock_test::LoadStockZone(std::filesystem::path(root) / "zone" / "english", "common_mp");
        if (std::string_view(variable) == "OAT_IW3_PATH")
        {
            const auto* asset = zone->m_pools.GetAsset<IW3::AssetRawFile>(path);
            if (!asset || !asset->Asset()->buffer)
                return std::nullopt;
            return std::string(asset->Asset()->buffer, static_cast<std::size_t>(asset->Asset()->len));
        }
        const auto* asset = zone->m_pools.GetAsset<IW4::AssetRawFile>(path);
        if (!asset)
            return std::nullopt;
        return Iw4RawFileText(*asset->Asset());
    }

    TEST_CASE("An IW3 global effects table evaluates to its placements in order, with one random start delay", "[porting][iw3][iw4][scripts][globalfx]")
    {
        const auto table = EvaluateGlobalEffects(TABLE_TEXT);
        if (!table)
            FAIL(table.error());
        REQUIRE(table->m_start_delay);
        CHECK(table->m_start_delay->first == "-12");
        CHECK(table->m_start_delay->second == "-8.5");
        const std::vector<GlobalEffect> expected{
            {"xw_lamp_origin",    "xw_lamp_glow",       "xw/lamp_glow",    std::nullopt, std::nullopt,         8u },
            {"xw_brazier_origin", "xw_brazier_fire",    "xw/brazier_fire", std::nullopt, "xw_brazier_crackle", 9u },
            {"xw_beacon_origin",  "xw_beacon_blink",    "xw/beacon_blink", "-2",         std::nullopt,         10u},
            {"xw_post_origin",    "xw_lamp_glow",       "xw/post_glow",    "0",          std::nullopt,         11u},
            {"xw_lamp_origin",    "xw_lamp_glow_twice", "xw/lamp_glow",    std::nullopt, std::nullopt,         12u},
        };
        CHECK(table->m_effects == expected);
    }

    TEST_CASE("Selecting a map's placements keeps the rows of the targetnames its structs carry, and the start delay only when one of them draws it",
              "[porting][iw3][iw4][scripts][globalfx]")
    {
        const auto table = EvaluateGlobalEffects(TABLE_TEXT);
        REQUIRE(table);

        const auto lamps = SelectGlobalEffects(*table, {"xw_lamp_origin", "xw_unrelated"});
        REQUIRE(lamps.m_effects.size() == 2u);
        CHECK(lamps.m_effects[0].m_id == "xw_lamp_glow");
        CHECK(lamps.m_effects[1].m_id == "xw_lamp_glow_twice");
        CHECK(lamps.m_start_delay == table->m_start_delay);

        const auto beacons = SelectGlobalEffects(*table, {"xw_beacon_origin"});
        REQUIRE(beacons.m_effects.size() == 1u);
        CHECK(!beacons.m_start_delay);

        CHECK(SelectGlobalEffects(*table, {"XW_LAMP_ORIGIN"}).m_effects.empty());
        CHECK(SelectGlobalEffects(*table, {}).m_effects.empty());
    }

    TEST_CASE("The references of global effects name every effect and sound once per placement", "[porting][iw3][iw4][scripts][globalfx]")
    {
        const auto table = EvaluateGlobalEffects(TABLE_TEXT);
        REQUIRE(table);
        const auto references = GlobalEffectReferences(SelectGlobalEffects(*table, {"xw_brazier_origin", "xw_beacon_origin"}));
        REQUIRE(references.size() == 3u);
        CHECK(references[0].m_kind == ScriptAssetKind::FX);
        CHECK(references[0].m_name == "xw/brazier_fire");
        CHECK(references[0].m_targetname == "xw_brazier_origin");
        CHECK(references[0].m_line == 9u);
        CHECK(references[1].m_kind == ScriptAssetKind::SOUND);
        CHECK(references[1].m_name == "xw_brazier_crackle");
        CHECK(references[2].m_kind == ScriptAssetKind::FX);
        CHECK(references[2].m_name == "xw/beacon_blink");
    }

    TEST_CASE("Global effects are written for the IW4x service with their references renamed and their claims", "[porting][iw3][iw4][scripts][globalfx]")
    {
        const auto table = EvaluateGlobalEffects(TABLE_TEXT);
        REQUIRE(table);
        const auto selected = SelectGlobalEffects(*table, {"xw_brazier_origin", "xw_beacon_origin"});
        const auto text = WriteGlobalEffects(selected,
                                             {"xw_brazier_origin", "xw_beacon_origin", "xw_native_only"},
                                             [](const ScriptAssetKind kind, const std::string& name)
                                             {
                                                 return kind == ScriptAssetKind::FX ? "private/" + name : name + "_private";
                                             });
        CHECK(text
              == "#include iw4x\\compatibility\\iw3\\global_fx;\n\neffects()\n{\n"
                 "\tstart_delay( -12, -8.5 );\n"
                 "\teffect( \"xw_brazier_origin\", \"xw_brazier_fire\", \"private/xw/brazier_fire\", undefined, \"xw_brazier_crackle_private\" );\n"
                 "\teffect( \"xw_beacon_origin\", \"xw_beacon_blink\", \"private/xw/beacon_blink\", -2 );\n"
                 "\tclaim( \"xw_brazier_origin\" );\n"
                 "\tclaim( \"xw_beacon_origin\" );\n"
                 "\tclaim( \"xw_native_only\" );\n"
                 "}\n");
        CHECK(GlobalEffectsInitStatement("maps/mp/mp_iw3_scripted_global_fx.gsc")
              == "iw4x\\compatibility\\iw3\\global_fx::init( maps\\mp\\mp_iw3_scripted_global_fx::effects );");
    }

    TEST_CASE("Global effects tables outside what the IW4x service supports are refused", "[porting][iw3][iw4][scripts][globalfx]")
    {
        SECTION("an operation the service doesn't support")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\tpulse = -2;", "\tglobal_loopFX( \"xw\" );"))
                  == "main on line 6 calls global_loopFX, which is not an operation of IW3's global effects service the IW4x service supports");
        }
        SECTION("a statement the converter can't evaluate")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\tpulse = -2;", "\tif ( level.xw )\n\t\tpulse = -2;"))
                  == "main on line 6 has the statement \"if\", which the converter can't evaluate");
        }
        SECTION("a second random start delay")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\tpulse = -2;", "\tpulse = randomfloatrange( -2, -1 );"))
                  == "main on line 6 draws a second random start delay, and the IW4x service draws one per level as IW3 does");
        }
        SECTION("a value computed by another call")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\tpulse = -2;", "\tpulse = randomint( 2 );"))
                  == "main on line 6 assigns the value of randomint, which the converter can't evaluate");
        }
        SECTION("a name nothing assigns")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\tpulse = -2;\n", "")) == "main on line 9 reads pulse, which nothing before it assigns");
        }
        SECTION("too few arguments")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\"xw/post_glow\", 0 );", "\"xw/post_glow\" );"))
                  == "main on line 11 passes global_FX 3 arguments, and it takes 4 or 5");
        }
        SECTION("a delay that isn't a number")
        {
            CHECK(Refusal(With(TABLE_TEXT, "\"xw/post_glow\", 0 );", "\"xw/post_glow\", \"0\" );"))
                  == "main on line 11 passes global_FX a delay that isn't a number");
        }
        SECTION("a sound that isn't a string")
        {
            CHECK(Refusal(With(TABLE_TEXT, "startDelay, \"xw_brazier_crackle\" );", "startDelay, pulse );"))
                  == "main on line 9 passes global_FX argument 5 that isn't a string");
        }
        SECTION("a main with parameters")
        {
            CHECK(Refusal(With(TABLE_TEXT, "main()", "main( map )")) == "it doesn't define main without parameters");
        }
    }

    TEST_CASE("A global effects runtime other than IW3's is refused", "[porting][iw3][iw4][scripts][globalfx]")
    {
        const auto checked = CheckIw3GlobalEffectsRuntime(TABLE_TEXT);
        REQUIRE(!checked);
        CHECK(checked.error().starts_with("its global_FX is not IW3's, which the IW4x service implements (fingerprint "));
        CHECK(CheckIw3GlobalEffectsRuntime("main()\n{\n}\n").error() == "it doesn't define global_FX");
    }

    TEST_CASE("IW3's stock global effects runtime passes the gate and its table evaluates", "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        const auto iw3 = StockScript("OAT_IW3_PATH", "maps/mp/_global_fx.gsc");
        if (!iw3)
            SKIP("OAT_IW3_PATH must be set");
        const auto checked = CheckIw3GlobalEffectsRuntime(*iw3);
        if (!checked)
            FAIL(checked.error());
        const auto table = EvaluateGlobalEffects(*iw3);
        if (!table)
            FAIL(table.error());
        CHECK(table->m_effects.size() == 9u);
        REQUIRE(table->m_start_delay);
        CHECK(table->m_start_delay->first == "-20");
        CHECK(table->m_start_delay->second == "-15");
        for (const auto& effect : table->m_effects)
            CHECK(!effect.m_delay);
    }

    TEST_CASE("IW4's stock global effects table evaluates, and its placing functions are IW3's token for token", "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        const auto iw4 = StockScript("OAT_IW4_PATH", "maps/mp/_global_fx.gsc");
        if (!iw4)
            SKIP("OAT_IW4_PATH must be set");
        const auto table = EvaluateGlobalEffects(*iw4);
        if (!table)
            FAIL(table.error());
        CHECK(table->m_effects.size() > 9u);
        CHECK(table->m_start_delay);
        CHECK(CheckIw3GlobalEffectsRuntime(*iw4));
        CHECK(std::ranges::any_of(table->m_effects,
                                  [](const GlobalEffect& effect)
                                  {
                                      return effect.m_delay == "-2";
                                  }));
    }
} // namespace
