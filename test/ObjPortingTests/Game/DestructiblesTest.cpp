#include "Game/IW3IW4/Destructibles.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace porting::iw3_iw4;

namespace
{
    constexpr auto TYPES_TEXT = R"(#include maps\mp\_destructible;
#using_animtree( "crates" );

makeType( destructibleType )
{
	infoIndex = getInfoIndex( destructibleType );
	if ( infoIndex >= 0 )
	{
		return infoIndex;
	}

	switch( destructibleType )
	{
		case "xw_crate_red":
			xw_crate( "red" );
			break;
		case "xw_crate_blue":
		case "xw_crate_teal":
			xw_crate( "blue" );
			break;
		case "xw_lamp":
			xw_lamp( destructibleType );
			break;
		case "xw_barrel":
			return -1;
		default:
			assertMsg( "no such type" );
			break;
	}

	infoIndex = getInfoIndex( destructibleType );
	assert( infoIndex >= 0 );
	return infoIndex;
}

getInfoIndex( destructibleType )
{
	if ( !isdefined( level.destructible_type ) )
		return -1;
	if ( level.destructible_type.size == 0 )
		return -1;

	for( i = 0 ; i < level.destructible_type.size ; i++ )
	{
		if ( destructibleType == level.destructible_type[ i ].v[ "type" ] )
			return i;
	}

	return -1;
}

xw_crate( color )
{
	destructible_create( "xw_crate_" + color, 150, undefined, 16, "no_melee" );
		destructible_loopfx( "tag_fx", "xw/crate_smoke", 0.5 );
	destructible_state( undefined, "XW_Crate_" + color + "_Broken", 50 );
		destructible_fx( "tag_fx", "xw/crate_burst", false );
		destructible_sound( "xw_crate_break", "splash" );
		destructible_explode( 100, 200, 128, 10, 60 );
		destructible_anim( %xw_crate_open, #animtree, "setanimknob" );
	lid = "tag_lid";
	destructible_part( lid, "xw_crate_" + color + "_lid", 20, undefined, undefined, undefined, 0.5, 1.5 );
		destructible_physics();
	destructible_part( "tag_light", "xw_crate_light", -1 );
		destructible_healthdrain( 5, 0.25 );
		destructible_loopsound( "xw_crate_hum" );
		destructible_state( lid + "_d", undefined, undefined, "xw_crate_" + color + "_lid" );
}

xw_lamp( type )
{
	destructible_create( type, 40 );
	destructible_state( undefined, "xw_lamp_off" );
		destructible_fx( "tag_bulb", "xw/crate_burst" );
}
)";

    std::string With(std::string text, const std::string& from, const std::string& to)
    {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }

    const DestructibleType& Type(const std::vector<DestructibleType>& types, const std::string& name)
    {
        const auto found = std::ranges::find(types, name, &DestructibleType::m_name);
        REQUIRE(found != types.end());
        return *found;
    }

    std::string Refusal(const std::string& text, const std::vector<std::string>& types)
    {
        const auto result = EvaluateIw3DestructibleTypes(text, types);
        REQUIRE(!result);
        return result.error();
    }

