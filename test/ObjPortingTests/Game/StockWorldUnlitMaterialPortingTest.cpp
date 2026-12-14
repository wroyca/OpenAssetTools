#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace stock_material_test;

namespace
{
    constexpr auto BLEND_ZERO = 1u;
    constexpr auto BLEND_ONE = 2u;
    constexpr auto BLEND_SRC_COLOR = 3u;
    constexpr auto BLEND_DEST_COLOR = 9u;

    std::vector<const Zone*> Pointers(const std::vector<std::unique_ptr<Zone>>& zones)
    {
        std::vector<const Zone*> pointers;
        for (const auto& zone : zones)
            pointers.emplace_back(zone.get());
        return pointers;
    }

    porting::AssetLookup ZonesLookup(const std::vector<const Zone*>& zones)
    {
        return [zones](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
        {
            for (const auto* zone : zones)
            {
                const auto* asset = zone->m_pools.GetAsset(type, name);
                if (asset && !asset->IsReference())
                    return asset;
            }
            return nullptr;
        };
    }

    std::vector<unsigned char> ReadAll(ISearchPath& searchPath, const std::string& name)
    {
        auto file = searchPath.Open(name);
        REQUIRE(file.IsOpen());
        return {std::istreambuf_iterator<char>(*file.m_stream), std::istreambuf_iterator<char>()};
    }

    template<typename Material_t> void CheckUnlitBindings(const Material_t& material)
    {
        CAPTURE(material.info.name);
        REQUIRE(material.textureCount == 1);
        CHECK(material.textureTable[0].nameHash == porting::iw3_iw4::COLOR_MAP_HASH);
        CHECK((material.info.gameFlags & porting::iw3_iw4::BAKED_PRIMARY_LIGHT_GAME_FLAG) == 0);
        CHECK(material.info.drawSurf.packed == 0u);
        REQUIRE(material.techniqueSet);
        for (const auto* technique : material.techniqueSet->techniques)
        {
            if (!technique)
                continue;
            for (auto p = 0u; p < technique->passCount; p++)
            {
                CAPTURE(technique->name);
                CHECK(technique->passArray[p].customSamplerFlags == 0);
            }
        }
    }

    template<typename Material_t> void CheckAgainstStock(const Material_t& ported, const Material_t& stock, const unsigned char noMarksFlags)
    {
        CAPTURE(ported.info.name);
        CHECK(TechsetOf(ported) == TechsetOf(stock));
        CheckStates(ported, stock);
        CheckLayout(ported, stock);
        CHECK(ported.info.sortKey == stock.info.sortKey);
        CHECK(ported.cameraRegion == stock.cameraRegion);
        CHECK(ported.stateFlags == stock.stateFlags);
        CHECK((ported.info.gameFlags & ~noMarksFlags) == (stock.info.gameFlags & ~noMarksFlags));
        CheckUnlitBindings(ported);
    }

    template<typename Material_t>
    std::vector<std::pair<std::uint32_t, std::uint32_t>> PassBits(const Material_t& material, const unsigned slot, const unsigned passes)
    {
        const auto entry = reinterpret_cast<const unsigned char*>(material.stateBitsEntry)[slot];
        REQUIRE(entry != 0xff);
        REQUIRE(entry + passes <= material.stateBitsCount);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> bits;
        for (auto p = 0u; p < passes; p++)
            bits.emplace_back(material.stateBitsTable[entry + p].loadBits.raw[0], material.stateBitsTable[entry + p].loadBits.raw[1]);
        return bits;
    }

    std::tuple<unsigned, unsigned, unsigned> BlendOf(const std::uint32_t bits0)
    {
        return {bits0 & 0xfu, (bits0 >> 4) & 0xfu, (bits0 >> 8) & 7u};
    }

    porting::iw3_iw4::LitWorldRequirements Iw4RequirementsOf(const Zone& zone, const std::string& name)
    {
        const auto& material = MaterialIn<IW4::AssetMaterial>(zone, name);
        const auto* family = porting::iw3_iw4::FindIw4LitFamily(material.techniqueSet->name);
        REQUIRE(family);
        CHECK(family->m_geometry == porting::iw3_iw4::LitGeometry::WORLD);
        CHECK(family->m_shading == porting::iw3_iw4::LitShading::UNLIT);
        const auto properties = porting::iw3_iw4::RecoverLit(material, *material.techniqueSet, *family);
        REQUIRE(properties);
        const auto requirements = porting::iw3_iw4::Iw4WorldRequirements(*material.techniqueSet, *properties, material_test::ZoneLookup(zone));
        REQUIRE(requirements);
        CHECK(!requirements->m_primary_lightmap);
        CHECK(!requirements->m_secondary_lightmap);
        CHECK(!requirements->m_reflection_probe);
        CHECK(!requirements->m_baked_primary_light);
        return *requirements;
    }

    porting::iw3_iw4::LitWorldRequirements Iw3RequirementsOf(const Zone& zone, const std::string& name)
    {
        const auto& material = MaterialIn<IW3::AssetMaterial>(zone, name);
        const auto* family = porting::iw3_iw4::FindIw3LitFamily(material.techniqueSet->name);
        REQUIRE(family);
        auto properties = porting::iw3_iw4::RecoverLit(material, *material.techniqueSet, porting::iw3_iw4::FindIw3LitFamilies(material.techniqueSet->name));
        REQUIRE(properties);
        const auto requirements = porting::iw3_iw4::Iw3WorldRequirements(*material.techniqueSet, *properties);
        CHECK(!requirements.m_primary_lightmap);
        CHECK(!requirements.m_secondary_lightmap);
        CHECK(!requirements.m_reflection_probe);
        CHECK(!requirements.m_baked_primary_light);
        return requirements;
    }

    void CheckVertexColorRouting(const Zone& zone, const IW4::MaterialTechniqueSet& techset)
    {
        for (const auto* technique : techset.techniques)
        {
            if (!technique || !porting::iw3_iw4::FindIw4LitFamily(techset.name))
                continue;
            for (auto p = 0u; p < technique->passCount; p++)
            {
                const auto* decl = technique->passArray[p].vertexDecl;
                REQUIRE(decl);
                if (decl->name && decl->name[0] == ',')
                {
                    const auto* resolved = zone.m_pools.GetAsset<IW4::AssetVertexDecl>(decl->name + 1);
                    REQUIRE(resolved);
                    decl = resolved->Asset();
                }
                CAPTURE(technique->name);
                CHECK(std::ranges::any_of(std::span(decl->routing.data, decl->streamCount),
                                          [](const IW4::MaterialStreamRouting& routing)
                                          {
                                              return routing.source == IW4::STREAM_SRC_COLOR;
                                          }));
            }
        }
    }

    std::string
        PortError(Zone& source, const std::vector<const Zone*>& dependencies, const std::vector<const Zone*>& stock, const std::vector<std::string>& names)
    {
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(source, dependencies, resources.get());
        Destination destination(GameId::IW4, "Refused");
        porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(stock));
        for (const auto& name : names)
        {
            CAPTURE(name);
            if (const auto result = porter.Port<IW3::AssetMaterial>(name); !result)
            {
                CHECK(!destination.m_zone->IsValid());
                return result.error();
            }
        }
        return {};
    }

