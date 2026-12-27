#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace stock_material_test;

namespace
{
    const std::vector<std::string> IW4_MAP_STOCK{
        "code_post_gfx_mp", "common_mp", "mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"};

    std::vector<const Zone*> Pointers(const std::vector<std::unique_ptr<Zone>>& zones)
    {
        std::vector<const Zone*> pointers;
        for (const auto& zone : zones)
            pointers.emplace_back(zone.get());
        return pointers;
    }

    std::vector<std::unique_ptr<Zone>> LoadZones(const char* variable, const std::vector<std::string>& names)
    {
        std::vector<std::unique_ptr<Zone>> zones;
        for (const auto& name : names)
            zones.emplace_back(LoadZone(variable, name));
        return zones;
    }

    template<typename Material_t> std::optional<std::array<float, 4>> ConstantOf(const Material_t& material, const std::uint32_t hash)
    {
        for (auto i = 0u; i < material.constantCount; i++)
        {
            const auto& constant = material.constantTable[i];
            if (constant.nameHash == hash)
                return std::array{constant.literal.x, constant.literal.y, constant.literal.z, constant.literal.w};
        }
        return std::nullopt;
    }

    template<typename Material_t> void SetConstant(Material_t& material, const std::uint32_t hash, const std::array<float, 4>& value)
    {
        for (auto i = 0u; i < material.constantCount; i++)
        {
            auto& constant = material.constantTable[i];
            if (constant.nameHash != hash)
                continue;
            constant.literal.x = value[0];
            constant.literal.y = value[1];
            constant.literal.z = value[2];
            constant.literal.w = value[3];
            return;
        }
        FAIL("the material has no such constant");
    }