    TEST_CASE("IW3 destructible types evaluate to the steps their type functions take, with names joined and arguments in place",
              "[porting][iw3][iw4][scripts][destructibles]")
    {
        const auto types = EvaluateIw3DestructibleTypes(TYPES_TEXT, {"xw_crate_red", "xw_crate_blue", "xw_lamp"});
        if (!types)
            FAIL(types.error());
        REQUIRE(types->size() == 3u);

        const auto& red = Type(*types, "xw_crate_red");
        CHECK(red.m_created);
        REQUIRE(red.m_steps.size() == 13u);
        CHECK(red.m_steps[0]
              == DestructibleStep{
                  DestructibleOperation::CREATE,
                  {{DestructibleValueKind::STRING, "xw_crate_red"},
                            {DestructibleValueKind::NUMBER, "150"},
                            {DestructibleValueKind::UNDEFINED, ""},
                            {DestructibleValueKind::NUMBER, "16"},
                            {DestructibleValueKind::STRING, "no_melee"}},
                  54u
        });
        CHECK(red.m_steps[2].m_arguments[1] == DestructibleValue{DestructibleValueKind::STRING, "XW_Crate_red_Broken"});
        CHECK(red.m_steps[3].m_arguments[2] == DestructibleValue{DestructibleValueKind::NUMBER, "false"});
        CHECK(red.m_steps[6].m_operation == DestructibleOperation::ANIM);
        CHECK(red.m_steps[6].m_arguments[0] == DestructibleValue{DestructibleValueKind::ANIMATION, "xw_crate_open"});
        CHECK(red.m_steps[6].m_arguments[1] == DestructibleValue{DestructibleValueKind::ANIMTREE, "crates"});
        CHECK(red.m_steps[7].m_arguments[0] == DestructibleValue{DestructibleValueKind::STRING, "tag_lid"});
        CHECK(red.m_steps[9].m_arguments[2] == DestructibleValue{DestructibleValueKind::NUMBER, "-1"});
        CHECK(red.m_steps[12].m_arguments[0] == DestructibleValue{DestructibleValueKind::STRING, "tag_lid_d"});

        const auto& blue = Type(*types, "xw_crate_blue");
        CHECK(blue.m_created);
        CHECK(blue.m_steps.size() == 13u);
        CHECK(blue.m_steps[2].m_arguments[1] == DestructibleValue{DestructibleValueKind::STRING, "XW_Crate_blue_Broken"});

        const auto& lamp = Type(*types, "xw_lamp");
        CHECK(lamp.m_created);
        CHECK(lamp.m_steps[0].m_arguments[0] == DestructibleValue{DestructibleValueKind::STRING, "xw_lamp"});
    }

    TEST_CASE("IW3 destructible types that IW3 leaves undefined evaluate to types without steps", "[porting][iw3][iw4][scripts][destructibles]")
    {
        const auto types = EvaluateIw3DestructibleTypes(TYPES_TEXT, {"xw_barrel", "xw_unknown"});
        if (!types)
            FAIL(types.error());
        REQUIRE(types->size() == 2u);
        for (const auto& type : *types)
        {
            CHECK(!type.m_created);
            CHECK(type.m_steps.empty());
        }
    }

    TEST_CASE("The references of destructible types name lowered models, effects and sounds", "[porting][iw3][iw4][scripts][destructibles]")
    {
        const auto types = EvaluateIw3DestructibleTypes(TYPES_TEXT, {"xw_crate_red", "xw_lamp"});
        REQUIRE(types);
        std::vector<std::pair<ScriptAssetKind, std::string>> references;
        for (const auto& reference : DestructibleReferences(*types))
            references.emplace_back(reference.m_kind, reference.m_name);
        const std::vector<std::pair<ScriptAssetKind, std::string>> expected{
            {ScriptAssetKind::FX,     "xw/crate_smoke"     },
            {ScriptAssetKind::XMODEL, "xw_crate_red_broken"},
            {ScriptAssetKind::FX,     "xw/crate_burst"     },
            {ScriptAssetKind::SOUND,  "xw_crate_break"     },
            {ScriptAssetKind::XMODEL, "xw_crate_red_lid"   },
            {ScriptAssetKind::XMODEL, "xw_crate_light"     },
            {ScriptAssetKind::SOUND,  "xw_crate_hum"       },
            {ScriptAssetKind::XMODEL, "xw_lamp_off"        },
            {ScriptAssetKind::FX,     "xw/crate_burst"     },
        };
        CHECK(references == expected);
    }

    TEST_CASE("Destructible types are written for the IW4x service with their references renamed", "[porting][iw3][iw4][scripts][destructibles]")
    {
        const auto types = EvaluateIw3DestructibleTypes(TYPES_TEXT, {"xw_barrel", "xw_lamp"});
        REQUIRE(types);
        const auto text = WriteDestructibleTypes(*types,
                                                 [](const ScriptAssetKind kind, const std::string& name)
                                                 {
                                                     return std::string(ScriptAssetKindName(kind)) + ":" + name;
                                                 });
        CHECK(text
              == "#include iw4x\\compatibility\\iw3\\destructible;\n\ntypes( type )\n{\n\tswitch ( type )\n\t{\n\t\tcase \"xw_lamp\":\n"
                 "\t\t\tdestructible_create( \"xw_lamp\", 40 );\n"
                 "\t\t\tdestructible_state( undefined, \"xmodel:xw_lamp_off\" );\n"
                 "\t\t\tdestructible_fx( \"tag_bulb\", \"fx:xw/crate_burst\" );\n"
                 "\t\t\tbreak;\n\t}\n}\n");

        CHECK(DestructibleInitStatement("maps/mp/mp_iw3_scripted_destructible_types.gsc")
              == "iw4x\\compatibility\\iw3\\destructible::init( maps\\mp\\mp_iw3_scripted_destructible_types::types );");
    }