    struct Pair
    {
        std::string m_iw3_zone;
        std::string m_iw4_zone;
        std::string m_name;
        std::string m_iw4_techset;
    };

    const std::vector<Pair> PAIRS{
        {"mp_crossfire",     "mp_checkpoint", "wc/ch_dec_burnt_middle01", "wc_unlit_multiply_lin"       },
        {"mp_countdown",     "af_chase",      "wc/com_craterburn",        "wc_unlit_multiply_lin"       },
        {"launchfacility_b", "cliffhanger",   "wc/ch_dec_text_hangar",    "wc_unlit_add_lin"            },
        {"ac130",            "so_bridge",     "wc/ac_wallcore01",         "wc_unlit_replace_lin_nocast" },
        {"mp_citystreets",   "mp_brecourt",   "wc/hdrportal_darken",      "wc_unlit_distfalloff_replace"},
    };

    TEST_CASE("Stock IW3 unlit world materials port to their IW4 stock counterparts", "[porting][iw3][iw4][material][world][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", pair.m_iw3_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw4_zone}, {pair.m_name}, [](Zone&) {});
            const auto stock = LoadZone("OAT_IW4_PATH", pair.m_iw4_zone);
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, pair.m_name);
            CHECK(TechsetOf(ported) == pair.m_iw4_techset);
            CheckAgainstStock(ported, MaterialIn<IW4::AssetMaterial>(*stock, pair.m_name), porting::iw3_iw4::IW4_NO_MARKS_GAME_FLAGS);
            Iw4RequirementsOf(*loaded, pair.m_name);
            CheckVertexColorRouting(*loaded, *ported.techniqueSet);
        }
    }

    TEST_CASE("Stock IW4 unlit world materials port to their IW3 stock counterparts", "[porting][iw4][iw3][material][world][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", pair.m_iw4_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw3_zone}, {pair.m_name}, [](Zone&) {});
            const auto stock = LoadZone("OAT_IW3_PATH", pair.m_iw3_zone);
            const auto source = LoadZone("OAT_IW4_PATH", pair.m_iw4_zone);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, pair.m_name);
            CheckAgainstStock(ported, MaterialIn<IW3::AssetMaterial>(*stock, pair.m_name), porting::iw3_iw4::NO_MARKS_GAME_FLAG);
            const auto noMarks = (MaterialIn<IW4::AssetMaterial>(*source, pair.m_name).info.gameFlags & porting::iw3_iw4::IW4_NO_MARKS_GAME_FLAGS) != 0;
            CHECK(((ported.info.gameFlags & porting::iw3_iw4::NO_MARKS_GAME_FLAG) != 0) == noMarks);
            const auto requirements = Iw3RequirementsOf(*loaded, pair.m_name);
            CHECK(!requirements.m_fog_types);
        }
    }

    TEST_CASE("Unlit world blend materials port both ways", "[porting][iw3][iw4][material][world][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        {
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                    "OAT_IW3_PATH",
                                                                    "OAT_IW4_PATH",
                                                                    "mp_carentan",
                                                                    {"code_post_gfx_mp", "common_mp", "mp_afghan"},
                                                                    {"wc/ct_sign_neon_wind1"},
                                                                    [](Zone&) {});
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/ct_sign_neon_wind1");
            CHECK(TechsetOf(ported) == "wc_unlit_blend_lin");
            CHECK(ported.info.sortKey == 29);
            CHECK(ported.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
            CHECK(BlendOf(PassBits(ported, IW4::TECHNIQUE_LIT, 1)[0].first) == std::tuple{5u, 6u, 1u});
            CheckUnlitBindings(ported);
            Iw4RequirementsOf(*loaded, "wc/ct_sign_neon_wind1");
        }
        {
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(GameId::IW3,
                                                                    "OAT_IW4_PATH",
                                                                    "OAT_IW3_PATH",
                                                                    "mp_afghan",
                                                                    {"code_post_gfx_mp", "common_mp", "mp_carentan"},
                                                                    {"wc/bg_facades_afghan_mountains"},
                                                                    [](Zone&) {});
            const auto carentan = LoadZone("OAT_IW3_PATH", "mp_carentan");
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, "wc/bg_facades_afghan_mountains");
            CHECK(TechsetOf(ported) == "wc_unlit");
            CHECK(ported.info.sortKey == 43);
            CheckStates(ported, MaterialIn<IW3::AssetMaterial>(*carentan, "wc/ct_sign_neon_wind1"));
            CheckUnlitBindings(ported);
        }
    }

    TEST_CASE("Multiply world materials keep their framebuffer operation and their image data", "[porting][iw3][iw4][material][world][multiply][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string name = "wc/ch_dec_burnt_middle01";
        const auto port = PortStockAssetsWithIwd<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_crossfire", {"code_post_gfx_mp", "common_mp", "mp_checkpoint"}, {name}, [](Zone&) {});
        const auto& ported = MaterialIn<IW4::AssetMaterial>(*port.m_zone, name);

        const auto source = LoadZone("OAT_IW3_PATH", "mp_crossfire");
        const auto& original = MaterialIn<IW3::AssetMaterial>(*source, name);
        for (const auto slot : {IW3::TECHNIQUE_UNLIT, IW3::TECHNIQUE_LIT, IW3::TECHNIQUE_LIT_SUN_SHADOW})
        {
            const auto bits = PassBits(original, slot, 2);
            CHECK(BlendOf(bits[0].first) == std::tuple{BLEND_ZERO, BLEND_SRC_COLOR, 1u});
            CHECK(BlendOf(bits[1].first) == std::tuple{BLEND_ONE, BLEND_ONE, 1u});
        }
        for (const auto slot : {IW4::TECHNIQUE_UNLIT, IW4::TECHNIQUE_LIT, IW4::TECHNIQUE_LIT_DFOG, IW4::TECHNIQUE_LIT_SUN_SHADOW_DFOG})
        {
            CAPTURE(slot);
            REQUIRE(ported.techniqueSet->techniques[slot]);
            CHECK(ported.techniqueSet->techniques[slot]->passCount == 2);
            const auto bits = PassBits(ported, slot, 2);
            CHECK(BlendOf(bits[0].first) == std::tuple{BLEND_ZERO, BLEND_SRC_COLOR, 1u});
            CHECK(BlendOf(bits[1].first) == std::tuple{BLEND_ONE, BLEND_ONE, 1u});
            CHECK((bits[0].first & 0x40000000u) != 0u);
            CHECK((bits[0].second & 0x31u) == 0u);
        }
        CHECK(ported.info.sortKey == 9);
        CHECK(ported.info.gameFlags == 0x00);

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const auto& image = *original.textureTable[0].u.image;
        const auto input = ReadAll(*resources, std::format("images/{}.iwi", image.name));
        const auto output = ReadAll(*port.m_iwd, std::format("images/{}.iwi", image.name));
        REQUIRE(input[3] == 6);
        REQUIRE(output[3] == 8);
        REQUIRE(input[4] == 11);
        const auto width = static_cast<unsigned>(input[6] | input[7] << 8);
        const auto height = static_cast<unsigned>(input[8] | input[9] << 8);
        const auto topMip = (width / 4u) * (height / 4u) * 8u;
        REQUIRE(input.size() >= topMip);
        REQUIRE(output.size() >= topMip);
        CHECK(std::ranges::equal(std::span(input).last(topMip), std::span(output).last(topMip)));

        auto neutral = 0u;
        auto darker = 0u;
        for (auto block = input.size() - topMip; block < input.size(); block += 8)
        {
            const auto color0 = static_cast<unsigned>(input[block] | input[block + 1] << 8);
            const auto color1 = static_cast<unsigned>(input[block + 2] | input[block + 3] << 8);
            const auto indices = static_cast<std::uint32_t>(input[block + 4] | input[block + 5] << 8 | input[block + 6] << 16 | input[block + 7] << 24);
            for (auto texel = 0u; texel < 16u; texel++)
            {
                const auto index = (indices >> (2u * texel)) & 3u;
                if ((index == 0u && color0 == 0xffffu) || (index == 1u && color1 == 0xffffu))
                    neutral++;
                else
                    darker++;
            }
        }
        CHECK(neutral > 0u);
        CHECK(darker > 0u);
    }

    TEST_CASE("Unlit world technique sets that implement another framebuffer operation are refused", "[porting][iw3][iw4][material][world][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto afghan = LoadZone("OAT_IW4_PATH", "mp_afghan");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto lookup = ZonesLookup({afghan.get(), brecourt.get(), commonMp.get(), codePostGfxMp.get()});

        const auto* add = porting::iw3_iw4::FindIw4LitFamily("wc_unlit_add_lin");
        const auto* multiply = porting::iw3_iw4::FindIw4LitFamily("wc_unlit_multiply_lin");
        REQUIRE(add);
        REQUIRE(multiply);
        const auto& blendSet = *afghan->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_unlit_blend_lin")->Asset();
        const auto& addSet = *brecourt->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_unlit_add_lin")->Asset();
        const auto& multiplySet = *brecourt->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_unlit_multiply_lin")->Asset();

        CHECK(!porting::iw3_iw4::CheckLitTechset(addSet, *add, lookup));
        CHECK(!porting::iw3_iw4::CheckLitTechset(multiplySet, *multiply, lookup));

        const auto straight = porting::iw3_iw4::CheckLitTechset(blendSet, *add, lookup);
        REQUIRE(straight);
        CHECK(straight->contains("adds color that isn't scaled by the color map's alpha in pass 0, which the additive blend relies on"));

        const auto onePass = porting::iw3_iw4::CheckLitTechset(addSet, *multiply, lookup);
        REQUIRE(onePass);
        CHECK(onePass->contains("has 1 passes where its family draws 2"));

        const auto overgrown = LoadZone("OAT_IW3_PATH", "mp_overgrown");
        const auto* iw3Multiply = porting::iw3_iw4::FindIw3LitFamily("wc_unlit_multiply");
        const auto* iw3Add = porting::iw3_iw4::FindIw3LitFamilies("wc_unlit_add").front();
        const auto& iw3AddSet = *overgrown->m_pools.GetAsset<IW3::AssetTechniqueSet>("wc_unlit_add")->Asset();
        const auto& iw3MultiplySet = *overgrown->m_pools.GetAsset<IW3::AssetTechniqueSet>("wc_unlit_multiply")->Asset();
        CHECK(!porting::iw3_iw4::CheckLitTechset(iw3AddSet, *iw3Add));
        CHECK(!porting::iw3_iw4::CheckLitTechset(iw3MultiplySet, *iw3Multiply));
        const auto iw3OnePass = porting::iw3_iw4::CheckLitTechset(iw3AddSet, *iw3Multiply);
        REQUIRE(iw3OnePass);
        CHECK(iw3OnePass->contains("has 1 passes where its family draws 2"));

        const auto lit = porting::iw3_iw4::CheckLitTechset(*brecourt->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_l_sm_r0c0")->Asset(), *add, lookup);
        REQUIRE(lit);
        CHECK(lit->contains("which unlit world surfaces don't use"));
    }

    TEST_CASE("Unsupported unlit world configurations and missing destination sets are refused", "[porting][iw3][iw4][material][world][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto carentan = LoadZone("OAT_IW3_PATH", "mp_carentan");
        const auto ac130 = LoadZone("OAT_IW3_PATH", "ac130");
        const auto crossfire = LoadZone("OAT_IW3_PATH", "mp_crossfire");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_carentan"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(carentan.get());
        scopeZones.emplace_back(ac130.get());
        scopeZones.emplace_back(crossfire.get());

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const std::vector<const Zone*> stock{codePostGfxMp.get(), commonMp.get(), brecourt.get()};

        const std::vector<std::tuple<const Zone*, std::string, std::function<void(IW3::Material&)>, std::string>> cases{
            {carentan.get(),
             "wc/ct_sign_todo01",             [](IW3::Material&) {},
             "its render states are not the additive ones of its technique set with back or no culling"                                                                                 },
            {ac130.get(),     "wc/ac_bush01", [](IW3::Material&) {}, "its sort key 58 is not one of the translucent ones"                                                               },
            {crossfire.get(),
             "wc/ch_dec_burnt_middle01",      [](IW3::Material& material)
             {
                 material.info.sortKey = 4;
             },              "its sort key 4 is not one of the translucent ones, multiplicative (32) and blend / additive (43), nor a decal one"},
            {crossfire.get(),
             "wc/ch_dec_burnt_middle01",      [](IW3::Material& material)
             {
                 material.info.gameFlags = 0x02;
             },              "its game flags 0x2 are not 0x0, with or without"                                                                  },
            {ac130.get(),
             "wc/ac_wallcore01",              [](IW3::Material&) {},
             R"(no zone of the destination stock contains IW4 techniqueset "wc_unlit_replace_lin_nocast")"                                                                              },
        };
        for (const auto& [zone, name, modify, error] : cases)
        {
            CAPTURE(name, error);
            auto source = CreateSourceZone(GameId::IW3, "UnlitRefusals");
            modify(*CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *zone, name, name));
            const auto reason = PortError(*source, scopeZones, stock, {name});
            CAPTURE(reason);
            CHECK(reason.contains(error));
        }
    }

    TEST_CASE("The destination stock decides the fog configuration of unlit IW4 world technique sets",
              "[porting][iw3][iw4][material][world][unlit][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<std::tuple<std::string, unsigned char, unsigned>> multiply{
            {"mp_rust",     1, 1u << 1u                             },
            {"mp_boneyard", 2, 1u << 2u                             },
            {"mp_brecourt", 3, porting::iw3_iw4::ALL_WORLD_FOG_TYPES},
        };
        for (const auto& [zone, fogTypes, accepted] : multiply)
        {
            CAPTURE(zone);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                    "OAT_IW3_PATH",
                                                                    "OAT_IW4_PATH",
                                                                    "mp_crossfire",
                                                                    {"code_post_gfx_mp", "common_mp", zone},
                                                                    {"wc/ch_dec_burnt_middle01"},
                                                                    [](Zone&) {});
            const auto requirements = Iw4RequirementsOf(*loaded, "wc/ch_dec_burnt_middle01");
            CHECK(requirements.m_fog_types == fogTypes);
            CHECK(requirements.m_accepted_fog_types == accepted);
        }

        for (const auto* zone : {"mp_boneyard", "mp_brecourt", "mp_underpass"})
        {
            CAPTURE(zone);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                    "OAT_IW3_PATH",
                                                                    "OAT_IW4_PATH",
                                                                    "launchfacility_b",
                                                                    {"code_post_gfx_mp", "common_mp", zone},
                                                                    {"wc/ch_dec_text_hangar"},
                                                                    [](Zone&) {});
            const auto requirements = Iw4RequirementsOf(*loaded, "wc/ch_dec_text_hangar");
            CHECK(requirements.m_fog_types == 1);
            CHECK(requirements.m_accepted_fog_types == porting::iw3_iw4::ALL_WORLD_FOG_TYPES);
        }
    }

    TEST_CASE("Technique sets that suit every world don't conflict with another material's fog requirement",
              "[porting][iw3][iw4][material][world][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto carentan = LoadZone("OAT_IW3_PATH", "mp_carentan");
        const auto bloc = LoadZone("OAT_IW3_PATH", "mp_bloc");
        const auto launchfacility = LoadZone("OAT_IW3_PATH", "launchfacility_b");
        const auto crossfire = LoadZone("OAT_IW3_PATH", "mp_crossfire");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_bloc"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto source = CreateSourceZone(GameId::IW3, "UniversalFog");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *carentan, "mc/mtl_fishmarket_lobster", "mc/lobster_nocast")->info.gameFlags = 0x10;
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *launchfacility, "wc/ch_dec_text_hangar", "wc/ch_dec_text_hangar");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *crossfire, "wc/me_signs_03", "wc/me_signs_03");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *crossfire, "wc/ch_dec_burnt_middle01", "wc/ch_dec_burnt_middle01");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *bloc, "wc/me_plaster_01", "wc/me_plaster_01");
        auto scopeZones = Pointers(dependencies);
        for (const auto* zone : {bloc.get(), carentan.get(), launchfacility.get(), crossfire.get()})
            scopeZones.emplace_back(zone);

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto rust = LoadZone("OAT_IW4_PATH", "mp_rust");
        const auto boneyard = LoadZone("OAT_IW4_PATH", "mp_boneyard");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, scopeZones, resources.get());
        {
            Destination destination(GameId::IW4, "Universal");
            porting::AssetPorter porter(
                scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), rust.get(), boneyard.get()}));
            for (const auto* name : {"mc/lobster_nocast", "wc/ch_dec_text_hangar", "wc/me_signs_03"})
            {
                CAPTURE(name);
                const auto result = porter.Port<IW3::AssetMaterial>(name);
                CHECK(result.has_value());
                if (!result)
                    UNSCOPED_INFO(result.error());
            }
            const auto refused = porter.Port<IW3::AssetMaterial>("wc/me_plaster_01");
            REQUIRE(!refused);
            CHECK(refused.error().contains(
                R"(its technique set "wc_l_sm_r0c0d0n0s0" suits worlds of fog types 2, but "mc/lobster_nocast" already restricts the zone to worlds of fog types 1)"));
            CHECK(!destination.m_zone->IsValid());
        }
        {
            Destination destination(GameId::IW4, "Ambiguous");
            porting::AssetPorter porter(
                scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), rust.get(), boneyard.get()}));
            const auto refused = porter.Port<IW3::AssetMaterial>("wc/ch_dec_burnt_middle01");
            REQUIRE(!refused);
            CHECK(refused.error().contains(
                R"(the destination stock holds technique sets "wc_unlit_multiply_lin" built for different world fog types (fog types 1 in zone "mp_rust", fog types 2 in zone "mp_boneyard"), and no world suits all of them)"));
        }
        {
            Destination destination(GameId::IW4, "Narrowed");
            porting::AssetPorter porter(
                scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), brecourt.get(), rust.get()}));
            for (const auto* name : {"wc/ch_dec_burnt_middle01", "wc/me_signs_03", "wc/ch_dec_text_hangar", "mc/lobster_nocast"})
            {
                CAPTURE(name);
                const auto result = porter.Port<IW3::AssetMaterial>(name);
                CHECK(result.has_value());
                if (!result)
                    UNSCOPED_INFO(result.error());
            }
            CHECK(destination.m_zone->IsValid());
        }
    }
} // namespace