    std::string PortError(Zone& source,
                          const std::vector<const Zone*>& dependencies,
                          const char* resourceVariable,
                          const GameId destinationGame,
                          const std::vector<const Zone*>& stock,
                          const std::string& name)
    {
        const auto resources = LoadResources(std::filesystem::path(std::getenv(resourceVariable)) / "main");
        const porting::SourceScope scope(source, dependencies, resources.get());
        Destination destination(destinationGame, "Refused");
        porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(stock));
        std::optional<std::string> error;
        if (destinationGame == GameId::IW4)
        {
            if (const auto result = porter.Port<IW3::AssetMaterial>(name); !result)
                error = result.error();
        }
        else if (const auto result = porter.Port<IW4::AssetMaterial>(name); !result)
            error = result.error();
        if (!error)
            return {};
        CHECK(!destination.m_zone->IsValid());
        return *error;
    }

    std::string Iw3RefusalReason(const std::string& zoneName,
                                 const std::string& name,
                                 const std::vector<const Zone*>& stock,
                                 const std::function<void(IW3::Material&)>& modify)
    {
        const auto zone = LoadZone("OAT_IW3_PATH", zoneName);
        const auto dependencies = LoadZones("OAT_IW3_PATH", DependencyZones(zoneName));
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(zone.get());
        auto source = CreateSourceZone(GameId::IW3, "Refused");
        modify(*CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *zone, name, name));
        return PortError(*source, scopeZones, "OAT_IW3_PATH", GameId::IW4, stock, name);
    }

    TEST_CASE("Stock IW3 shadow casters keep their shadow behaviour in IW4", "[porting][iw3][iw4][material][shadowcaster][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto broadcast = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_broadcast", IW4_MAP_STOCK, {"wc/shadowcaster", "wc/caulk_shadow"}, [](const Zone&) {});
        const auto backlot = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_backlot", IW4_MAP_STOCK, {"mc/mtl_tree_shadow_caster"}, [](const Zone&) {});

        const auto& world = MaterialIn<IW4::AssetMaterial>(*broadcast, "wc/shadowcaster");
        CHECK(TechsetOf(world) == "wc_shadowcaster");
        CHECK((world.info.gameFlags & 0xc0) == 0x40);
        CHECK(world.cameraRegion == 4);

        const auto& model = MaterialIn<IW4::AssetMaterial>(*backlot, "mc/mtl_tree_shadow_caster");
        CHECK(TechsetOf(model) == "mc_shadowcaster_atest");
        CHECK((model.info.gameFlags & 0xc0) == 0x80);
        CHECK(model.cameraRegion == 4);
        CHECK(model.textureCount == 1);

        const auto& tools = MaterialIn<IW4::AssetMaterial>(*broadcast, "wc/caulk_shadow");
        CHECK(TechsetOf(tools) == "wc_tools");
        CHECK(tools.cameraRegion == 4);
    }

    TEST_CASE("Stock IW3 foliage, canopy and flag materials port to the IW4 sets that match their shaders",
              "[porting][iw3][iw4][material][foliage][flag][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto backlot = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                 "OAT_IW3_PATH",
                                                                 "OAT_IW4_PATH",
                                                                 "mp_backlot",
                                                                 IW4_MAP_STOCK,
                                                                 {"mc/mtl_palmtree_fronds", "mc/mtl_palmtree_bark", "mc/mtl_canopy_metal"},
                                                                 [](const Zone&) {});
        const auto citystreets = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_citystreets", IW4_MAP_STOCK, {"mc/mtl_flag_opfor"}, [](const Zone&) {});
        const auto afghan = LoadZone("OAT_IW4_PATH", "mp_afghan");

        const auto& fronds = MaterialIn<IW4::AssetMaterial>(*backlot, "mc/mtl_palmtree_fronds");
        CHECK(TechsetOf(fronds) == "mc_l_t0c0n0s0");
        CHECK((fronds.info.gameFlags & 0xc0) == 0x80);
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*backlot, "mc/mtl_palmtree_bark")) == "mc_l_r0c0n0s0");

        const auto& canopy = MaterialIn<IW4::AssetMaterial>(*backlot, "mc/mtl_canopy_metal");
        CHECK(TechsetOf(canopy) == "mc_l_sm_t0c0s0_nocast");
        CHECK((canopy.info.gameFlags & 0xc0) == 0);

        const auto& flag = MaterialIn<IW4::AssetMaterial>(*citystreets, "mc/mtl_flag_opfor");
        const auto& stockFlag = MaterialIn<IW4::AssetMaterial>(*afghan, "mc/mtl_flag_opforce");
        CheckStates(flag, stockFlag);
        CHECK(flag.info.sortKey == stockFlag.info.sortKey);
        CHECK(ConstantOf(flag, porting::iw3_iw4::FLAG_PARMS_HASH) == porting::iw3_iw4::IW3_FLAG_PARMS);
    }

    TEST_CASE("Stock IW3 godray, world falloff, distortion and ambient world materials port to their IW4 counterparts",
              "[porting][iw3][iw4][material][falloff][distortion][ambient][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto backlot = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                 "OAT_IW3_PATH",
                                                                 "OAT_IW4_PATH",
                                                                 "mp_backlot",
                                                                 IW4_MAP_STOCK,
                                                                 {"mc/gfx_floodlight_beam_godray75", "wc/utility_light_godray", "wc/$default3d"},
                                                                 [](const Zone&) {});
        const auto overgrown = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_overgrown", IW4_MAP_STOCK, {"wc/office_brickglass", "wc/treeline01"}, [](const Zone&) {});
        const auto iw3Backlot = LoadZone("OAT_IW3_PATH", "mp_backlot");
        const auto rundown = LoadZone("OAT_IW4_PATH", "mp_rundown");
        const auto estate = LoadZone("OAT_IW4_PATH", "mp_estate");

        const auto& godray = MaterialIn<IW4::AssetMaterial>(*backlot, "mc/gfx_floodlight_beam_godray75");
        CHECK(TechsetOf(godray).starts_with("mc_effect_zfeather_falloff_"));
        CHECK(TechsetOf(godray).ends_with("_nofog_eyeoffset"));
        CHECK(ConstantOf(godray, porting::iw3_iw4::EYE_OFFSET_PARMS_HASH)
              == ConstantOf(MaterialIn<IW3::AssetMaterial>(*iw3Backlot, "mc/gfx_floodlight_beam_godray75"), porting::iw3_iw4::EYE_OFFSET_PARMS_HASH));

        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*backlot, "wc/utility_light_godray")).starts_with("wc_unlit_falloff_"));
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*backlot, "wc/$default3d")) == "wc_default");

        const auto& glass = MaterialIn<IW4::AssetMaterial>(*overgrown, "wc/office_brickglass");
        const auto& stockGlass = MaterialIn<IW4::AssetMaterial>(*rundown, "wc/office_brickglass");
        CheckStates(glass, stockGlass);
        REQUIRE(glass.textureCount == 1);
        REQUIRE(stockGlass.textureCount == 1);
        CHECK(glass.textureTable[0].nameHash == stockGlass.textureTable[0].nameHash);
        CHECK(glass.textureTable[0].semantic == 2);
        CHECK(ConstantOf(glass, 0xf37b6913u) == ConstantOf(stockGlass, 0xf37b6913u));
        CHECK(glass.info.sortKey == stockGlass.info.sortKey);

        const auto& treeline = MaterialIn<IW4::AssetMaterial>(*overgrown, "wc/treeline01");
        CheckStates(treeline, MaterialIn<IW4::AssetMaterial>(*estate, "wc/tree01"));
        CHECK((treeline.info.gameFlags & 0xc0) == 0x80);
    }

    TEST_CASE("Stock IW3 unlit alpha-tested materials port to the IW4 unlit replace sets with their alpha test",
              "[porting][iw3][iw4][material][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto bog = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_bog", IW4_MAP_STOCK, {"mc/mtl_facade_building_01"}, [](const Zone&) {});
        const auto snow = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_crash_snow", IW4_MAP_STOCK, {"wc/holiday_white_lights"}, [](const Zone&) {});

        const auto& facade = MaterialIn<IW4::AssetMaterial>(*bog, "mc/mtl_facade_building_01");
        CHECK(TechsetOf(facade) == "mc_unlit_replace_lin_nocast");
        const auto& lights = MaterialIn<IW4::AssetMaterial>(*snow, "wc/holiday_white_lights");
        CHECK(TechsetOf(lights) == "wc_unlit_replace_lin_nocast");
        for (const auto* material : {&facade, &lights})
        {
            CAPTURE(material->info.name);
            REQUIRE(material->stateBitsCount > 0);
            for (const auto& [bits0, bits1] : BitsOf(*material))
            {
                if ((bits0 & 0x80000000u) == 0)
                    CHECK((bits0 & 0x3800u) == 0x3000u);
            }
        }
    }

    TEST_CASE("The IW3 ambient world materials come back from IW4 to their IW3 stock counterpart", "[porting][iw4][iw3][material][ambient][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW4::AssetMaterial>(
            GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "mp_estate", {"code_post_gfx_mp", "common_mp", "mp_overgrown"}, {"wc/tree01"}, [](const Zone&) {});
        const auto overgrown = LoadZone("OAT_IW3_PATH", "mp_overgrown");
        const auto& tree = MaterialIn<IW3::AssetMaterial>(*loaded, "wc/tree01");
        CheckStates(tree, MaterialIn<IW3::AssetMaterial>(*overgrown, "wc/treeline01"));
    }

    TEST_CASE("Unsupported IW3 configurations of the new material families are refused with their property",
              "[porting][iw3][iw4][material][shadowcaster][flag][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stockZones = LoadZones("OAT_IW4_PATH", IW4_MAP_STOCK);
        const auto stock = Pointers(stockZones);
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto keep = [](IW3::Material&) {};

        const std::vector<std::tuple<std::string, std::string, std::vector<const Zone*>, std::function<void(IW3::Material&)>, std::string>> cases{
            {"mp_backlot",
             "mc/mtl_tree_shadow_caster",                stock,
             [](IW3::Material& material)
             {
                 for (auto i = 0u; i < material.stateBitsCount; i++)
                     material.stateBitsTable[i].loadBits.raw[0] &= ~0x3800u;
             },                                                                       "its render states are not the alpha-tested shadow caster ones of its technique set"   },
            {"mp_backlot",
             "mc/mtl_tree_shadow_caster",                {codePostGfxMp.get()},
             keep,                                                                    R"(no zone of the destination stock contains IW4 techniqueset "mc_shadowcaster_atest")"},
            {"mp_carentan",   "mc/mtl_highrise_facade",  stock,                 keep, R"(no zone of the destination stock contains IW4 techniqueset "mc_unlit_nofog")"},
            {"mp_crash_snow", "wc/holiday_color_lights", stock,                 keep, R"(no zone of the destination stock contains IW4 techniqueset "wc_unlit_nofog")"                                          },
            {"mp_carentan",   "wc/ct_sign_hotel02",      stock,                 keep, R"(no zone of the destination stock contains IW4 techniqueset "wc_l_sm_a0c0")"                                      },
        };
        for (const auto& [zoneName, name, destinationStock, modify, error] : cases)
        {
            CAPTURE(zoneName, name, error);
            const auto reason = Iw3RefusalReason(zoneName, name, destinationStock, modify);
            CAPTURE(reason);
            CHECK(reason.contains(error));
        }
    }

    TEST_CASE("IW4 flags whose animation IW3 can't draw are refused", "[porting][iw4][iw3][material][flag][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto afghan = LoadZone("OAT_IW4_PATH", "mp_afghan");
        const auto dependencies = LoadZones("OAT_IW4_PATH", DependencyZones("mp_afghan"));
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(afghan.get());
        const auto iw3Stock = LoadZones("OAT_IW3_PATH", {"code_post_gfx_mp", "common_mp"});

        auto source = CreateSourceZone(GameId::IW4, "Refused");
        CopyMaterial<IW4::AssetMaterial>(*source, IW4::ASSET_TYPE_MATERIAL, *afghan, "mc/mtl_flag_opforce", "mc/mtl_flag_opforce");
        const auto casting = PortError(*source, scopeZones, "OAT_IW4_PATH", GameId::IW3, Pointers(iw3Stock), "mc/mtl_flag_opforce");
        CAPTURE(casting);
        CHECK(casting.contains("its game flags 0x90 are not 0x10"));

        auto modified = CreateSourceZone(GameId::IW4, "Refused");
        auto* animated = CopyMaterial<IW4::AssetMaterial>(*modified, IW4::ASSET_TYPE_MATERIAL, *afghan, "mc/mtl_flag_opforce", "mc/mtl_flag_opforce");
        animated->info.gameFlags = 0x10;
        SetConstant(*animated, porting::iw3_iw4::FLAG_PARMS_HASH, {2.0f, 0.5f, 0.0f, 0.0f});
        const auto reason = PortError(*modified, scopeZones, "OAT_IW4_PATH", GameId::IW3, Pointers(iw3Stock), "mc/mtl_flag_opforce");
        CAPTURE(reason);
        CHECK(reason.contains("are not the (1, 0, 0, 0) of IW3's flag animation"));
    }
} // namespace