    TEST_CASE("Destructible type functions outside what the IW4x service supports are refused", "[porting][iw3][iw4][scripts][destructibles]")
    {
        SECTION("an operation the service doesn't support")
        {
            CHECK(Refusal(With(TYPES_TEXT, "destructible_physics();", "destructible_spin( 2 );"), {"xw_crate_red"})
                      .contains("calls destructible_spin, which is not an operation of IW3's destructibles service the IW4x service supports"));
        }
        SECTION("a statement the converter can't evaluate")
        {
            CHECK(Refusal(With(TYPES_TEXT, "\tlid = \"tag_lid\";", "\tif ( color == \"red\" )\n\t\tlid = \"tag_lid\";"), {"xw_crate_red"})
                      .contains("has the statement \"if\", which the converter can't evaluate"));
        }
        SECTION("a value computed by a call")
        {
            CHECK(Refusal(With(TYPES_TEXT, "\"xw_crate_\" + color + \"_lid\", 20", "tolower( color ), 20"), {"xw_crate_red"})
                      .contains("has \"tolower\" in an expression"));
        }
        SECTION("a name nothing assigns")
        {
            CHECK(Refusal(With(TYPES_TEXT, "destructible_part( lid,", "destructible_part( cover,"), {"xw_crate_red"})
                      .contains("reads cover, which nothing before it assigns"));
        }
        SECTION("too many arguments")
        {
            CHECK(Refusal(With(TYPES_TEXT, "destructible_physics();", "destructible_physics( 1 );"), {"xw_crate_red"})
                      .contains("passes destructible_physics 1 arguments, and it takes 0"));
        }
        SECTION("a type function that creates another type")
        {
            CHECK(Refusal(With(TYPES_TEXT, "xw_crate( \"red\" );", "xw_crate( \"green\" );"), {"xw_crate_red"}).contains("creates a type of another name"));
            CHECK(Refusal(TYPES_TEXT, {"xw_crate_teal"}).contains("the type function for \"xw_crate_teal\" on line 54 creates a type of another name"));
        }
        SECTION("an operation before its type is created")
        {
            CHECK(Refusal(With(TYPES_TEXT, "\tdestructible_create( type, 40 );\n", "\tdestructible_physics();\n\tdestructible_create( type, 40 );\n"),
                          {"xw_lamp"})
                      .contains("calls destructible_physics before it creates its type"));
        }
        SECTION("a lookup that isn't IW3's")
        {
            CHECK(Refusal(With(TYPES_TEXT, "return i;", "return i + 1;"), {"xw_lamp"}).contains("its getInfoIndex is not IW3's"));
        }
        SECTION("a makeType that doesn't start as IW3's")
        {
            CHECK(Refusal(With(TYPES_TEXT, "if ( infoIndex >= 0 )", "if ( infoIndex > 0 )"), {"xw_lamp"}).contains("doesn't start as IW3's does"));
        }
        SECTION("a default case that does more than IW3's")
        {
            CHECK(Refusal(With(TYPES_TEXT, "assertMsg( \"no such type\" );", "xw_lamp( destructibleType );"), {"xw_unknown"})
                      .contains("its default case for the type \"xw_unknown\" does more than IW3's"));
        }
        SECTION("a case that calls a function its script doesn't define")
        {
            CHECK(Refusal(With(TYPES_TEXT, "xw_lamp( destructibleType );", "xw_post( destructibleType );"), {"xw_lamp"})
                      .contains("calls xw_post for the type \"xw_lamp\", which its script doesn't define as a type"));
        }
    }

    TEST_CASE("A destructibles runtime other than IW3's is refused", "[porting][iw3][iw4][scripts][destructibles]")
    {
        const auto checked = CheckIw3DestructibleRuntime("init()\n{\n}\n");
        REQUIRE(!checked);
        CHECK(checked.error().contains("is not IW3's, the runtime the IW4x service implements"));
    }
} // namespace
