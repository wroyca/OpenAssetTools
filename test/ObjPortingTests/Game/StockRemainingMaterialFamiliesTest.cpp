#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/AdmittedTechniques.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace stock_material_test;

namespace
{
    const std::vector<std::string> WORLD_STOCK{"code_post_gfx_mp", "common_mp", "mp_underpass", "mp_terminal", "mp_afghan"};

    struct Stock
    {
        std::vector<std::unique_ptr<Zone>> m_zones;
        std::vector<const Zone*> m_pointers;
    };

    Stock LoadStock(const std::vector<std::string>& names, const bool admitted)
    {
        const auto directory = fs::path(std::getenv("OAT_IW4_PATH")) / "zone" / "english";
        Stock stock;
        for (const auto& name : names)
            stock.m_pointers.emplace_back(stock.m_zones.emplace_back(LoadStockZone(directory, name)).get());
        if (admitted)
            AddAdmittedTechniques(directory, stock.m_zones, stock.m_pointers);
        return stock;
    }

    struct Attempt
    {
        std::unique_ptr<Zone> m_zone;
        std::string m_error;
        std::string m_invalidation;
    };

    template<typename SourceAsset_t = IW3::AssetMaterial>
    Attempt Port(const std::string& zoneName,
                 const std::vector<std::string>& stockNames,
                 const bool admitted,
                 const std::vector<std::string>& assets,
                 const std::function<void(Zone&)>& prepare = {})
    {
        const fs::path sourceDirectory = fs::path(std::getenv("OAT_IW3_PATH")) / "zone" / "english";
        const auto stockZones = LoadStock(stockNames, admitted);
        const auto stock = ComparisonStock(stockZones.m_pointers);

        Attempt attempt;
        Destination destination(GameId::IW4, "mod", true);
        {
            const auto resources = LoadResources(fs::path(std::getenv("OAT_IW3_PATH")) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones(zoneName))
                dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(sourceDirectory, name)).get());
            const auto source = LoadStockZone(sourceDirectory, zoneName);
            if (prepare)
                prepare(*source);

