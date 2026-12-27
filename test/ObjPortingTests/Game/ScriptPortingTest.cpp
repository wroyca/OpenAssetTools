#include "FxTestUtils.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/ScriptCompatibility.h"
#include "Game/IW3IW4/ScriptReferences.h"
#include "Game/IW3ToIW4/Script/ScriptConverterIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SoundTestUtils.h"
#include "StockTestUtils.h"
#include "XModelTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <format>
#include <map>
#include <string>
#include <vector>

using namespace porting_test;
using namespace image_test;
using namespace material_test;
using namespace xmodel_test;

namespace
{
    constexpr auto MAP_SCRIPT = "maps/mp/mp_scripted.gsc";
    constexpr auto RENAMED_SCRIPT = "maps/mp/mp_iw3_scripted.gsc";

    constexpr auto MAP_SCRIPT_TEXT = R"(#include maps\mp\_scripted_util;

main()
{
	maps\mp\mp_scripted_fx::main();
	visionSetNaked( "mp_scripted", 0 );
	setExpFog( 500, 3000, 0.5, 0.25, 0.125, 0 );
	maps\mp\_load::main();
	maps\mp\_compass::setupMiniMap( "scripted_mtl" );
	game["allies"] = "sas";
	game["axis"] = "russian";
	level.crateModel = "scripted_crate";
	precacheModel( level.crateModel );
	crates = getentarray( "crate", "targetname" );
	array_thread( crates, ::crate_think );
/#
	if ( getdvar( "scripted_debug" ) == "1" )
		println( "crates: " + crates.size );
#/
}

crate_think()
{
	self setModel( "scripted_crate" );
	helper();
}

stats()
{
	return self getStat( 2301 );
}
)";

    constexpr auto FX_SCRIPT_TEXT = R"(main()
{
	level.scripted = true;
}
)";

    constexpr auto UTIL_SCRIPT_TEXT = R"(#include maps\mp\_scripted_more;

helper()
{
	more();
}

array_thread( entities, process )
{
	for ( i = 0; i < entities.size; i++ )
		entities[ i ] thread [[ process ]]();
}
)";

    constexpr auto MORE_SCRIPT_TEXT = R"(more()
{
	maps\mp\mp_scripted_fx::main();
}
)";

    constexpr auto IW3_VISION_TEXT = "r_glow\t\t\t\"1\"\r\n"
                                     "r_glowRadius0\t\t\"6\"\r\n"
                                     "r_glowBloomCutoff\t\"0.431\"\r\n"
                                     "// a comment\r\n"
                                     "r_filmEnable\t\t\"1\"\r\n"
                                     "r_filmContrast\t\t\"1.5\"\r\n"
                                     "/*\r\n"
                                     "r_filmContrast\t\t\"9\"\r\n"
                                     "*/\r\n"
                                     "r_filmContrast\t\t\"2\"\r\n"
                                     "r_filmLightTint\t\t\"1 0.9 0.8\"\r\n";

    constexpr auto IW4_VISION_TEXT = "r_glow \"1\"\n"
                                     "r_glowRadius0 \"6\"\n"
                                     "r_glowBloomCutoff \"0.6879358\"\n"
                                     "r_filmEnable \"1\"\n"
                                     "r_filmContrast \"1.5\"\n"
                                     "r_filmLightTint \"1 0.9 0.8\"\n";

    constexpr auto MAP_ENTITIES = R"({
