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
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace stock_material_test;

namespace
{
    const std::vector<std::string> AMBIENT_PAIRS{"mc/mtl_desertshrubs", "mc/mtl_hedgewall_lodrenders", "mc/mtl_grey_oak_canopy", "mc/mtl_river_birch_canopy"};

    TEST_CASE("Stock IW3 ambient materials port to their IW4 stock counterparts", "[porting][iw3][iw4][material][ambient][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_overgrown", {"code_post_gfx_mp", "common_mp", "mp_brecourt"}, AMBIENT_PAIRS, [](const Zone&) {});
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        for (const auto& name : AMBIENT_PAIRS)
            CheckSameAsStock(MaterialIn<IW4::AssetMaterial>(*loaded, name), MaterialIn<IW4::AssetMaterial>(*brecourt, name));
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*loaded, "mc/mtl_desertshrubs")) == "mc_ambient_t0c0");
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*loaded, "mc/mtl_grey_oak_canopy")) == "mc_ambient_t0c0_nocast");
    }

    TEST_CASE("Stock IW4 ambient materials port to their IW3 stock counterparts", "[porting][iw4][iw3][material][ambient][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW4::AssetMaterial>(
            GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "mp_brecourt", {"code_post_gfx_mp", "common_mp", "mp_overgrown"}, AMBIENT_PAIRS, [](const Zone&) {});
        const auto overgrown = LoadZone("OAT_IW3_PATH", "mp_overgrown");
        for (const auto& name : AMBIENT_PAIRS)
            CheckSameAsStock(MaterialIn<IW3::AssetMaterial>(*loaded, name), MaterialIn<IW3::AssetMaterial>(*overgrown, name));
    }

    TEST_CASE("Stock IW3 unlit materials select the IW4 unlit set by their blend", "[porting][iw3][iw4][material][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                "OAT_IW3_PATH",
                                                                "OAT_IW4_PATH",
                                                                "common_mp",
                                                                {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                                                                {"mc/mtl_weapon_reflex_lens", "mc/mtl_weapon_trinium_sight"},
                                                                [](const Zone&) {});
        const auto overgrownLoaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                         "OAT_IW3_PATH",
                                                                         "OAT_IW4_PATH",
                                                                         "mp_overgrown",
                                                                         {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                                                                         {"mc/mtl_utility_light_on"},
                                                                         [](const Zone&) {});
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");

        const auto& lens = MaterialIn<IW4::AssetMaterial>(*loaded, "mc/mtl_weapon_reflex_lens");
        CheckStates(lens, MaterialIn<IW4::AssetMaterial>(*commonMp, "mc/mtl_uav_graphic"));
        CheckLayout(lens, MaterialIn<IW4::AssetMaterial>(*commonMp, "mc/mtl_uav_graphic"));
        CHECK(lens.info.sortKey == 29);
        CHECK(lens.info.gameFlags == 0);

        const auto& sight = MaterialIn<IW4::AssetMaterial>(*loaded, "mc/mtl_weapon_trinium_sight");
        CheckStates(sight, MaterialIn<IW4::AssetMaterial>(*commonMp, "mc/mtl_uav_graphic"));
        CHECK(sight.info.sortKey == 53);

        const auto& light = MaterialIn<IW4::AssetMaterial>(*overgrownLoaded, "mc/mtl_utility_light_on");
        CheckStates(light, MaterialIn<IW4::AssetMaterial>(*brecourt, "mc/mtl_floodlight_on"));
        CheckLayout(light, MaterialIn<IW4::AssetMaterial>(*brecourt, "mc/mtl_floodlight_on"));
        CHECK(TechsetOf(light) == "mc_unlit_replace_lin_nocast");
        CHECK(light.info.sortKey == 1);
    }

    TEST_CASE("Stock IW4 unlit materials port to the IW3 unlit set", "[porting][iw4][iw3][material][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW4::AssetMaterial>(GameId::IW3,
                                                                "OAT_IW4_PATH",
                                                                "OAT_IW3_PATH",
                                                                "mp_brecourt",
                                                                {"code_post_gfx_mp", "common_mp", "mp_overgrown"},
                                                                {"mc/mtl_floodlight_on"},
                                                                [](const Zone&) {});
        const auto commonLoaded = PortStockAssets<IW4::AssetMaterial>(GameId::IW3,
                                                                      "OAT_IW4_PATH",
                                                                      "OAT_IW3_PATH",
                                                                      "common_mp",
                                                                      {"code_post_gfx_mp", "common_mp"},
                                                                      {"mc/mtl_uav_graphic", "mc/mtl_vehicle_pavelow_blades"},
                                                                      [](const Zone&) {});
        const auto overgrown = LoadZone("OAT_IW3_PATH", "mp_overgrown");
        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");

        const auto& light = MaterialIn<IW3::AssetMaterial>(*loaded, "mc/mtl_floodlight_on");
        CheckStates(light, MaterialIn<IW3::AssetMaterial>(*overgrown, "mc/mtl_utility_light_on"));
        CheckLayout(light, MaterialIn<IW3::AssetMaterial>(*overgrown, "mc/mtl_utility_light_on"));
        CHECK(light.info.sortKey == 4);

        const auto& graphic = MaterialIn<IW3::AssetMaterial>(*commonLoaded, "mc/mtl_uav_graphic");
        CheckStates(graphic, MaterialIn<IW3::AssetMaterial>(*commonMp, "mc/mtl_weapon_reflex_lens"));
        CHECK(graphic.info.sortKey == 43);

        const auto& blades = MaterialIn<IW3::AssetMaterial>(*commonLoaded, "mc/mtl_vehicle_pavelow_blades");
        CHECK(TechsetOf(blades) == "mc_unlit");
        CHECK(blades.info.sortKey == 43);
        CHECK(blades.stateFlags == 16);
        CHECK(BitsOf(blades).front() == std::pair<std::uint32_t, std::uint32_t>{0x19285165u, 0x0000000cu});
    }

    TEST_CASE("Stock reflex sight materials port both ways with the stock rules", "[porting][iw3][iw4][material][reflex][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto iw4Loaded = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "common_mp", {"code_post_gfx_mp", "common_mp"}, {"mc/mtl_weapon_reflex_red_dot"}, [](const Zone&) {});
        const auto iw3Loaded = PortStockAssets<IW4::AssetMaterial>(
            GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "common_mp", {"code_post_gfx_mp", "common_mp"}, {"mc/mtl_weapon_red_dot3"}, [](const Zone&) {});
        const auto iw3CommonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");

        const auto& toIw4 = MaterialIn<IW4::AssetMaterial>(*iw4Loaded, "mc/mtl_weapon_reflex_red_dot");
        const auto& iw4Stock = MaterialIn<IW4::AssetMaterial>(*iw4CommonMp, "mc/mtl_weapon_red_dot3");
        CheckStates(toIw4, iw4Stock);
        CheckLayout(toIw4, iw4Stock);
        CHECK(toIw4.info.sortKey == iw4Stock.info.sortKey);
        CHECK(toIw4.info.gameFlags == iw4Stock.info.gameFlags);
        const auto& iw3Source = MaterialIn<IW3::AssetMaterial>(*iw3CommonMp, "mc/mtl_weapon_reflex_red_dot");
        CHECK(toIw4.constantTable[0].literal.x == iw3Source.constantTable[0].literal.x);
        CHECK(toIw4.constantTable[0].literal.y == iw3Source.constantTable[0].literal.y);

        const auto& toIw3 = MaterialIn<IW3::AssetMaterial>(*iw3Loaded, "mc/mtl_weapon_red_dot3");
        CheckStates(toIw3, iw3Source);
        CheckLayout(toIw3, iw3Source);
        CHECK(toIw3.info.sortKey == iw3Source.info.sortKey);
        CHECK(toIw3.info.gameFlags == iw3Source.info.gameFlags);
        CHECK(toIw3.constantTable[0].literal.x == iw4Stock.constantTable[0].literal.x);
    }

    struct DecalPair
    {
        std::string m_iw3_zone;
        std::string m_iw4_zone;
        std::vector<std::string> m_names;
    };

    const std::vector<DecalPair> DECAL_PAIRS{
        {.m_iw3_zone = "jeepride",  .m_iw4_zone = "common_mp",     .m_names = {"mc/mtl_mi_28_decals"}                              },
        {.m_iw3_zone = "airlift",   .m_iw4_zone = "af_caves",      .m_names = {"mc/mtl_m1a1_abrams_decals"}                        },
        {.m_iw3_zone = "aftermath", .m_iw4_zone = "mp_checkpoint", .m_names = {"mc/me_sign_roseshop"}                              },
        {.m_iw3_zone = "common",    .m_iw4_zone = "common",        .m_names = {"mc/gfx_impact_concrete01", "mc/gfx_impact_metal01"}},
    };

    template<typename Material_t> unsigned PolygonOffsetOf(const Material_t& material, const unsigned slot)
    {
        const auto entry = EntriesOf(material)[slot];
        REQUIRE(entry != 0xff);
        return (material.stateBitsTable[entry].loadBits.raw[1] >> 4) & 3u;
    }

    TEST_CASE("Stock IW3 decal materials port to their IW4 stock counterparts", "[porting][iw3][iw4][material][decal][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : DECAL_PAIRS)
        {
            CAPTURE(pair.m_iw3_zone);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                    "OAT_IW3_PATH",
                                                                    "OAT_IW4_PATH",
                                                                    pair.m_iw3_zone,
                                                                    {"code_post_gfx_mp", "common_mp", pair.m_iw4_zone},
                                                                    pair.m_names,
                                                                    [](const Zone&) {});
            const auto counterparts = LoadZone("OAT_IW4_PATH", pair.m_iw4_zone);
            for (const auto& name : pair.m_names)
            {
                const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, name);
                const auto& stock = MaterialIn<IW4::AssetMaterial>(*counterparts, name);
                CAPTURE(name);
                CheckStates(ported, stock);
                CheckLayout(ported, stock);
                CHECK(ported.info.sortKey == stock.info.sortKey);
                CHECK(stock.info.gameFlags & 0x1u);
                CHECK(ported.info.gameFlags == (stock.info.gameFlags & ~0x1u));
                CHECK(PolygonOffsetOf(ported, IW4::TECHNIQUE_LIT) == PolygonOffsetOf(stock, IW4::TECHNIQUE_LIT));
                CHECK(ported.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
            }
        }
    }

    TEST_CASE("Stock IW4 decal materials port to their IW3 stock counterparts", "[porting][iw4][iw3][material][decal][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : DECAL_PAIRS)
        {
            CAPTURE(pair.m_iw4_zone);
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(GameId::IW3,
                                                                    "OAT_IW4_PATH",
                                                                    "OAT_IW3_PATH",
                                                                    pair.m_iw4_zone,
                                                                    {"code_post_gfx_mp", "common_mp", pair.m_iw3_zone},
                                                                    pair.m_names,
                                                                    [](const Zone&) {});
            const auto counterparts = LoadZone("OAT_IW3_PATH", pair.m_iw3_zone);
            for (const auto& name : pair.m_names)
            {
                const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, name);
                const auto& stock = MaterialIn<IW3::AssetMaterial>(*counterparts, name);
                CAPTURE(name);
                CheckStates(ported, stock);
                CheckLayout(ported, stock);
                CHECK(ported.info.sortKey == stock.info.sortKey);
                CHECK(ported.info.gameFlags == (stock.info.gameFlags | 0x4u));
                CHECK(PolygonOffsetOf(ported, IW3::TECHNIQUE_LIT) == PolygonOffsetOf(stock, IW3::TECHNIQUE_LIT));
            }
        }
    }

    TEST_CASE("Modified stock decal materials are refused", "[porting][iw3][iw4][material][decal][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto jeepride = LoadZone("OAT_IW3_PATH", "jeepride");
        const auto common = LoadZone("OAT_IW3_PATH", "common");
        const auto codePostGfx = LoadZone("OAT_IW3_PATH", "code_post_gfx");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");

        const auto decal = [&jeepride](Zone& zone, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, *jeepride, "mc/mtl_mi_28_decals", name);
        };
        const auto setOffset = [](IW3::Material& material, const unsigned offset)
        {
            for (auto i = 0u; i < material.stateBitsCount; i++)
            {
                auto& bits1 = material.stateBitsTable[i].loadBits.raw[1];
                if ((bits1 & 0x30u) == 0x10u)
                    bits1 = (bits1 & ~0x30u) | (offset << 4);
            }
        };

        auto source = CreateSourceZone(GameId::IW3, "ModifiedDecals");
        std::vector<std::tuple<std::string, std::string, std::vector<const Zone*>>> cases;
        const std::vector<const Zone*> stockZones{iw4CodePostGfxMp.get(), iw4CommonMp.get()};

        setOffset(*decal(*source, "mc/decal_shadowmap_offset"), 3);
        cases.emplace_back("mc/decal_shadowmap_offset", "its render states are not the blended ones of its technique set with back or no culling", stockZones);

        decal(*source, "mc/decal_opaque_sort")->info.sortKey = 43;
        cases.emplace_back("mc/decal_opaque_sort", "it has a polygon offset but its sort key 43 is not a decal one", stockZones);

        decal(*source, "mc/decal_unestablished_sort")->info.sortKey = 16;
        cases.emplace_back("mc/decal_unestablished_sort", "its sort key 16 is not one of the translucent ones", stockZones);

        decal(*source, "mc/decal_marks_flag")->info.gameFlags = 0x11;
        cases.emplace_back("mc/decal_marks_flag", "its game flags 0x11 are not 0x10, with or without the no-marks flag 0x4", stockZones);

        decal(*source, "mc/decal_missing_techset");
        cases.emplace_back("mc/decal_missing_techset", "its technique set could not be resolved", std::vector<const Zone*>{iw4CodePostGfxMp.get()});

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, {jeepride.get(), common.get(), codePostGfx.get()}, resources.get());
        for (const auto& [name, error, zones] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW4, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(zones));
            const auto result = porter.Port<IW3::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
        }
    }

    TEST_CASE("Modified stock IW3 model family materials are refused", "[porting][iw3][iw4][material][reflex][ambient][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto overgrown = LoadZone("OAT_IW3_PATH", "mp_overgrown");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto stock = porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get(), brecourt.get()});

        const auto reflex = [&commonMp](Zone& zone, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, *commonMp, "mc/mtl_weapon_reflex_red_dot", name);
        };
        const auto ambient = [&overgrown](Zone& zone, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, *overgrown, "mc/mtl_desertshrubs", name);
        };
        const auto unlit = [&commonMp](Zone& zone, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, *commonMp, "mc/mtl_weapon_reflex_lens", name);
        };

        auto source = CreateSourceZone(GameId::IW3, "ModifiedFamilies");
        std::vector<std::pair<std::string, std::string>> cases;

        reflex(*source, "mc/reflex_sorted")->info.sortKey = 43;
        cases.emplace_back("mc/reflex_sorted", "its sort key 43 is not the viewmodel effect one, 59");

        auto* tinted = reflex(*source, "mc/reflex_tinted");
        tinted->constantTable[1].nameHash = porting::iw3_iw4::COLOR_TINT_HASH;
        std::strncpy(tinted->constantTable[1].name, "colorTint", sizeof(tinted->constantTable[1].name));
        tinted->constantCount = 2;
        cases.emplace_back("mc/reflex_tinted", "it has 2 constants where its technique set family has 1");

        auto* alphaTested = reflex(*source, "mc/reflex_alpha_tested");
        alphaTested->stateBitsTable[0].loadBits.raw[0] = (alphaTested->stateBitsTable[0].loadBits.raw[0] & ~0x3800u) | 0x3000u;
        cases.emplace_back("mc/reflex_alpha_tested", "its render states are not the blended ones of its technique set with back or no culling");

        auto* shadowless = ambient(*source, "mc/ambient_flagged");
        shadowless->info.gameFlags = 0x10;
        cases.emplace_back("mc/ambient_flagged", "its game flags 0x10 are none of 0x40, 0x0, with or without the no-marks flag 0x4");

        auto* culled = ambient(*source, "mc/ambient_culled");
        for (auto i = 0u; i < culled->stateBitsCount; i++)
        {
            auto& bits0 = culled->stateBitsTable[i].loadBits.raw[0];
            if ((bits0 & 0xc000u) == 0x4000u && (bits0 >> 28) != 8u)
                bits0 = (bits0 & ~0xc000u) | 0x8000u;
        }
        cases.emplace_back("mc/ambient_culled", "its render states are not the alpha-tested ones of its technique set with no culling");

        auto* additive = unlit(*source, "mc/unlit_additive");
        additive->stateBitsTable[0].loadBits.raw[0] = (additive->stateBitsTable[0].loadBits.raw[0] & ~0xffu) | 0x22u;
        cases.emplace_back(
            "mc/unlit_additive",
            R"(it matches none of the IW4 counterparts of its technique set: for "mc_unlit_replace_lin_nocast", its sort key 43 is not the opaque one, 4, nor a decal one; for "mc_unlit_blend_lin", its render states are not the blended ones)");

        auto* casting = unlit(*source, "mc/unlit_casting");
        casting->info.gameFlags = 0x40;
        cases.emplace_back("mc/unlit_casting", "its game flags 0x40 are not 0x0, with or without the no-marks flag 0x4");

        const porting::SourceScope scope(*source, {commonMp.get(), codePostGfxMp.get(), overgrown.get()});
        for (const auto& [name, error] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW4, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW3::AssetMaterial>(name);
            REQUIRE(!result);
            CHECK(result.error().contains(error));
        }
    }

    TEST_CASE("Stock IW4 model family materials outside the rules are refused", "[porting][iw4][iw3][material][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto iw3CodePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw3CommonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto stock = porting_test::ComparisonStock({iw3CodePostGfxMp.get(), iw3CommonMp.get()});

        const porting::SourceScope scope(*commonMp, {codePostGfxMp.get()});
        const std::vector<std::pair<std::string, std::string>> cases{
            {"mc/mtl_weapon_trinium_sight",  "its sort key 33 is not one of the translucent ones, blend / additive (29) and viewmodel effect (53)"},
            {"mc/mtl_weapon_thermal_screen", R"(its technique set "mc_unlit_replace_lin" has no IW3 counterpart yet)"                             },
            {"mc/gfx_impact_glass01",        "its sort key 26 is not one of the translucent ones"                                                 },
        };
        for (const auto& [name, error] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW3, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW4::AssetMaterial>(name);
            REQUIRE(!result);
            CHECK(result.error().contains(error));
        }
    }
} // namespace