            const porting::SourceScope scope(*source, dependencyPointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& asset : assets)
            {
                const auto result = porter.template Port<SourceAsset_t>(asset);
                if (!result)
                {
                    attempt.m_error = result.error();
                    attempt.m_invalidation = destination.m_zone->InvalidationReason();
                    return attempt;
                }
            }
            porter.Complete();
        }

        attempt.m_zone = WriteAndLoad(destination);
        return attempt;
    }

    template<typename SourceAsset_t = IW3::AssetMaterial>
    std::unique_ptr<Zone> PortOrFail(const std::string& zoneName,
                                     const std::vector<std::string>& stockNames,
                                     const bool admitted,
                                     const std::vector<std::string>& assets,
                                     const std::function<void(Zone&)>& prepare = {})
    {
        auto attempt = Port<SourceAsset_t>(zoneName, stockNames, admitted, assets, prepare);
        if (!attempt.m_zone)
            FAIL(attempt.m_error);
        return std::move(attempt.m_zone);
    }

    const IW4::MaterialTechnique& LitTechnique(const IW4::Material& material)
    {
        REQUIRE(material.techniqueSet);
        const auto* technique = material.techniqueSet->techniques[IW4::TECHNIQUE_LIT];
        REQUIRE(technique);
        return *technique;
    }

    std::string ShaderName(const char* name)
    {
        return name && name[0] == ',' ? name + 1 : (name ? name : "");
    }

    TEST_CASE("IW3 opaque world materials at the window sort draw at IW4's window sort", "[porting][iw3][iw4][material][world][window][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");
        const auto& opaque = MaterialIn<IW4::AssetMaterial>(*underpass, "wc/me_wire_black");

        const auto lit = PortOrFail("mp_bloc",
                                    WORLD_STOCK,
                                    false,
                                    {"wc/ch_window3x4stonelit", "wc/window_copy"},
                                    [](Zone& source)
                                    {
                                        CopyMaterial<IW3::AssetMaterial>(source, IW3::ASSET_TYPE_MATERIAL, source, "wc/ch_window3x4stonelit", "wc/window_copy");
                                    });
        const auto& window = MaterialIn<IW4::AssetMaterial>(*lit, "wc/ch_window3x4stonelit");
        CHECK(window.info.sortKey == 24u);
        CHECK(window.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
        CHECK(window.info.gameFlags == 0x52u);
        CHECK(TechsetOf(window) == "wc_l_sm_r0c0");
        CHECK(EntriesOf(window) == EntriesOf(opaque));
        CHECK(BitsOf(window) == BitsOf(opaque));
        CHECK(window.stateFlags == opaque.stateFlags);

        const auto& copy = MaterialIn<IW4::AssetMaterial>(*lit, "wc/window_copy");
        CHECK(copy.techniqueSet == window.techniqueSet);
        REQUIRE(copy.textureCount == window.textureCount);
        for (auto i = 0u; i < window.textureCount; i++)
            CHECK(copy.textureTable[i].u.image == window.textureTable[i].u.image);

        const auto unlit = PortOrFail("mp_countdown", WORLD_STOCK, false, {"wc/ch_window3x4stone_a"});
        const auto& replace = MaterialIn<IW4::AssetMaterial>(*unlit, "wc/ch_window3x4stone_a");
        CHECK(replace.info.sortKey == 24u);
        CHECK(replace.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
        CHECK(TechsetOf(replace) == "wc_unlit_replace_lin_nocast");
    }

    TEST_CASE("Opaque world materials at window sorts other than the inside one are refused", "[porting][iw3][iw4][material][world][window][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto attempt = Port("mp_bloc",
                                  WORLD_STOCK,
                                  false,
                                  {"wc/ch_window3x4stonelit"},
                                  [](Zone& source)
                                  {
                                      auto* material = source.m_pools.GetAsset<IW3::AssetMaterial>("wc/ch_window3x4stonelit")->Asset();
                                      material->info.sortKey = 39;
                                  });
        REQUIRE(!attempt.m_zone);
        CHECK(attempt.m_error.ends_with("its sort key 39 is not the opaque one, 4, the window inside one, 38, nor a decal one"));
        CHECK(!attempt.m_invalidation.empty());
    }

    TEST_CASE("The IW3 additive lit world material ports to the admitted IW4 set as its stock pair", "[porting][iw3][iw4][material][world][admitted][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortOrFail("mp_farm", WORLD_STOCK, true, {"wc/ap_embedded_light_large_glow"});
        const auto hunted = LoadZone("OAT_IW4_PATH", "co_hunted");
        const auto& material = MaterialIn<IW4::AssetMaterial>(*ported, "wc/ap_embedded_light_large_glow");
        const auto& stock = MaterialIn<IW4::AssetMaterial>(*hunted, "wc/ap_embedded_light_large_glow");
        CheckStates(material, stock);
        CheckLayout(material, stock);
        CHECK(material.info.sortKey == stock.info.sortKey);
        CHECK(material.info.gameFlags == 0x12u);
        CHECK(stock.info.gameFlags == 0x13u);
        REQUIRE(material.constantCount == 1u);
        CHECK(material.constantTable[0].literal.x == 1.0f);

        const auto& technique = LitTechnique(material);
        CHECK(std::string(technique.name) == LitTechnique(stock).name);
        CHECK(ShaderName(technique.passArray[0].pixelShader->name) == ShaderName(LitTechnique(stock).passArray[0].pixelShader->name));
        CHECK(ported->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "wc_l_sm_a0c0"));
    }

    TEST_CASE("Materials of technique sets that only admission supplies fail without it", "[porting][iw3][iw4][material][world][admitted][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto [zoneName, name, techset] = GENERATE(std::tuple{std::string("mp_farm"), std::string("wc/ap_embedded_light_large_glow"), std::string("wc_l_sm_a0c0")},
                                                        std::tuple{std::string("mp_cargoship"), std::string("wc/ch_hotspot02"), std::string("wc_unlit_falloff_add_lin")});
        CAPTURE(name);
        const auto attempt = Port(zoneName, WORLD_STOCK, false, {name});
        REQUIRE(!attempt.m_zone);
        CHECK(attempt.m_error.contains(std::format(R"(no zone of the destination stock contains IW4 techniqueset "{}")", techset)));
        CHECK(attempt.m_invalidation.starts_with(std::format(R"(Could not port IW3 material "{}")", name)));
    }

    TEST_CASE("The IW3 additive world falloff material keeps its falloff constants on the admitted IW4 set", "[porting][iw3][iw4][material][world][admitted][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortOrFail("mp_cargoship", WORLD_STOCK, true, {"wc/ch_hotspot02"});
        const auto& material = MaterialIn<IW4::AssetMaterial>(*ported, "wc/ch_hotspot02");
        CHECK(TechsetOf(material) == "wc_unlit_falloff_add_lin");
        CHECK(material.info.sortKey == 29u);
        CHECK(material.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);

        std::vector<std::string> names;
        for (auto i = 0u; i < material.constantCount; i++)
            names.emplace_back(material.constantTable[i].name, strnlen(material.constantTable[i].name, sizeof(material.constantTable[i].name)));
        std::ranges::sort(names);
        CHECK(names == std::vector<std::string>{"colorTint", "falloffBegin", "falloffEndCo", "falloffParms"});

        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto* vertexShader = brecourt->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXSHADER, "vertcol_simple_fog_foa.hlsl");
        REQUIRE(vertexShader);
        const auto& expected = static_cast<const IW4::MaterialVertexShader*>(vertexShader->m_ptr)->prog.loadDef;
        const auto& written = LitTechnique(material).passArray[0].vertexShader->prog.loadDef;
        REQUIRE(written.program);
        REQUIRE(written.programSize == expected.programSize);
        CHECK(std::memcmp(written.program, expected.program, expected.programSize * sizeof(*expected.program)) == 0);
    }

    TEST_CASE("IW3 eye-offset effect materials port to their IW4 stock pairs", "[porting][iw3][iw4][material][effect][eyeoffset][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto model = PortOrFail("mp_broadcast", {"code_post_gfx_mp", "common_mp", "mp_afghan"}, false, {"mc/gfx_spotlight_lenseflare_flare_a_eyeoffset"});
        const auto afghan = LoadZone("OAT_IW4_PATH", "mp_afghan");
        CheckSameAsStock(MaterialIn<IW4::AssetMaterial>(*model, "mc/gfx_spotlight_lenseflare_flare_a_eyeoffset"),
                         MaterialIn<IW4::AssetMaterial>(*afghan, "mc/gfx_spotlight_lenseflare_flare_a_eyeoffset"));

        const auto code = PortOrFail("mp_creek", {"code_post_gfx_mp", "common_mp"}, false, {"gfx_spotlight_lensflare_eyeoffset"});
        const auto hunted = LoadZone("OAT_IW4_PATH", "co_hunted");
        CheckSameAsStock(MaterialIn<IW4::AssetMaterial>(*code, "gfx_spotlight_lensflare_eyeoffset"),
                         MaterialIn<IW4::AssetMaterial>(*hunted, "gfx_spotlight_lensflare_eyeoffset"));
    }

    TEST_CASE("Eye-offset effect materials outside their stock configuration are refused", "[porting][iw3][iw4][material][effect][eyeoffset][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto tinted = Port("mp_broadcast",
                                 {"code_post_gfx_mp", "common_mp", "mp_afghan"},
                                 false,
                                 {"mc/gfx_spotlight_lenseflare_flare_a_eyeoffset"},
                                 [](Zone& source)
                                 {
                                     auto* material = source.m_pools.GetAsset<IW3::AssetMaterial>("mc/gfx_spotlight_lenseflare_flare_a_eyeoffset")->Asset();
                                     auto* constants = source.Memory().Alloc<IW3::MaterialConstantDef>(3);
                                     std::memcpy(constants, material->constantTable, sizeof(*constants) * 2);
                                     std::strncpy(constants[2].name, "colorTint", sizeof(constants[2].name));
                                     constants[2].nameHash = 0xb60c3b3au;
                                     constants[2].literal = {1.0f, 1.0f, 1.0f, 1.0f};
                                     material->constantTable = constants;
                                     material->constantCount = 3;
                                 });
        REQUIRE(!tinted.m_zone);
        CHECK(tinted.m_error.contains("it has 3 constants where its technique set family has"));

        const auto additive = Port("mp_broadcast",
                                   {"code_post_gfx_mp", "common_mp", "mp_afghan"},
                                   false,
                                   {"mc/gfx_spotlight_lenseflare_flare_a_eyeoffset"},
                                   [](Zone& source)
                                   {
                                       auto* material = source.m_pools.GetAsset<IW3::AssetMaterial>("mc/gfx_spotlight_lenseflare_flare_a_eyeoffset")->Asset();
                                       auto* bits = source.Memory().Alloc<IW3::GfxStateBits>(material->stateBitsCount);
                                       std::memcpy(bits, material->stateBitsTable, sizeof(*bits) * material->stateBitsCount);
                                       for (auto i = 0u; i < material->stateBitsCount; i++)
                                       {
                                           if (bits[i].loadBits.raw[0] == 0x1812892au)
                                               bits[i].loadBits.raw[0] = 0x18128922u;
                                       }
                                       material->stateBitsTable = bits;
                                   });
        REQUIRE(!additive.m_zone);
        CHECK(additive.m_error.contains("render states"));
    }

    TEST_CASE("Models drawing an eye-offset material convert with it and fail without its set", "[porting][iw3][iw4][material][xmodel][eyeoffset][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto converted = PortOrFail<IW3::AssetXModel>(
            "mp_broadcast", {"code_post_gfx_mp", "common_mp", "mp_brecourt", "mp_rundown", "mp_underpass", "mp_estate", "mp_afghan"}, false, {"com_two_light_fixture_on"});
        const auto& material = MaterialIn<IW4::AssetMaterial>(*converted, "mc/gfx_spotlight_lenseflare_flare_a_eyeoffset");
        CHECK(TechsetOf(material) == "mc_effect_add_eyeoffset");
        CHECK(converted->m_pools.GetAsset(IW4::ASSET_TYPE_XMODEL, "com_two_light_fixture_on"));

        const auto attempt = Port<IW3::AssetXModel>(
            "mp_broadcast", {"code_post_gfx_mp", "common_mp", "mp_brecourt", "mp_rundown", "mp_underpass", "mp_estate"}, false, {"com_two_light_fixture_on"});
        REQUIRE(!attempt.m_zone);
        CAPTURE(attempt.m_error, attempt.m_invalidation);
        CHECK(attempt.m_error.starts_with(R"(Could not port IW3 xmodel "com_two_light_fixture_on")"));
        CHECK(attempt.m_error.contains(R"(the material "mc/gfx_spotlight_lenseflare_flare_a_eyeoffset" of surface)"));
        CHECK(attempt.m_error.contains(R"(no zone of the destination stock contains IW4 techniqueset "mc_effect_add_eyeoffset")"));
        CHECK(attempt.m_invalidation.starts_with(R"(Could not port IW3 material "mc/gfx_spotlight_lenseflare_flare_a_eyeoffset")"));
    }

    TEST_CASE("The IW3 fog cover keeps its unread feather constant on the IW4 unlit blend set", "[porting][iw3][iw4][material][world][fogcover][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortOrFail("mp_creek", WORLD_STOCK, false, {"wc/jeepride_fogcover"});
        const auto& material = MaterialIn<IW4::AssetMaterial>(*ported, "wc/jeepride_fogcover");
        CHECK(TechsetOf(material) == "wc_unlit_blend_lin");
        CHECK(material.info.sortKey == 29u);
        CHECK(material.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
        REQUIRE(material.constantCount == 2u);
        CHECK(std::string(material.constantTable[0].name, strnlen(material.constantTable[0].name, 12)) == "featherParms");
        CHECK(material.constantTable[0].literal.y == 620.0f);
        CHECK(std::string(material.constantTable[1].name, strnlen(material.constantTable[1].name, 12)) == "colorTint");

        const auto opaque = Port("mp_creek",
                                 WORLD_STOCK,
                                 false,
                                 {"wc/jeepride_fogcover"},
                                 [](Zone& source)
                                 {
                                     source.m_pools.GetAsset<IW3::AssetMaterial>("wc/jeepride_fogcover")->Asset()->info.sortKey = 4;
                                 });
        REQUIRE(!opaque.m_zone);
        CHECK(opaque.m_error.contains(R"(for "wc_unlit_replace_lin_nocast", it has 2 constants where its technique set family has 1)"));
    }

    TEST_CASE("IW3 unlit materials without fog port to the composed IW4 sets that draw the same programs", "[porting][iw3][iw4][material][unlit][admitted][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto sameProgram = [](const auto* written, const auto* expected)
        {
            REQUIRE(written);
            REQUIRE(expected);
            REQUIRE(written->prog.loadDef.program);
            REQUIRE(written->prog.loadDef.programSize == expected->prog.loadDef.programSize);
            CHECK(std::memcmp(written->prog.loadDef.program, expected->prog.loadDef.program, expected->prog.loadDef.programSize * sizeof(*expected->prog.loadDef.program))
                  == 0);
        };

        const auto model = PortOrFail("mp_carentan", WORLD_STOCK, true, {"mc/mtl_highrise_facade"});
        const auto& facade = MaterialIn<IW4::AssetMaterial>(*model, "mc/mtl_highrise_facade");
        CHECK(TechsetOf(facade) == "mc_unlit_nofog");
        CHECK(!facade.techniqueSet->techniques[IW4::TECHNIQUE_BUILD_SHADOWMAP_DEPTH]);
        const auto& modelPass = LitTechnique(facade).passArray[0];
        CHECK(std::string(LitTechnique(facade).name) == "vertcol_simple_dtex");
        sameProgram(modelPass.vertexShader,
                    static_cast<const IW4::MaterialVertexShader*>(codePostGfxMp->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXSHADER, "vertcol_simple_nofog_dtex.hlsl")->m_ptr));
        sameProgram(modelPass.pixelShader,
                    static_cast<const IW4::MaterialPixelShader*>(codePostGfxMp->m_pools.GetAsset(IW4::ASSET_TYPE_PIXELSHADER, "vertcol_simple_nofog.hlsl")->m_ptr));

        const auto world = PortOrFail("mp_crash_snow", WORLD_STOCK, true, {"wc/holiday_color_lights"});
        const auto& lights = MaterialIn<IW4::AssetMaterial>(*world, "wc/holiday_color_lights");
        CHECK(TechsetOf(lights) == "wc_unlit_nofog");
        CHECK(std::string(LitTechnique(lights).name) == "vertcol_simple");
        sameProgram(LitTechnique(lights).passArray[0].pixelShader,
                    static_cast<const IW4::MaterialPixelShader*>(codePostGfxMp->m_pools.GetAsset(IW4::ASSET_TYPE_PIXELSHADER, "vertcol_simple_nofog.hlsl")->m_ptr));
        CHECK(lights.techniqueSet->techniques[IW4::TECHNIQUE_LIT] == lights.techniqueSet->techniques[IW4::TECHNIQUE_LIT_DFOG]);
    }

    TEST_CASE("IW3 world unlit materials drawn with screen or additive states keep them on the IW4 sets that draw their colour", "[porting][iw3][iw4][material][unlit][world][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortOrFail("mp_carentan", WORLD_STOCK, true, {"wc/ct_sign_todo01", "wc/ct_sign_bank_neon01"});
        const auto& screen = MaterialIn<IW4::AssetMaterial>(*ported, "wc/ct_sign_todo01");
        CHECK(TechsetOf(screen) == "wc_unlit_screen_lin");
        REQUIRE(screen.stateBitsCount > 0);
        CHECK((screen.stateBitsTable[0].loadBits.raw[0] & 0x7ffu) == 0x12au);

        const auto& additive = MaterialIn<IW4::AssetMaterial>(*ported, "wc/ct_sign_bank_neon01");
        CHECK(TechsetOf(additive) == "wc_unlit_blend_lin");
        REQUIRE(additive.stateBitsCount > 0);
        CHECK((additive.stateBitsTable[0].loadBits.raw[0] & 0x7ffu) == 0x122u);
    }

    TEST_CASE("The IW3 feathered additive eye-offset material ports to the IW4 stock set of that name", "[porting][iw3][iw4][material][effect][eyeoffset][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortOrFail("mp_bog", {"code_post_gfx_mp", "common_mp"}, false, {"gfx_spotlight_lensflare_glwz20_eye10"});
        const auto& material = MaterialIn<IW4::AssetMaterial>(*ported, "gfx_spotlight_lensflare_glwz20_eye10");
        CHECK(TechsetOf(material) == "effect_zfeather_add_eyeoffset");
        REQUIRE(material.stateBitsCount > 0);
        CHECK((material.stateBitsTable[0].loadBits.raw[0] & 0x7ffu) == 0x122u);
    }
} // namespace