"classname" "worldspawn"
}
{
"classname" "script_model"
"model" "scripted_crate"
"origin" "0 0 0"
"targetname" "crate"
}
)";

    constexpr auto IW4_TEAMS_TEXT = R"(getTeamCharacters( team )
{
	switch ( game[ team ] )
	{
		case "iw3_sas_woodland":
			return 1;
		case "iw3_spetsnaz_woodland":
			return 2;
	}
	return 0;
}
)";

    constexpr auto DESTRUCTIBLE_TEXT = R"(init()
{
	level.destructibles = getentarray( "destructible", "targetname" );
}
)";

    const ModelSpec MODEL_SPEC{
        .m_bone_count = 1,
        .m_root_bone_count = 1,
        .m_surfaces = {SurfaceSpec{}},
        .m_lod_count = 1,
        .m_coll_lod = 0,
        .m_coll_surfs = 1,
    };

    struct ScriptFixture
    {
        std::map<std::string, std::string> m_map_scripts{
            {MAP_SCRIPT,                   MAP_SCRIPT_TEXT },
            {"maps/mp/mp_scripted_fx.gsc", FX_SCRIPT_TEXT  },
            {"maps/mp/_scripted_util.gsc", UTIL_SCRIPT_TEXT},
            {"maps/mp/_scripted_more.gsc", MORE_SCRIPT_TEXT},
        };
        std::map<std::string, std::string> m_common_scripts{
            {"maps/mp/_load.gsc",         "main()\n{\n}\n"                  },
            {"maps/mp/_compass.gsc",      "setupMiniMap( material )\n{\n}\n"},
            {"maps/mp/_destructible.gsc", DESTRUCTIBLE_TEXT                 },
        };
        std::map<std::string, std::string> m_stock_scripts{
            {"maps/mp/_load.gsc",                "main()\n{\n}\n"                  },
            {"maps/mp/_compass.gsc",             "setupMiniMap( material )\n{\n}\n"},
            {"maps/mp/gametypes/_teams.gsc",     IW4_TEAMS_TEXT                    },
            {"common_scripts/_destructible.gsc", DESTRUCTIBLE_TEXT                 },
        };
        std::string m_entities = MAP_ENTITIES;
        std::string m_vision = IW3_VISION_TEXT;
        std::vector<std::string> m_maps_table{"mp_scripted", "woodland", "woodland"};
        bool m_iw4x = true;
        bool m_destructible_assets = false;
        bool m_global_effect_assets = false;
        bool m_stock_brazier = false;
        bool m_stock_lid = false;
        bool m_stock_sound = false;

        void SetMapScript(const std::string& text)
        {
            m_map_scripts[MAP_SCRIPT] = text;
        }

        void Insert(const std::string& statement)
        {
            auto& text = m_map_scripts[MAP_SCRIPT];
            const std::string anchor = "\tcrates = getentarray";
            text.insert(text.find(anchor), "\t" + statement + "\n");
        }

        void Append(const std::string& function)
        {
            m_map_scripts[MAP_SCRIPT] += "\n" + function;
        }
    };

    void AddIW3Script(Zone& zone, const std::string& name, const std::string& text)
    {
        auto& memory = zone.Memory();
        auto* file = memory.Alloc<IW3::RawFile>();
        file->name = memory.Dup(name.c_str());
        file->len = static_cast<int>(text.size());
        file->buffer = memory.Dup(text.c_str());
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
    }

    void AddIW4Script(Zone& zone, const std::string& name, const std::string& text)
    {
        auto& memory = zone.Memory();
        auto* file = memory.Alloc<IW4::RawFile>();
        file->name = memory.Dup(name.c_str());
        file->compressedLen = 0;
        file->len = static_cast<int>(text.size());
        file->data.buffer = memory.Dup(text.c_str());
        zone.m_pools.AddAsset(IW4::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
    }

    void AddMapsTable(Zone& zone, const std::vector<std::string>& row)
    {
        auto& memory = zone.Memory();
        auto* table = memory.Alloc<IW3::StringTable>();
        table->name = memory.Dup("mp/mapsTable.csv");
        table->columnCount = static_cast<int>(row.size());
        table->rowCount = 1;
        auto** values = memory.Alloc<const char*>(row.size());
        for (auto i = 0u; i < row.size(); i++)
            values[i] = memory.Dup(row[i].c_str());
        table->values = values;
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_STRINGTABLE, table->name, table, {}, {}, {});
    }

    struct ScriptSources
    {
        std::unique_ptr<Zone> m_map;
        std::unique_ptr<Zone> m_common;

        [[nodiscard]] porting::SourceScope Scope() const
        {
            return porting::SourceScope(*m_map, std::vector<const Zone*>{m_common.get()});
        }
    };

    ScriptSources CreateSources(const ScriptFixture& fixture)
    {
        ScriptSources sources{CreateSourceZone(GameId::IW3, "mp_scripted"), CreateSourceZone(GameId::IW3, "common_mp")};
        auto& map = *sources.m_map;
        auto* techset = AddIW3Techset2d(map);
        auto* image = AddIW3Image(map, "scripted_col", ImageSpec{});
        auto* material = AddIW3Material2d(map, "scripted_mtl", image, techset);
        AddIW3Model(map, "scripted_crate", MODEL_SPEC, {material}, nullptr, false);
        if (fixture.m_destructible_assets)
        {
            AddIW3Model(map, "scripted_crate_broken", MODEL_SPEC, {material}, nullptr, false);
            AddIW3Model(map, "scripted_crate_lid", MODEL_SPEC, {material}, nullptr, false);
            fx_test::AddEffect<IW3::FxEffectDef>(
                map, "xw/crate_smoke", {}, {fx_test::MakeElem<IW3::FxEffectDef>(map, fx_test::FxGame<IW3::FxEffectDef>::OMNI, 1)});
            sound_test::AddDefaultSoundList<IW3::snd_alias_list_t>(map, "xw_crate_break");
        }
        if (fixture.m_global_effect_assets)
        {
            fx_test::AddEffect<IW3::FxEffectDef>(
                map, "xw/lamp_glow", {}, {fx_test::MakeElem<IW3::FxEffectDef>(map, fx_test::FxGame<IW3::FxEffectDef>::OMNI, 2)});
            fx_test::AddEffect<IW3::FxEffectDef>(
                map, "xw/brazier_fire", {}, {fx_test::MakeElem<IW3::FxEffectDef>(map, fx_test::FxGame<IW3::FxEffectDef>::OMNI, 3)});
            sound_test::AddDefaultSoundList<IW3::snd_alias_list_t>(map, "xw_brazier_crackle");
        }
        for (const auto& [name, text] : fixture.m_map_scripts)
            AddIW3Script(map, name, text);
        if (!fixture.m_entities.empty())
        {
            auto& memory = map.Memory();
            auto* mapEnts = memory.Alloc<IW3::MapEnts>();
            mapEnts->name = memory.Dup("maps/mp/mp_scripted.d3dbsp");
            mapEnts->entityString = memory.Dup(fixture.m_entities.c_str());
            mapEnts->numEntityChars = static_cast<int>(fixture.m_entities.size() + 1u);
            map.m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, mapEnts->name, mapEnts, {}, {}, {});
        }

        auto& common = *sources.m_common;
        for (const auto& [name, text] : fixture.m_common_scripts)
            AddIW3Script(common, name, text);
        AddIW3Script(common, "vision/mp_scripted.vision", fixture.m_vision);
        if (!fixture.m_maps_table.empty())
            AddMapsTable(common, fixture.m_maps_table);
        return sources;
    }

    std::unique_ptr<Zone> CreateStock(const ScriptFixture& fixture)
    {
        auto stock = CreateSourceZone(GameId::IW4, "ScriptStock");
        auto* techset = AddIW4Techset2d(*stock);
        if (fixture.m_stock_lid)
        {
            auto* image = AddIW4Image(*stock, "stock_lid_col", ImageSpec{});
            auto* material = AddIW4Material2d(*stock, "stock_lid_mtl", image, techset);
            AddIW4Model(*stock,
                        "scripted_crate_lid",
                        ModelSpec{.m_bone_count = 2, .m_root_bone_count = 1, .m_surfaces = {SurfaceSpec{}}, .m_lod_count = 1},
                        {material},
                        nullptr,
                        nullptr);
            fx_test::AddEffect<IW4::FxEffectDef>(
                *stock, "xw/crate_smoke", {}, {fx_test::MakeElem<IW4::FxEffectDef>(*stock, fx_test::FxGame<IW4::FxEffectDef>::OMNI, 5)});
        }
        if (fixture.m_stock_sound)
        {
            auto* list = sound_test::AddDefaultSoundList<IW4::snd_alias_list_t>(*stock, "xw_crate_break");
            list->head[0].volMin = 0.25f;
            list->head[0].volMax = 0.25f;
        }
        if (fixture.m_stock_brazier)
        {
            fx_test::AddEffect<IW4::FxEffectDef>(
                *stock, "xw/brazier_fire", {}, {fx_test::MakeElem<IW4::FxEffectDef>(*stock, fx_test::FxGame<IW4::FxEffectDef>::OMNI, 7)});
        }
        for (const auto& [name, text] : fixture.m_stock_scripts)
            AddIW4Script(*stock, name, text);
        return stock;
    }

    porting::DestinationStock StockOf(const ScriptFixture& fixture, const Zone& stock)
    {
        const porting::DestinationStock plain({&stock});
        return fixture.m_iw4x ? plain.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities()) : plain;
    }

    std::expected<XAssetInfoGeneric*, std::string> PortScripts(const ScriptFixture& fixture, Destination& destination, const Zone& stock)
    {
        const auto sources = CreateSources(fixture);
        porting::AssetPorter porter(sources.Scope(), destination.m_context, StockOf(fixture, stock));
        if (auto error = porter.RenameMap("mp_scripted", "mp_iw3_scripted"))
            return std::unexpected(*error);
        auto result = porter.Port<IW3::AssetRawFile>(MAP_SCRIPT);
        if (result)
            porter.Complete();
        return result;
    }

    std::string Text(const IW4::RawFile& file)
    {
        auto text = porting::iw3_iw4::Iw4RawFileText(file);
        REQUIRE(text);
        return std::move(*text);
    }

    std::string Replace(std::string text, const std::string& from, const std::string& to)
    {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }

    std::string Blank(std::string text, const std::string& from)
    {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        const auto lines = std::ranges::count(from, '\n');
        return text.replace(at, from.size(), std::string(static_cast<std::size_t>(lines), '\n'));
    }

    std::string ExpectedMapScript()
    {
        auto text = std::string(MAP_SCRIPT_TEXT);
        text = Replace(text, R"(#include maps\mp\_scripted_util;)", R"(#include maps\mp\mp_iw3_scripted_scripted_util;)");
        text = Replace(text, R"(maps\mp\mp_scripted_fx::main)", R"(maps\mp\mp_iw3_scripted_fx::main)");
        text = Replace(text, R"(visionSetNaked( "mp_scripted", 0 );)", R"(visionSetNaked( "mp_iw3_scripted", 0 );)");
        text = Replace(text, "0.125, 0 );", "0.125, 1, 0 );");
        text = Replace(text, R"("sas";)", R"("iw3_sas_woodland";)");
        text = Replace(text, R"("russian";)", R"("iw3_spetsnaz_woodland";)");
        text = Blank(text, "/#\n\tif ( getdvar( \"scripted_debug\" ) == \"1\" )\n\t\tprintln( \"crates: \" + crates.size );\n#/");
        text = Blank(text, "stats()\n{\n\treturn self getStat( 2301 );\n}");
        return text;
    }

    std::map<std::string, std::string> ConvertedTexts(const Zone& zone)
    {
        std::map<std::string, std::string> texts;
        for (const auto* asset : zone.m_pools.PoolAssets<IW4::AssetRawFile>())
            texts.emplace(asset->m_name, Text(*asset->Asset()));
        return texts;
    }

    std::string ScriptRefusal(const ScriptFixture& fixture)
    {
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "ScriptRefused");
        const auto result = PortScripts(fixture, destination, *stock);
        REQUIRE(!result);
        CHECK(!destination.m_zone->IsValid());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetRawFile>(RENAMED_SCRIPT));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetRawFile>("vision/mp_iw3_scripted.vision"));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted")));
        return result.error();
    }

    void ExpectRefusal(const ScriptFixture& fixture, const std::string& part)
    {
        const auto error = ScriptRefusal(fixture);
        INFO(error);
        CHECK(error.contains(part));
    }

    TEST_CASE("An IW3 map script ports to IW4 with its nested map scripts under private names, adapted calls, its vision and its compatibility record",
              "[porting][iw3][iw4][scripts]")
    {
        const ScriptFixture fixture;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
            CHECK((*result)->m_name == RENAMED_SCRIPT);
        }

        const auto loaded = WriteAndLoad(destination);
        const auto texts = ConvertedTexts(*loaded);
        const std::map<std::string, std::string> expected{
            {RENAMED_SCRIPT, ExpectedMapScript()},
            {"maps/mp/mp_iw3_scripted_fx.gsc", FX_SCRIPT_TEXT},
            {"maps/mp/mp_iw3_scripted_scripted_util.gsc",
             Replace(UTIL_SCRIPT_TEXT, R"(#include maps\mp\_scripted_more;)", R"(#include maps\mp\mp_iw3_scripted_scripted_more;)")},
            {"maps/mp/mp_iw3_scripted_scripted_more.gsc", Replace(MORE_SCRIPT_TEXT, R"(maps\mp\mp_scripted_fx::main)", R"(maps\mp\mp_iw3_scripted_fx::main)")},
            {"vision/mp_iw3_scripted.vision", IW4_VISION_TEXT},
            {porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted"), "iw4x script compatibility 1\ngameplay iw3_character_sets\n"},
        };
        CHECK(texts == expected);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>("scripted_crate"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetMaterial>("scripted_mtl"));

        const auto record = porting::iw3_iw4::ReadScriptCompatibility(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted")));
        REQUIRE(record);
        CHECK(record->m_iw3_character_sets);

        const ScriptFixture again;
        Destination repeated(GameId::IW4, "mp_iw3_scripted");
        REQUIRE(PortScripts(again, repeated, *stock));
        CHECK(ConvertedTexts(*WriteAndLoad(repeated)) == texts);
    }

    TEST_CASE("Every script, function and asset a converted map script names resolves inside the converted zone or IW4's stock after a reload",
              "[porting][iw3][iw4][scripts]")
    {
        const ScriptFixture fixture;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        REQUIRE(PortScripts(fixture, destination, *stock));
        const auto loaded = WriteAndLoad(destination);

        const auto find = [&loaded, &stock](const std::string& path) -> std::optional<std::string>
        {
            for (const Zone* zone : {static_cast<const Zone*>(loaded.get()), static_cast<const Zone*>(stock.get())})
            {
                if (const auto* asset = zone->m_pools.GetAsset<IW4::AssetRawFile>(path))
                    return Text(*asset->Asset());
            }
            return std::nullopt;
        };

        auto scripts = 0u;
        for (const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetRawFile>())
        {
            if (!asset->m_name.ends_with(".gsc"))
                continue;
            scripts++;
            CAPTURE(asset->m_name);
            const auto analysis = porting::iw3_iw4::AnalyzeScript(Text(*asset->Asset()));
            REQUIRE(analysis);
            for (const auto& file : analysis->m_files)
            {
                const auto path = porting::iw3_iw4::ScriptPathOf(file.m_path);
                CAPTURE(path);
                const auto target = find(path);
                REQUIRE(target);
                CHECK(!path.contains("mp_scripted"));
                if (file.m_include)
                    continue;
                const auto targetAnalysis = porting::iw3_iw4::AnalyzeScript(*target);
                REQUIRE(targetAnalysis);
                CHECK(std::ranges::find(targetAnalysis->m_functions, file.m_function) != targetAnalysis->m_functions.end());
            }
            for (const auto& reference : analysis->m_references)
            {
                CAPTURE(reference.m_function);
                if (reference.m_kind == porting::iw3_iw4::ScriptAssetKind::XMODEL && reference.m_name)
                    CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>(*reference.m_name));
                if (reference.m_kind == porting::iw3_iw4::ScriptAssetKind::VISION && reference.m_name)
                    CHECK(find(std::format("vision/{}.vision", *reference.m_name)));
            }
        }
        CHECK(scripts == 4u);
    }

    TEST_CASE("Porting a map script twice gives the asset it gave the first time", "[porting][iw3][iw4][scripts]")
    {
        const ScriptFixture fixture;
        const auto stock = CreateStock(fixture);
        const auto sources = CreateSources(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        porting::AssetPorter porter(sources.Scope(), destination.m_context, StockOf(fixture, *stock));
        REQUIRE(!porter.RenameMap("mp_scripted", "mp_iw3_scripted"));
        const auto first = porter.Port<IW3::AssetRawFile>(MAP_SCRIPT);
        if (!first)
            FAIL(first.error());
        const auto second = porter.Port<IW3::AssetRawFile>(MAP_SCRIPT);
        REQUIRE(second);
        CHECK(*first == *second);
        porter.Complete();
        CHECK(destination.m_zone->IsValid());
    }

    TEST_CASE("A map script without a vision or a team setting ports without a vision of its own or a compatibility record", "[porting][iw3][iw4][scripts]")
    {
        ScriptFixture fixture;
        auto text = std::string(MAP_SCRIPT_TEXT);
        text = Replace(text, "\tvisionSetNaked( \"mp_scripted\", 0 );\n", "");
        text = Replace(text, "\tgame[\"allies\"] = \"sas\";\n\tgame[\"axis\"] = \"russian\";\n", "");
        fixture.SetMapScript(text);
        fixture.m_iw4x = false;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        const auto result = PortScripts(fixture, destination, *stock);
        if (!result)
            FAIL(result.error());
        const auto texts = ConvertedTexts(*WriteAndLoad(destination));
        CHECK(texts.at("vision/mp_iw3_scripted.vision") == "r_glow \"0\"\nr_filmEnable \"0\"\n");
        CHECK(!texts.contains(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted")));
    }

    TEST_CASE("A map whose destructibles IW4x's service can't run as IW3 does is refused", "[porting][iw3][iw4][scripts][destructibles]")
    {
        ScriptFixture fixture;
        const std::string typed = "{\n\"classname\" \"script_model\"\n\"model\" \"scripted_crate\"\n\"targetname\" \"destructible\"\n"
                                  "\"destructible_type\" \"scripted_crate\"\n}\n";

        SECTION("a runtime other than IW3's")
        {
            fixture.m_entities += typed;
            ExpectRefusal(fixture,
                          "1 of its entities need IW3's destructibles service, which IW3's _load starts: its maps/mp/_destructible.gsc: "
                          "it is not IW3's, the runtime the IW4x service implements");
        }
        SECTION("no runtime")
        {
            fixture.m_entities += typed;
            fixture.m_common_scripts.erase("maps/mp/_destructible.gsc");
            ExpectRefusal(fixture,
                          "1 of its entities need IW3's destructibles service, which IW3's _load starts: no source zone holds maps/mp/_destructible.gsc");
        }
        SECTION("a destructible without a type")
        {
            fixture.m_entities += "{\n\"classname\" \"script_model\"\n\"model\" \"scripted_crate\"\n\"targetname\" \"destructible\"\n}\n";
            ExpectRefusal(fixture, "1 of its entities named \"destructible\" have no destructible_type");
        }
        SECTION("an entity deleted on load")
        {
            fixture.m_entities += "{\n\"classname\" \"script_model\"\n\"model\" \"scripted_crate\"\n\"targetname\" \"delete_on_load\"\n}\n";
            ExpectRefusal(fixture, "1 of its entities need IW3's destructibles service");
        }
    }

    constexpr auto OLDSCHOOL_TEXT = R"(#include maps\mp\_utility;

init()
{
	if ( !level.oldschool )
	{
		deletePickups();
		return;
	}

	thread initPickups();
}

deletePickups()
{
	pickups = getentarray( "oldschool_pickup", "targetname" );
	
	for ( i = 0; i < pickups.size; i++ )
	{
		if ( isdefined( pickups[i].target ) )
			getent( pickups[i].target, "targetname" ) delete();
		pickups[i] delete();
	}
}

initPickups()
{
}
)";

    constexpr auto OLDSCHOOL_ENTITY = "{\n\"classname\" \"script_model\"\n\"model\" \"scripted_crate\"\n\"targetname\" \"oldschool_pickup\"\n"
                                      "\"script_noteworthy\" \"specialty_bulletdamage\"\n}\n";

    TEST_CASE("A map's IW3 old-school pickups are deleted by IW4x after _load, as IW3 does with old-school mode off", "[porting][iw3][iw4][scripts][oldschool]")
    {
        ScriptFixture fixture;
        fixture.m_entities += OLDSCHOOL_ENTITY;
        fixture.m_entities += OLDSCHOOL_ENTITY;
        fixture.m_common_scripts["maps/mp/gametypes/_oldschool.gsc"] = OLDSCHOOL_TEXT;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }

        const auto texts = ConvertedTexts(*WriteAndLoad(destination));
        CHECK(texts.at(RENAMED_SCRIPT)
              == Replace(ExpectedMapScript(), "\tmaps\\mp\\_load::main();\n", "\tmaps\\mp\\_load::main();\n\tiw4x\\compatibility\\iw3\\oldschool::deletePickups();\n"));
        CHECK(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted"))
              == "iw4x script compatibility 1\ngameplay iw3_character_sets\ngameplay iw3_oldschool_pickups\n");
        const auto read = porting::iw3_iw4::ReadScriptCompatibility(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted")));
        REQUIRE(read);
        CHECK(read->m_iw3_oldschool_pickups);
    }

    TEST_CASE("A map whose old-school pickups IW4x can't delete as IW3 does is refused", "[porting][iw3][iw4][scripts][oldschool]")
    {
        ScriptFixture fixture;
        fixture.m_entities += OLDSCHOOL_ENTITY;
        fixture.m_common_scripts["maps/mp/gametypes/_oldschool.gsc"] = OLDSCHOOL_TEXT;

        SECTION("no _oldschool")
        {
            fixture.m_common_scripts.erase("maps/mp/gametypes/_oldschool.gsc");
            ExpectRefusal(fixture,
                          "1 of its entities are old-school pickups, which IW3's _oldschool deletes unless old-school mode is on: "
                          "no source zone holds maps/mp/gametypes/_oldschool.gsc");
        }
        SECTION("another deletePickups")
        {
            fixture.m_common_scripts["maps/mp/gametypes/_oldschool.gsc"] = Replace(OLDSCHOOL_TEXT, "\t\tpickups[i] delete();\n", "");
            ExpectRefusal(fixture, "its maps/mp/gametypes/_oldschool.gsc: its deletePickups() isn't the one IW4x runs in its place");
        }
        SECTION("original IW4")
        {
            fixture.SetMapScript(Replace(MAP_SCRIPT_TEXT, "\tgame[\"allies\"] = \"sas\";\n\tgame[\"axis\"] = \"russian\";\n", ""));
            fixture.m_iw4x = false;
            ExpectRefusal(fixture, "it requires the IW4x IW3 old-school pickup removal capability");
        }
    }

    constexpr auto DESTRUCTIBLE_TYPES_TEXT = R"(#include maps\mp\_destructible;

makeType( destructibleType )
{
	infoIndex = getInfoIndex( destructibleType );
	if ( infoIndex >= 0 )
	{
		return infoIndex;
	}

	switch( destructibleType )
	{
		case "scripted_crate_red":
			scripted_crate( "red" );
			break;
		case "scripted_crate_blue":
			scripted_crate( "blue" );
			break;
		case "scripted_crate_rogue":
			scripted_rogue();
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

scripted_crate( color )
{
	destructible_create( "scripted_crate_" + color, 150, undefined, 16, "no_melee" );
		destructible_loopfx( "tag_fx", "xw/crate_smoke", 0.5 );
	destructible_state( undefined, "Scripted_Crate_Broken", 50 );
		destructible_fx( "tag_fx", "xw/crate_smoke", false );
		destructible_sound( "xw_crate_break" );
	destructible_part( "tag_lid", "scripted_crate_lid", 20 );
		destructible_physics();
}

scripted_rogue()
{
	destructible_create( "scripted_crate_rogue", 10 );
	destructible_state( undefined, "scripted_crate_missing" );
}
)";

    constexpr auto DESTRUCTIBLE_TYPES_SCRIPT = "maps/mp/mp_iw3_scripted_destructible_types.gsc";

    std::string DestructibleEntity(const std::string& type)
    {
        return std::format(
            "{{\n\"classname\" \"script_model\"\n\"model\" \"scripted_crate\"\n\"targetname\" \"destructible\"\n\"destructible_type\" \"{}\"\n}}\n", type);
    }

    const std::optional<std::string>& StockDestructibleRuntime()
    {
        static const auto text = []() -> std::optional<std::string>
        {
            const auto* root = std::getenv("OAT_IW3_PATH");
            if (!root)
                return std::nullopt;
            const auto zone = stock_test::LoadStockZone(std::filesystem::path(root) / "zone" / "english", "common_mp");
            const auto* asset = zone->m_pools.GetAsset<IW3::AssetRawFile>("maps/mp/_destructible.gsc");
            if (!asset || !asset->Asset()->buffer)
                return std::nullopt;
            return std::string(asset->Asset()->buffer, static_cast<std::size_t>(asset->Asset()->len));
        }();
        return text;
    }

    ScriptFixture DestructibleFixture(const std::vector<std::string>& types)
    {
        ScriptFixture fixture;
        fixture.m_destructible_assets = true;
        fixture.m_common_scripts["maps/mp/_destructible.gsc"] = *StockDestructibleRuntime();
        fixture.m_common_scripts["maps/mp/_destructible_types.gsc"] = DESTRUCTIBLE_TYPES_TEXT;
        for (const auto& type : types)
            fixture.m_entities += DestructibleEntity(type);
        return fixture;
    }

    struct DestructibleReferenceNames
    {
        std::vector<std::string> m_models;
        std::vector<std::string> m_effects;
        std::vector<std::string> m_sounds;
    };

    DestructibleReferenceNames NamesIn(const std::string& text)
    {
        DestructibleReferenceNames names;
        std::size_t at = 0u;
        while ((at = text.find("destructible_", at)) != std::string::npos)
        {
            const auto open = text.find("( ", at);
            const auto close = text.find(" );", at);
            const auto operation = text.substr(at, text.find('(', at) - at);
            at = text.find('\n', at);
            if (open == std::string::npos || close == std::string::npos || close > at)
                continue;
            std::vector<std::string> arguments;
            auto rest = text.substr(open + 2u, close - open - 2u);
            while (!rest.empty())
            {
                const auto comma = rest.find(", ");
                arguments.emplace_back(rest.substr(0u, comma));
                rest = comma == std::string::npos ? std::string() : rest.substr(comma + 2u);
            }
            const auto name = [&arguments](const std::size_t index) -> std::optional<std::string>
            {
                if (index >= arguments.size() || !arguments[index].starts_with('"'))
                    return std::nullopt;
                return arguments[index].substr(1u, arguments[index].size() - 2u);
            };
            if ((operation == "destructible_part" || operation == "destructible_state") && name(1u))
                names.m_models.emplace_back(*name(1u));
            else if ((operation == "destructible_fx" || operation == "destructible_loopfx") && name(1u))
                names.m_effects.emplace_back(*name(1u));
            else if ((operation == "destructible_sound" || operation == "destructible_loopsound") && name(0u))
                names.m_sounds.emplace_back(*name(0u));
        }
        return names;
    }

    TEST_CASE("A map's IW3 destructibles port to IW4x's service with their types, references, start and capability",
              "[.stock][porting][iw3][iw4][scripts][destructibles]")
    {
        if (!StockDestructibleRuntime())
            SKIP("OAT_IW3_PATH must be set");

        const auto fixture = DestructibleFixture({"scripted_crate_red", "scripted_crate_blue", "scripted_crate_red"});
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto texts = ConvertedTexts(*loaded);
        CHECK(
            texts.at(RENAMED_SCRIPT)
            == Replace(ExpectedMapScript(),
                       "\tmaps\\mp\\_load::main();\n",
                       "\tmaps\\mp\\_load::main();\n\tiw4x\\compatibility\\iw3\\destructible::init( maps\\mp\\mp_iw3_scripted_destructible_types::types );\n"));
        const std::string crate = "\t\t\tdestructible_loopfx( \"tag_fx\", \"xw/crate_smoke\", 0.5 );\n"
                                  "\t\t\tdestructible_state( undefined, \"scripted_crate_broken\", 50 );\n"
                                  "\t\t\tdestructible_fx( \"tag_fx\", \"xw/crate_smoke\", false );\n"
                                  "\t\t\tdestructible_sound( \"xw_crate_break\" );\n"
                                  "\t\t\tdestructible_part( \"tag_lid\", \"scripted_crate_lid\", 20 );\n"
                                  "\t\t\tdestructible_physics();\n"
                                  "\t\t\tbreak;\n";
        CHECK(texts.at(DESTRUCTIBLE_TYPES_SCRIPT)
              == "#include iw4x\\compatibility\\iw3\\destructible;\n\ntypes( type )\n{\n\tswitch ( type )\n\t{\n"
                 "\t\tcase \"scripted_crate_blue\":\n\t\t\tdestructible_create( \"scripted_crate_blue\", 150, undefined, 16, \"no_melee\" );\n"
                     + crate + "\t\tcase \"scripted_crate_red\":\n\t\t\tdestructible_create( \"scripted_crate_red\", 150, undefined, 16, \"no_melee\" );\n"
                     + crate + "\t}\n}\n");
        CHECK(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted"))
              == "iw4x script compatibility 1\ngameplay iw3_character_sets\ngameplay iw3_destructibles\n");

        const auto names = NamesIn(texts.at(DESTRUCTIBLE_TYPES_SCRIPT));
        CHECK(names.m_models.size() == 4u);
        CHECK(names.m_effects.size() == 4u);
        CHECK(names.m_sounds.size() == 2u);
        for (const auto& model : names.m_models)
            CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>(model));
        for (const auto& effect : names.m_effects)
            CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>(effect));
        for (const auto& sound : names.m_sounds)
            CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>(sound));
        CHECK(loaded->m_pools.PoolAssets<IW4::AssetFx>().size() == 1u);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetXModel>("scripted_crate_missing"));

        const auto again = DestructibleFixture({"scripted_crate_red", "scripted_crate_blue", "scripted_crate_red"});
        Destination repeated(GameId::IW4, "mp_iw3_scripted");
        REQUIRE(PortScripts(again, repeated, *stock));
        CHECK(ConvertedTexts(*WriteAndLoad(repeated)) == texts);
    }

    TEST_CASE("A destructible model and effect that would replace different stock assets are named privately in the types the service builds",
              "[.stock][porting][iw3][iw4][scripts][destructibles]")
    {
        if (!StockDestructibleRuntime())
            SKIP("OAT_IW3_PATH must be set");

        auto fixture = DestructibleFixture({"scripted_crate_red"});
        fixture.m_stock_lid = true;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }
        const auto loaded = WriteAndLoad(destination);
        const auto names = NamesIn(ConvertedTexts(*loaded).at(DESTRUCTIBLE_TYPES_SCRIPT));
        REQUIRE(names.m_models.size() == 2u);
        CHECK(names.m_models[0] == "scripted_crate_broken");
        CHECK(names.m_models[1] != "scripted_crate_lid");
        const auto* lid = loaded->m_pools.GetAsset<IW4::AssetXModel>(names.m_models[1]);
        REQUIRE(lid);
        CHECK(std::string(lid->Asset()->name) == names.m_models[1]);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetXModel>("scripted_crate_lid"));

        REQUIRE(names.m_effects.size() == 2u);
        CHECK(names.m_effects[0] == names.m_effects[1]);
        CHECK(names.m_effects[0] != "xw/crate_smoke");
        CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>(names.m_effects[0]));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFx>("xw/crate_smoke"));
    }

    TEST_CASE("Destructibles whose types need what the converter can't give are refused", "[.stock][porting][iw3][iw4][scripts][destructibles]")
    {
        if (!StockDestructibleRuntime())
            SKIP("OAT_IW3_PATH must be set");

        SECTION("a model no zone holds")
        {
            ExpectRefusal(DestructibleFixture({"scripted_crate_red", "scripted_crate_rogue"}),
                          "its destructible type \"scripted_crate_rogue\" names the xmodel \"scripted_crate_missing\" on line 59 of "
                          "maps/mp/_destructible_types.gsc, which could not be ported");
        }
        SECTION("an operation the service doesn't support")
        {
            auto fixture = DestructibleFixture({"scripted_crate_red"});
            fixture.m_common_scripts["maps/mp/_destructible_types.gsc"] =
                Replace(DESTRUCTIBLE_TYPES_TEXT, "destructible_physics();", "destructible_spin( 2 );");
            ExpectRefusal(fixture, "calls destructible_spin, which is not an operation of IW3's destructibles service the IW4x service supports");
        }
        SECTION("a start the service can't follow")
        {
            auto fixture = DestructibleFixture({"scripted_crate_red"});
            fixture.SetMapScript(Replace(MAP_SCRIPT_TEXT, "\tmaps\\mp\\_load::main();", "\tthread maps\\mp\\_load::main();"));
            ExpectRefusal(fixture, "the service starts after maps/mp/_load.gsc::main, and its scripts don't call that once as a statement of its own");
        }
        SECTION("a destination without the service")
        {
            auto fixture = DestructibleFixture({"scripted_crate_red"});
            fixture.SetMapScript(Replace(MAP_SCRIPT_TEXT, "\tgame[\"allies\"] = \"sas\";\n\tgame[\"axis\"] = \"russian\";\n", ""));
            fixture.m_iw4x = false;
            ExpectRefusal(fixture, "IW4x IW3 destructibles service");
        }
    }

    constexpr auto GLOBAL_EFFECTS_SCRIPT = "maps/mp/mp_iw3_scripted_global_fx.gsc";

    constexpr auto GLOBAL_EFFECTS_TABLE = R"(main()
{
	startDelay = randomfloatrange( -12, -8.5 );
	global_FX( "xw_lamp_origin", "xw_lamp_glow", "xw/lamp_glow", startDelay );
	global_FX( "xw_brazier_origin", "xw_brazier_fire", "xw/brazier_fire", startDelay, "xw_brazier_crackle" );
	global_FX( "xw_beacon_origin", "xw_beacon_blink", "xw/beacon_blink", -2 );
}

)";

    constexpr auto IW4_GLOBAL_EFFECTS_TABLE = R"(main()
{
	startDelay = randomfloatrange( -20, -15 );
	global_FX( "xw_lamp_origin", "xw_lamp_glow", "xw/lamp_glow_native", startDelay );
	global_FX( "xw_native_only", "xw_native", "xw/native", -2 );
}

global_FX( targetname, fxName, fxFile, delay, soundalias )
{
}
)";

    constexpr auto GLOBAL_EFFECT_STRUCTS = R"({
"classname" "script_struct"
"origin" "10 20 30"
"angles" "0 90 0"
"targetname" "xw_lamp_origin"
}
{
"classname" "script_struct"
"origin" "40 50 60"
"targetname" "xw_brazier_origin"
}
{
"classname" "script_struct"
"origin" "70 80 90"
"targetname" "xw_lamp_origin"
}
{
"classname" "script_struct"
"origin" "1 2 3"
"targetname" "xw_native_only"
}
{
"classname" "script_struct"
"origin" "4 5 6"
"targetname" "xw_unlisted"
}
{
"classname" "script_model"
"model" "scripted_crate"
"origin" "7 8 9"
"targetname" "xw_beacon_origin"
}
)";

    const std::optional<std::string>& StockGlobalEffectsPlacing()
    {
        static const auto text = []() -> std::optional<std::string>
        {
            const auto* root = std::getenv("OAT_IW3_PATH");
            if (!root)
                return std::nullopt;
            const auto zone = stock_test::LoadStockZone(std::filesystem::path(root) / "zone" / "english", "common_mp");
            const auto* asset = zone->m_pools.GetAsset<IW3::AssetRawFile>("maps/mp/_global_fx.gsc");
            if (!asset || !asset->Asset()->buffer)
                return std::nullopt;
            const std::string stock(asset->Asset()->buffer, static_cast<std::size_t>(asset->Asset()->len));
            const auto placing = stock.find("\nglobal_FX( targetname");
            if (placing == std::string::npos)
                return std::nullopt;
            return stock.substr(placing + 1u);
        }();
        return text;
    }

    ScriptFixture GlobalEffectsFixture()
    {
        ScriptFixture fixture;
        fixture.m_global_effect_assets = true;
        fixture.m_common_scripts["maps/mp/_global_fx.gsc"] = GLOBAL_EFFECTS_TABLE + *StockGlobalEffectsPlacing();
        fixture.m_stock_scripts["maps/mp/_global_fx.gsc"] = IW4_GLOBAL_EFFECTS_TABLE;
        fixture.m_map_scripts["maps/mp/mp_scripted_fx.gsc"] = "main()\n{\n\tlevel._effect[ \"xw_lamp_glow\" ] = loadfx( \"xw/lamp_glow\" );\n}\n";
        fixture.m_entities += GLOBAL_EFFECT_STRUCTS;
        return fixture;
    }

    std::vector<std::string> QuotedIn(const std::string& line)
    {
        std::vector<std::string> quoted;
        for (auto at = line.find('"'); at != std::string::npos; at = line.find('"', line.find('"', at + 1u) + 1u))
            quoted.emplace_back(line.substr(at + 1u, line.find('"', at + 1u) - at - 1u));
        return quoted;
    }

    TEST_CASE("A map's IW3 global effects port to IW4x's service with their placements, references, start, claims and capability",
              "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        if (!StockGlobalEffectsPlacing())
            SKIP("OAT_IW3_PATH must be set");

        const auto fixture = GlobalEffectsFixture();
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }

        const auto loaded = WriteAndLoad(destination);
        const auto texts = ConvertedTexts(*loaded);
        CHECK(texts.at(RENAMED_SCRIPT)
              == Replace(ExpectedMapScript(),
                         "\tmaps\\mp\\_load::main();\n",
                         "\tiw4x\\compatibility\\iw3\\global_fx::init( maps\\mp\\mp_iw3_scripted_global_fx::effects );\n\tmaps\\mp\\_load::main();\n"));
        CHECK(texts.at("maps/mp/mp_iw3_scripted_fx.gsc") == "main()\n{\n\tlevel._effect[ \"xw_lamp_glow\" ] = loadfx( \"xw/lamp_glow\" );\n}\n");
        CHECK(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted"))
              == "iw4x script compatibility 1\ngameplay iw3_character_sets\ngameplay iw3_global_effects\n");

        const auto& unit = texts.at(GLOBAL_EFFECTS_SCRIPT);
        std::vector<std::string> lines;
        for (std::size_t at = 0u; at < unit.size();)
        {
            const auto end = unit.find('\n', at);
            lines.emplace_back(unit.substr(at, end - at));
            at = end + 1u;
        }
        REQUIRE(lines.size() == 11u);
        CHECK(lines[0] == "#include iw4x\\compatibility\\iw3\\global_fx;");
        CHECK(lines[2] == "effects()");
        CHECK(lines[4] == "\tstart_delay( -12, -8.5 );");
        CHECK(lines[5] == "\teffect( \"xw_lamp_origin\", \"xw_lamp_glow\", \"xw/lamp_glow\", undefined );");
        CHECK(lines[6] == "\teffect( \"xw_brazier_origin\", \"xw_brazier_fire\", \"xw/brazier_fire\", undefined, \"xw_brazier_crackle\" );");
        CHECK(lines[7] == "\tclaim( \"xw_lamp_origin\" );");
        CHECK(lines[8] == "\tclaim( \"xw_brazier_origin\" );");
        CHECK(lines[9] == "\tclaim( \"xw_native_only\" );");
        CHECK(lines[10] == "}");

        CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>("xw/lamp_glow"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>("xw/brazier_fire"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("xw_brazier_crackle"));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFx>("xw/beacon_blink"));
        CHECK(loaded->m_pools.PoolAssets<IW4::AssetFx>().size() == 2u);

        const auto sources = CreateSources(fixture);
        const auto* levelScript = sources.m_map->m_pools.GetAsset<IW3::AssetRawFile>(MAP_SCRIPT);
        REQUIRE(levelScript);
        const auto planned = porting::iw3_to_iw4::PlannedScriptReferences(*levelScript, sources.Scope(), StockOf(fixture, *stock));
        const auto plannedFor = [&planned](const asset_type_t type, const std::string& name)
        {
            return std::ranges::count_if(planned,
                                         [type, &name](const porting::NamedReference& reference)
                                         {
                                             return reference.m_type == type && reference.m_name == name;
                                         });
        };
        CHECK(plannedFor(IW3::ASSET_TYPE_FX, "xw/lamp_glow") == 1);
        CHECK(plannedFor(IW3::ASSET_TYPE_FX, "xw/brazier_fire") == 1);
        CHECK(plannedFor(IW3::ASSET_TYPE_SOUND, "xw_brazier_crackle") == 1);
        CHECK(plannedFor(IW3::ASSET_TYPE_FX, "xw/beacon_blink") == 0);

        const auto again = GlobalEffectsFixture();
        Destination repeated(GameId::IW4, "mp_iw3_scripted");
        REQUIRE(PortScripts(again, repeated, *stock));
        CHECK(ConvertedTexts(*WriteAndLoad(repeated)) == texts);
    }

    TEST_CASE("A global effect that would replace a different stock effect is placed under its private name, and an effect the map names keeps its public one",
              "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        if (!StockGlobalEffectsPlacing())
            SKIP("OAT_IW3_PATH must be set");

        auto fixture = GlobalEffectsFixture();
        fixture.m_stock_brazier = true;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }
        const auto loaded = WriteAndLoad(destination);
        const auto texts = ConvertedTexts(*loaded);
        const auto& unit = texts.at(GLOBAL_EFFECTS_SCRIPT);
        const auto brazierLine = unit.substr(unit.find("\teffect( \"xw_brazier_origin\""));
        const auto brazier = QuotedIn(brazierLine.substr(0u, brazierLine.find('\n')));
        REQUIRE(brazier.size() == 4u);
        CHECK(brazier[2] != "xw/brazier_fire");
        CHECK(brazier[3] == "xw_brazier_crackle");
        const auto* placed = loaded->m_pools.GetAsset<IW4::AssetFx>(brazier[2]);
        REQUIRE(placed);
        CHECK(std::string(placed->Asset()->name) == brazier[2]);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFx>("xw/brazier_fire"));
        CHECK(unit.contains("\teffect( \"xw_lamp_origin\", \"xw_lamp_glow\", \"xw/lamp_glow\", undefined );\n"));
        CHECK(texts.at("maps/mp/mp_iw3_scripted_fx.gsc").contains("loadfx( \"xw/lamp_glow\" )"));
    }

    TEST_CASE("Structs only IW4's global effects table names are claimed so IW4 places nothing IW3 didn't", "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        if (!StockGlobalEffectsPlacing())
            SKIP("OAT_IW3_PATH must be set");

        auto fixture = GlobalEffectsFixture();
        fixture.m_entities = std::string(MAP_ENTITIES) + "{\n\"classname\" \"script_struct\"\n\"origin\" \"1 2 3\"\n\"targetname\" \"xw_native_only\"\n}\n";
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }
        const auto texts = ConvertedTexts(*WriteAndLoad(destination));
        CHECK(texts.at(GLOBAL_EFFECTS_SCRIPT) == "#include iw4x\\compatibility\\iw3\\global_fx;\n\neffects()\n{\n\tclaim( \"xw_native_only\" );\n}\n");
        CHECK(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted")).contains("gameplay iw3_global_effects\n"));
    }

    TEST_CASE("A map whose structs neither global effects table names gets no global effects", "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        if (!StockGlobalEffectsPlacing())
            SKIP("OAT_IW3_PATH must be set");

        auto fixture = GlobalEffectsFixture();
        fixture.m_entities = std::string(MAP_ENTITIES) + "{\n\"classname\" \"script_struct\"\n\"origin\" \"1 2 3\"\n\"targetname\" \"xw_unlisted\"\n}\n";
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        REQUIRE(PortScripts(fixture, destination, *stock));
        const auto texts = ConvertedTexts(*WriteAndLoad(destination));
        CHECK(!texts.contains(GLOBAL_EFFECTS_SCRIPT));
        CHECK(texts.at(RENAMED_SCRIPT) == ExpectedMapScript());
        CHECK(texts.at(porting::iw3_iw4::ScriptCompatibilityRecordName("mp_iw3_scripted")) == "iw4x script compatibility 1\ngameplay iw3_character_sets\n");
    }

    TEST_CASE("Global effects the converter can't give as IW3 does are refused and invalidate the zone", "[.stock][porting][iw3][iw4][scripts][globalfx]")
    {
        if (!StockGlobalEffectsPlacing())
            SKIP("OAT_IW3_PATH must be set");

        SECTION("an effect no zone holds")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.m_entities += "{\n\"classname\" \"script_struct\"\n\"origin\" \"0 0 0\"\n\"targetname\" \"xw_beacon_origin\"\n}\n";
            ExpectRefusal(fixture,
                          "its global effect for the structs \"xw_beacon_origin\" names the fx \"xw/beacon_blink\" on line 6 of maps/mp/_global_fx.gsc, "
                          "which could not be ported: ");
            ExpectRefusal(fixture, "no zone of the source scope contains IW3 fx \"xw/beacon_blink\"");
        }
        SECTION("a script that names a claimed targetname")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.Insert(R"(lamps = "xw_lamp_origin";)");
            ExpectRefusal(fixture,
                          "4 of its script structs need IW3's global effects service, which IW3's _load starts: the script \"maps/mp/mp_scripted.gsc\" "
                          "names \"xw_lamp_origin\" on line 14, a targetname the service takes from IW4's _global_fx");
        }
        SECTION("a start the service can't follow")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.SetMapScript(Replace(MAP_SCRIPT_TEXT, "\tmaps\\mp\\_load::main();", "\tthread maps\\mp\\_load::main();"));
            ExpectRefusal(fixture, "the service starts before maps/mp/_load.gsc::main, and its scripts don't call that once as a statement of its own");
        }
        SECTION("placing functions that aren't IW3's")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.m_common_scripts["maps/mp/_global_fx.gsc"] =
                Replace(fixture.m_common_scripts["maps/mp/_global_fx.gsc"], "self.angles = ( 0, 0, 0 );", "self.angles = ( 0, 90, 0 );");
            ExpectRefusal(fixture, "its maps/mp/_global_fx.gsc: its global_FX_create is not IW3's, which the IW4x service implements");
        }
        SECTION("a table the converter can't evaluate")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.m_common_scripts["maps/mp/_global_fx.gsc"] =
                Replace(fixture.m_common_scripts["maps/mp/_global_fx.gsc"], "\tglobal_FX( \"xw_beacon_origin\"", "\tif ( level.xw )\n\t\tglobal_FX( \"xw_beacon_origin\"");
            ExpectRefusal(fixture, "its maps/mp/_global_fx.gsc can't be evaluated: main on line 6 has the statement \"if\"");
        }
        SECTION("a destination without IW4's table")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.m_stock_scripts.erase("maps/mp/_global_fx.gsc");
            ExpectRefusal(fixture, "the destination holds no maps/mp/_global_fx.gsc, whose table IW4's _load applies to the same structs");
        }
        SECTION("a destination without the service")
        {
            auto fixture = GlobalEffectsFixture();
            fixture.SetMapScript(Replace(MAP_SCRIPT_TEXT, "\tgame[\"allies\"] = \"sas\";\n\tgame[\"axis\"] = \"russian\";\n", ""));
            fixture.m_iw4x = false;
            ExpectRefusal(fixture, "IW4x IW3 global effects service");
        }
    }

    TEST_CASE("A shared function IW4 defines token for token is called in place, and one IW4 defines differently is refused", "[porting][iw3][iw4][scripts]")
    {
        ScriptFixture fixture;
        fixture.m_common_scripts["maps/mp/_scripted_shared.gsc"] = "spin()\n{\n\tself hide();\n}\n";
        fixture.m_stock_scripts["maps/mp/_scripted_shared.gsc"] = "spin()\n{\n\tself hide();\n}\n";
        fixture.Insert(R"(maps\mp\_scripted_shared::spin();)");
        {
            const auto stock = CreateStock(fixture);
            Destination destination(GameId::IW4, "mp_iw3_scripted");
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
            const auto texts = ConvertedTexts(*WriteAndLoad(destination));
            CHECK(texts.at(RENAMED_SCRIPT).contains(R"(maps\mp\_scripted_shared::spin();)"));
            CHECK(!texts.contains("maps/mp/_scripted_shared.gsc"));
        }
        fixture.m_stock_scripts["maps/mp/_scripted_shared.gsc"] = "spin()\n{\n\tself delete();\n}\n";
        ExpectRefusal(fixture, "names the shared function maps/mp/_scripted_shared.gsc::spin, whose IW4 correspondence is not established");
    }

    TEST_CASE("IW3 scripts IW4 can't run as written are refused and invalidate the zone", "[porting][iw3][iw4][scripts]")
    {
        ScriptFixture fixture;

        SECTION("an IW3 builtin IW4 lacks on the multiplayer path")
        {
            fixture.Insert("x = self getStat( 2301 );");
            ExpectRefusal(fixture, "calls the method getstat, which IW3 defines and IW4 doesn't");
        }
        SECTION("a builtin both define whose correspondence is not established")
        {
            fixture.Insert("x = getTime();");
            ExpectRefusal(fixture, "calls the function gettime, whose IW4 correspondence is not established");
        }
        SECTION("a function nothing defines")
        {
            fixture.Insert("undefined_helper();");
            ExpectRefusal(fixture, "calls undefined_helper, which neither the script, its includes nor IW3 define");
        }
        SECTION("a function the named map script doesn't define")
        {
            fixture.Insert(R"(maps\mp\mp_scripted_fx::missing();)");
            ExpectRefusal(fixture, "names maps/mp/mp_scripted_fx.gsc::missing, which that script doesn't define");
        }
        SECTION("a script no zone holds")
        {
            fixture.Insert(R"(maps\mp\_absent::main();)");
            ExpectRefusal(fixture, R"(names "maps/mp/_absent.gsc", which no source zone holds)");
        }
        SECTION("a model name computed at run time")
        {
            fixture.Insert("precacheModel( \"scripted_\" + level.suffix );");
            ExpectRefusal(fixture, "passes a computed xmodel name");
        }
        SECTION("a level field written twice")
        {
            fixture.Insert("level.crateModel = \"scripted_other\";");
            ExpectRefusal(fixture, "passes a computed xmodel name");
        }
        SECTION("a model no zone holds")
        {
            fixture.Insert(R"(precacheModel( "scripted_missing" );)");
            ExpectRefusal(fixture, R"(names the xmodel "scripted_missing")");
        }
        SECTION("an asset kind with no converter")
        {
            fixture.Insert(R"(precacheMenu( "scripted_menu" );)");
            ExpectRefusal(fixture, R"(names the menu "scripted_menu", which has no converter)");
        }
        SECTION("a faction its soldier type doesn't have")
        {
            fixture.SetMapScript(Replace(MAP_SCRIPT_TEXT, R"("sas";)", R"("marines";)"));
            ExpectRefusal(fixture, R"(IW3 dresses its allies as woodland soldiers, which belong to no "marines" faction)");
        }
        SECTION("a character set the destination's teams don't define")
        {
            fixture.m_stock_scripts["maps/mp/gametypes/_teams.gsc"] = "getTeamCharacters( team )\n{\n\treturn 0;\n}\n";
            ExpectRefusal(fixture, R"(whose IW4x character set "iw3_sas_woodland" the destination's _teams doesn't define)");
        }
        SECTION("teams without IW3's map table")
        {
            fixture.m_maps_table.clear();
            ExpectRefusal(fixture, "IW3 dresses its teams by mp/mapsTable.csv, which no source zone holds");
        }
        SECTION("IW3 character sets on a destination without them")
        {
            fixture.m_iw4x = false;
            ExpectRefusal(fixture, "it requires the IW4x IW3 character sets capability, which the destination doesn't provide");
        }
        SECTION("a second naked vision")
        {
            fixture.Insert(R"(visionSetNaked( "mp_scripted_night", 0 );)");
            ExpectRefusal(fixture, R"(its scripts set the naked vision to both "mp_scripted" and "mp_scripted_night")");
        }
        SECTION("a vision setting IW3's loader doesn't read")
        {
            fixture.m_vision += "r_filmMediumTint \"1 1 1\"\n";
            ExpectRefusal(fixture, R"(line 12 sets "r_filmMediumTint", which is not one of the 16 settings IW3's vision loader reads)");
        }
        SECTION("a map script without its map's entities")
        {
            fixture.m_entities.clear();
            ExpectRefusal(fixture, "it enters the multiplayer lifecycle, and no source zone holds its map's entities");
        }
        SECTION("a map-zone script defining a function its shared include defines")
        {
            fixture.m_common_scripts["maps/mp/_scripted_common.gsc"] = "spin()\n{\n}\n";
            fixture.m_stock_scripts["maps/mp/_scripted_common.gsc"] = "spin()\n{\n}\n";
            fixture.SetMapScript("#include maps\\mp\\_scripted_common;\n" + std::string(MAP_SCRIPT_TEXT));
            fixture.Append("spin()\n{\n}\n");
            ExpectRefusal(fixture, R"(defines spin, which IW4's "maps/mp/_scripted_common.gsc" it includes defines too)");
        }
        SECTION("a script that doesn't parse")
        {
            fixture.Append("broken()\n{\n");
            ExpectRefusal(fixture, R"(the script "maps/mp/mp_scripted.gsc")");
        }
    }

    TEST_CASE("Code the multiplayer path doesn't reach is kept when IW4 compiles it and removed with its callers when IW4 wouldn't",
              "[porting][iw3][iw4][scripts]")
    {
        ScriptFixture fixture;
        fixture.Append("caller()\n{\n\treturn stats();\n}\n");
        fixture.Append("later()\n{\n\tx = getTime();\n}\n");
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        const auto result = PortScripts(fixture, destination, *stock);
        if (!result)
            FAIL(result.error());
        const auto text = ConvertedTexts(*WriteAndLoad(destination)).at(RENAMED_SCRIPT);
        CHECK(!text.contains("getStat"));
        CHECK(!text.contains("caller()"));
        CHECK(text.contains("later()\n{\n\tx = getTime();\n}\n"));
        CHECK(std::ranges::count(text, '\n') == std::ranges::count(fixture.m_map_scripts.at(MAP_SCRIPT), '\n'));
    }

    TEST_CASE("Effects and sounds a map script names that would replace different stock assets are ported under private names",
              "[porting][iw3][iw4][scripts][fx]")
    {
        ScriptFixture fixture;
        fixture.m_destructible_assets = true;
        fixture.m_stock_lid = true;
        fixture.m_stock_sound = true;
        fixture.Insert(R"(level.crateSmoke = loadfx( "xw/crate_smoke" );)");
        fixture.Insert(R"(level.crateBreak = "xw_crate_break";)");
        fixture.SetMapScript(Replace(fixture.m_map_scripts.at(MAP_SCRIPT), "\thelper();\n", "\tself playSound( \"xw_crate_break\" );\n\thelper();\n"));
        fixture.Append("glow( name )\n{\n\tlevel.glow = loadfx( name );\n}\n");

        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }
        const auto loaded = WriteAndLoad(destination);
        const auto text = ConvertedTexts(*loaded).at(RENAMED_SCRIPT);
        INFO(text);

        const auto quoted = [&text](const std::string& before)
        {
            const auto at = text.find(before);
            REQUIRE(at != std::string::npos);
            const auto start = at + before.size();
            return text.substr(start, text.find('"', start) - start);
        };
        const auto effect = quoted("loadfx( \"");
        CHECK(effect != "xw/crate_smoke");
        CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>(effect));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFx>("xw/crate_smoke"));

        const auto sound = quoted("self playSound( \"");
        CHECK(sound != "xw_crate_break");
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>(sound));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetSound>("xw_crate_break"));

        CHECK(text.contains("glow( name )\n{\n\tlevel.glow = loadfx( name );\n}\n"));
    }

    TEST_CASE("An effect a map script loads that no zone of the source scope contains keeps its name and converts no effect", "[porting][iw3][iw4][scripts][fx]")
    {
        ScriptFixture fixture;
        fixture.Insert(R"(level.crateSmoke = loadfx( "xw/missing_smoke" );)");
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }
        const auto loaded = WriteAndLoad(destination);
        const auto text = ConvertedTexts(*loaded).at(RENAMED_SCRIPT);
        INFO(text);
        CHECK(text.contains(R"(level.crateSmoke = loadfx( "xw/missing_smoke" );)"));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFx>("xw/missing_smoke"));

        const auto sources = CreateSources(fixture);
        const auto* levelScript = sources.m_map->m_pools.GetAsset<IW3::AssetRawFile>(MAP_SCRIPT);
        REQUIRE(levelScript);
        const auto planned = porting::iw3_to_iw4::PlannedScriptReferences(*levelScript, sources.Scope(), StockOf(fixture, *stock));
        const auto reference = std::ranges::find_if(planned,
                                                    [](const porting::NamedReference& candidate)
                                                    {
                                                        return candidate.m_type == IW3::ASSET_TYPE_FX && candidate.m_name == "xw/missing_smoke";
                                                    });
        REQUIRE(reference != planned.end());
        REQUIRE(reference->m_absent_behavior);
        CHECK(reference->m_absent_behavior->contains("misc/missing_fx"));
    }

    TEST_CASE("An effect a map script loads that only the destination stock holds is borrowed from it under its name", "[porting][iw3][iw4][scripts][fx]")
    {
        ScriptFixture fixture;
        fixture.Insert(R"(level.crateSmoke = loadfx( "xw/missing_smoke" );)");
        auto stock = CreateStock(fixture);
        auto* effect = stock->Memory().Alloc<IW4::FxEffectDef>();
        effect->name = stock->Memory().Dup("xw/missing_smoke");
        stock->m_pools.AddAsset(IW4::ASSET_TYPE_FX, "xw/missing_smoke", effect, {}, {}, {});

        const auto sources = CreateSources(fixture);
        const auto* levelScript = sources.m_map->m_pools.GetAsset<IW3::AssetRawFile>(MAP_SCRIPT);
        REQUIRE(levelScript);
        const auto planned = porting::iw3_to_iw4::PlannedScriptReferences(*levelScript, sources.Scope(), StockOf(fixture, *stock));
        const auto reference = std::ranges::find_if(planned,
                                                    [](const porting::NamedReference& candidate)
                                                    {
                                                        return candidate.m_type == IW3::ASSET_TYPE_FX && candidate.m_name == "xw/missing_smoke";
                                                    });
        REQUIRE(reference != planned.end());
        REQUIRE(reference->m_absent_behavior);
        CHECK(reference->m_absent_behavior->contains("which the conversion borrows"));

        Destination destination(GameId::IW4, "mp_iw3_scripted");
        {
            const auto result = PortScripts(fixture, destination, *stock);
            if (!result)
                FAIL(result.error());
        }
        const auto* borrowed = destination.m_zone->m_pools.GetAsset(IW4::ASSET_TYPE_FX, ",xw/missing_smoke");
        REQUIRE(borrowed);
        CHECK(borrowed->IsReference());
        const auto loaded = WriteAndLoad(destination);
        CHECK(ConvertedTexts(*loaded).at(RENAMED_SCRIPT).contains(R"(level.crateSmoke = loadfx( "xw/missing_smoke" );)"));
    }

    TEST_CASE("Only GSC scripts convert", "[porting][iw3][iw4][scripts]")
    {
        const ScriptFixture fixture;
        const auto stock = CreateStock(fixture);
        auto sources = CreateSources(fixture);
        AddIW3Script(*sources.m_map, "maps/mp/readme.txt", "not a script");
        Destination destination(GameId::IW4, "ScriptRefused");
        porting::AssetPorter porter(sources.Scope(), destination.m_context, StockOf(fixture, *stock));
        const auto result = porter.Port<IW3::AssetRawFile>("maps/mp/readme.txt");
        REQUIRE(!result);
        CHECK(result.error().contains("only GSC scripts convert"));
        CHECK(!destination.m_zone->IsValid());
    }

    TEST_CASE("A script outside the maps keeps its paths, has no vision and names a model the destination loads by a private name",
              "[porting][iw3][iw4][scripts]")
    {
        ScriptFixture fixture;
        fixture.m_destructible_assets = true;
        fixture.m_stock_lid = true;
        const auto stock = CreateStock(fixture);
        Destination destination(GameId::IW4, "iw4x_team_scripted");
        {
            auto sources = CreateSources(fixture);
            AddIW3Script(*sources.m_common,
                         "mptype/mptype_scripted.gsc",
                         "main()\n{\n\tcharacter\\character_scripted::main();\n}\n\nprecache()\n{\n\tcharacter\\character_scripted::precache();\n}\n");
            AddIW3Script(*sources.m_common,
                         "character/character_scripted.gsc",
                         "main()\n{\n\tself setModel(\"scripted_crate\");\n\tself attach(\"scripted_crate_broken\", \"\", true);\n\tself "
                         "setViewmodel(\"scripted_crate_lid\");\n}\n\nprecache()\n{\n\tprecacheModel(\"scripted_crate\");\n\tprecacheModel(\"scripted_crate_"
                         "broken\");\n\tprecacheModel(\"scripted_crate_lid\");\n}\n");
            porting::AssetPorter porter(sources.Scope(), destination.m_context, StockOf(fixture, *stock));
            const auto result = porter.Port<IW3::AssetRawFile>("mptype/mptype_scripted.gsc");
            if (!result)
                FAIL(result.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto texts = ConvertedTexts(*loaded);
        CHECK(texts.size() == 2u);
        REQUIRE(texts.contains("mptype/mptype_scripted.gsc"));
        REQUIRE(texts.contains("character/character_scripted.gsc"));
        const auto& character = texts.at("character/character_scripted.gsc");
        INFO(character);
        CHECK(character.contains("self setModel(\"scripted_crate\");"));
        CHECK(character.contains("self attach(\"scripted_crate_broken\", \"\", true);"));
        CHECK(!character.contains("\"scripted_crate_lid\""));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>("scripted_crate"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>("scripted_crate_broken"));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetXModel>("scripted_crate_lid"));

        const auto at = character.find("setViewmodel(\"");
        REQUIRE(at != std::string::npos);
        const auto start = at + std::string_view("setViewmodel(\"").size();
        const auto lid = character.substr(start, character.find('"', start) - start);
        CHECK(lid.starts_with("porting_iw3_"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetXModel>(lid));
        CHECK(character.contains(std::format("precacheModel(\"{}\");", lid)));
    }
} // namespace
