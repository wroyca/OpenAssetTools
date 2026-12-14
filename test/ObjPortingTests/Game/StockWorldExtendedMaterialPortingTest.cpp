#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/Material/PixelShaderOutput.h"
#include "Game/IW3IW4/Material/TechsetDigest.h"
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
#include <memory>
#include <optional>
#include <span>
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
    const std::vector<std::string> CROSSFIRE_VALUE_PAIRS{"wc/me_signs_03", "wc/me_signs_01", "wc/me_decal_sign2", "wc/me_wallvent_01", "wc/me_decal_cracks_01"};
    const std::vector<std::string> CROSSFIRE_LAYOUT_PAIRS{"wc/me_concrete_riverwall_paint", "wc/me_railing_plaster"};

    std::vector<std::string> CrossfireNames()
    {
        auto names = CROSSFIRE_VALUE_PAIRS;
        names.insert(names.end(), CROSSFIRE_LAYOUT_PAIRS.begin(), CROSSFIRE_LAYOUT_PAIRS.end());
        return names;
    }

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

    template<typename Material_t> void CheckRendererLightmaps(const Material_t& material)
    {
        CAPTURE(material.info.name);
        for (auto i = 0u; i < material.textureCount; i++)
        {
            CHECK(material.textureTable[i].semantic != 0);
            REQUIRE(material.textureTable[i].u.image);
            CHECK(!std::string_view(material.textureTable[i].u.image->name).contains("lightmap"));
            CHECK(!std::string_view(material.textureTable[i].u.image->name).contains("reflection_probe"));
        }
    }

    template<typename Material_t> void CheckAgainstStock(const Material_t& ported, const Material_t& stock, const unsigned char noMarksFlags, const bool values)
    {
        CAPTURE(ported.info.name);
        CheckStates(ported, stock);
        CheckLayout(ported, stock);
        CHECK(ported.info.sortKey == stock.info.sortKey);
        CHECK(ported.info.surfaceTypeBits == stock.info.surfaceTypeBits);
        CHECK((ported.info.gameFlags & ~noMarksFlags) == (stock.info.gameFlags & ~noMarksFlags));
        CHECK(ported.info.drawSurf.packed == 0u);
        CheckRendererLightmaps(ported);
        if (!values)
            return;
        for (auto i = 0u; i < ported.constantCount; i++)
        {
            CHECK(ported.constantTable[i].literal.x == stock.constantTable[i].literal.x);
            CHECK(ported.constantTable[i].literal.y == stock.constantTable[i].literal.y);
            CHECK(ported.constantTable[i].literal.z == stock.constantTable[i].literal.z);
            CHECK(ported.constantTable[i].literal.w == stock.constantTable[i].literal.w);
        }
    }

    porting::iw3_iw4::LitWorldRequirements Iw4RequirementsOf(const Zone& zone, const std::string& name)
    {
        const auto& material = MaterialIn<IW4::AssetMaterial>(zone, name);
        const auto* family = porting::iw3_iw4::FindIw4LitFamily(material.techniqueSet->name);
        REQUIRE(family);
        CHECK(family->m_geometry == porting::iw3_iw4::LitGeometry::WORLD);
        const auto properties = porting::iw3_iw4::RecoverLit(material, *material.techniqueSet, *family);
        REQUIRE(properties);
        const auto requirements = porting::iw3_iw4::Iw4WorldRequirements(*material.techniqueSet, *properties, material_test::ZoneLookup(zone));
        REQUIRE(requirements);
        CHECK(requirements->m_primary_lightmap);
        CHECK(requirements->m_secondary_lightmap);
        CHECK(requirements->m_reflection_probe == family->m_specular);
        CHECK(requirements->m_baked_primary_light);
        return *requirements;
    }

    template<typename MaterialAsset_t, typename ImageAsset_t, typename TextureDef_t>
    void SwapColorMap(Zone& zone, const std::string& materialName, const std::string& imageName)
    {
        auto* info = zone.m_pools.GetAsset<MaterialAsset_t>(materialName);
        REQUIRE(info);
        auto& material = *info->Asset();
        const auto* image = zone.m_pools.GetAsset<ImageAsset_t>(imageName);
        REQUIRE(image);
        auto* textures = zone.Memory().Alloc<TextureDef_t>(material.textureCount);
        std::memcpy(textures, material.textureTable, sizeof(*textures) * material.textureCount);
        auto swapped = false;
        for (auto i = 0u; i < material.textureCount; i++)
        {
            if (textures[i].nameHash == porting::iw3_iw4::COLOR_MAP_HASH)
            {
                textures[i].u.image = const_cast<std::remove_cvref_t<decltype(*image->Asset())>*>(image->Asset());
                swapped = true;
            }
        }
        REQUIRE(swapped);
        material.textureTable = textures;
        info->m_dependencies.emplace_back(const_cast<XAssetInfoGeneric*>(static_cast<const XAssetInfoGeneric*>(image)));
    }

    void SwapIw3ColorMap(Zone& zone, const std::string& materialName, const std::string& imageName)
    {
        SwapColorMap<IW3::AssetMaterial, IW3::AssetImage, IW3::MaterialTextureDef>(zone, materialName, imageName);
    }

    std::string PortError(Zone& source,
                          const std::vector<const Zone*>& dependencies,
                          const char* resourceVariable,
                          const GameId destinationGame,
                          const std::vector<const Zone*>& stock,
                          const std::vector<std::string>& names)
    {
        const auto resources = LoadResources(std::filesystem::path(std::getenv(resourceVariable)) / "main");
        const porting::SourceScope scope(source, dependencies, resources.get());
        Destination destination(destinationGame, "Refused");
        porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(stock));
        for (const auto& name : names)
        {
            CAPTURE(name);
            std::optional<std::string> error;
            if (destinationGame == GameId::IW4)
            {
                if (const auto result = porter.Port<IW3::AssetMaterial>(name); !result)
                    error = result.error();
            }
            else if (const auto result = porter.Port<IW4::AssetMaterial>(name); !result)
                error = result.error();
            if (error)
            {
                CHECK(!destination.m_zone->IsValid());
                return *error;
            }
        }
        return {};
    }

    TEST_CASE("Stock IW3 alpha-tested, translucent and detail world materials port to their IW4 stock counterparts",
              "[porting][iw3][iw4][material][world][extended][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_crossfire", {"code_post_gfx_mp", "common_mp", "mp_checkpoint"}, CrossfireNames(), [](Zone&) {});
        const auto checkpoint = LoadZone("OAT_IW4_PATH", "mp_checkpoint");
        for (const auto& name : CrossfireNames())
        {
            const auto values = std::ranges::find(CROSSFIRE_VALUE_PAIRS, name) != CROSSFIRE_VALUE_PAIRS.end();
            CheckAgainstStock(MaterialIn<IW4::AssetMaterial>(*loaded, name), MaterialIn<IW4::AssetMaterial>(*checkpoint, name), 0x01, values);
            const auto requirements = Iw4RequirementsOf(*loaded, name);
            CHECK(requirements.m_accepted_fog_types != 0u);
        }

        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*loaded, "wc/me_signs_03")) == "wc_l_sm_b0c0");
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*loaded, "wc/me_railing_plaster")) == "wc_l_sm_t0c0n0s0");
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*loaded, "wc/me_decal_cracks_01")) == "wc_l_sm_b0c0d0n0");
        CHECK(MaterialIn<IW4::AssetMaterial>(*loaded, "wc/me_railing_plaster").info.gameFlags == 0x96);
    }

    TEST_CASE("Stock IW4 alpha-tested, translucent and detail world materials port to their IW3 stock counterparts",
              "[porting][iw4][iw3][material][world][extended][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW4::AssetMaterial>(
            GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "mp_checkpoint", {"code_post_gfx_mp", "common_mp", "mp_crossfire"}, CrossfireNames(), [](Zone&) {});
        const auto crossfire = LoadZone("OAT_IW3_PATH", "mp_crossfire");
        const auto checkpoint = LoadZone("OAT_IW4_PATH", "mp_checkpoint");
        for (const auto& name : CrossfireNames())
        {
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, name);
            const auto values = std::ranges::find(CROSSFIRE_VALUE_PAIRS, name) != CROSSFIRE_VALUE_PAIRS.end();
            CheckAgainstStock(ported, MaterialIn<IW3::AssetMaterial>(*crossfire, name), porting::iw3_iw4::NO_MARKS_GAME_FLAG, values);
            const auto noMarks = (MaterialIn<IW4::AssetMaterial>(*checkpoint, name).info.gameFlags & porting::iw3_iw4::IW4_NO_MARKS_GAME_FLAGS) != 0;
            CHECK(((ported.info.gameFlags & porting::iw3_iw4::NO_MARKS_GAME_FLAG) != 0) == noMarks);

            const auto* family = porting::iw3_iw4::FindIw3LitFamily(ported.techniqueSet->name);
            REQUIRE(family);
            const auto properties = porting::iw3_iw4::RecoverLit(ported, *ported.techniqueSet, *family);
            REQUIRE(properties);
            CHECK(properties->m_family->m_geometry == porting::iw3_iw4::LitGeometry::WORLD);
            const auto requirements = porting::iw3_iw4::Iw3WorldRequirements(*ported.techniqueSet, *properties);
            CHECK(requirements.m_secondary_lightmap);
            CHECK(requirements.m_baked_primary_light);
            CHECK(!requirements.m_fog_types);
        }
    }

    TEST_CASE("Stock opaque detail-mapped world materials port both ways", "[porting][iw3][iw4][material][world][detail][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string name = "wc/me_plaster_01";
        {
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_bloc", {"code_post_gfx_mp", "common_mp", "mp_checkpoint"}, {name}, [](Zone&) {});
            const auto checkpoint = LoadZone("OAT_IW4_PATH", "mp_checkpoint");
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, name);
            CheckAgainstStock(ported, MaterialIn<IW4::AssetMaterial>(*checkpoint, name), 0, false);
            CHECK(TechsetOf(ported) == "wc_l_sm_r0c0d0n0s0");
            CHECK(ported.textureTable[3].nameHash == porting::iw3_iw4::DETAIL_MAP_HASH);
            CHECK(ported.textureTable[3].semantic == porting::iw3_iw4::IW4_DETAIL_MAP_SEMANTIC);
            CHECK(ported.constantTable[0].nameHash == porting::iw3_iw4::DETAIL_SCALE_HASH);
            Iw4RequirementsOf(*loaded, name);
        }
        {
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "mp_checkpoint", {"code_post_gfx_mp", "common_mp", "mp_bloc"}, {name}, [](Zone&) {});
            const auto bloc = LoadZone("OAT_IW3_PATH", "mp_bloc");
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, name);
            CheckAgainstStock(ported, MaterialIn<IW3::AssetMaterial>(*bloc, name), 0, false);
            CHECK(ported.textureTable[3].semantic == porting::iw3_iw4::IW3_DETAIL_MAP_SEMANTIC);
        }
    }

    TEST_CASE("World detail maps don't need an opaque color map where model ones do", "[porting][iw3][iw4][material][world][detail][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string translucent = "me_chainlink_fence_color#0";
        const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                "OAT_IW3_PATH",
                                                                "OAT_IW4_PATH",
                                                                "mp_bloc",
                                                                {"code_post_gfx_mp", "common_mp", "mp_checkpoint"},
                                                                {"wc/me_plaster_01"},
                                                                [&translucent](Zone& zone)
                                                                {
                                                                    SwapIw3ColorMap(zone, "wc/me_plaster_01", translucent);
                                                                });
        const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/me_plaster_01");
        CHECK(TechsetOf(ported) == "wc_l_sm_r0c0d0n0s0");
        CHECK(std::string_view(ported.textureTable[2].u.image->name) == translucent);

        auto bloc = LoadZone("OAT_IW3_PATH", "mp_bloc");
        SwapIw3ColorMap(*bloc, "mc/mtl_copperpan_metalpots", translucent);
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& name : DependencyZones("mp_bloc"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", name));
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto error =
            PortError(*bloc, Pointers(dependencies), "OAT_IW3_PATH", GameId::IW4, {codePostGfxMp.get(), commonMp.get()}, {"mc/mtl_copperpan_metalpots"});
        CAPTURE(error);
        CHECK(error.contains(std::format(R"(its color map "{}" is not opaque, and IW4 masks the detail map by that alpha, which IW3 ignores)", translucent)));
    }

    TEST_CASE("Alpha-tested world materials port with compressed and uncompressed color maps", "[porting][iw3][iw4][material][world][alphatest][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4,
            "OAT_IW3_PATH",
            "OAT_IW4_PATH",
            "mp_crossfire",
            {"code_post_gfx_mp", "common_mp", "mp_checkpoint"},
            {"wc/me_railing_plaster", "wc/me_railing_plaster_uncompressed"},
            [](Zone& zone)
            {
                CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, zone, "wc/me_railing_plaster", "wc/me_railing_plaster_uncompressed");
                SwapIw3ColorMap(zone, "wc/me_railing_plaster_uncompressed", "specialty_armorvest_256");
            });
        const auto checkpoint = LoadZone("OAT_IW4_PATH", "mp_checkpoint");
        const auto& stock = MaterialIn<IW4::AssetMaterial>(*checkpoint, "wc/me_railing_plaster");
        for (const auto* name : {"wc/me_railing_plaster", "wc/me_railing_plaster_uncompressed"})
        {
            CAPTURE(name);
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, name);
            CheckStates(ported, stock);

            const auto states = BitsOf(ported);
            const auto bits = [&ported, &states](const unsigned slot)
            {
                const auto entry = reinterpret_cast<const unsigned char*>(ported.stateBitsEntry)[slot];
                REQUIRE(entry != 0xff);
                return states[entry];
            };
            CHECK((bits(IW4::TECHNIQUE_DEPTH_PREPASS).first & 0x3800u) == 0x3000u);
            CHECK((bits(IW4::TECHNIQUE_BUILD_SHADOWMAP_DEPTH).first & 0x3800u) == 0x3000u);
            CHECK((bits(IW4::TECHNIQUE_BUILD_SHADOWMAP_COLOR).first & 0x3800u) == 0x3000u);
            CHECK((bits(IW4::TECHNIQUE_LIT).first & 0x3800u) == 0x3000u);
            CHECK((bits(IW4::TECHNIQUE_BUILD_SHADOWMAP_DEPTH).first & 0xc000u) == 0x4000u);
            CHECK((bits(IW4::TECHNIQUE_BUILD_FLOAT_Z).first & 0x3800u) == 0x0800u);
            CHECK((ported.info.gameFlags & 0xc0u) == 0x80u);
        }
        CHECK(std::string_view(MaterialIn<IW4::AssetMaterial>(*loaded, "wc/me_railing_plaster_uncompressed").textureTable[2].u.image->name)
              == "specialty_armorvest_256");
    }

    TEST_CASE("The shadow flags of a world material select the casting or non-casting IW4 technique set",
              "[porting][iw3][iw4][material][world][nocast][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4,
            "OAT_IW3_PATH",
            "OAT_IW4_PATH",
            "mp_vacant",
            {"code_post_gfx_mp", "common_mp", "mp_underpass"},
            {"wc/kitchen_cabinet_counter", "wc/kitchen_cabinet_counter_nocast"},
            [](Zone& zone)
            {
                CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, zone, "wc/kitchen_cabinet_counter", "wc/kitchen_cabinet_counter_nocast")
                    ->info.gameFlags = 0x12;
            });
        const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");

        const auto& casting = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/kitchen_cabinet_counter");
        CHECK(TechsetOf(casting) == "wc_l_sm_r0c0n0s0");
        CHECK(casting.info.gameFlags == 0x52);

        const auto& nocast = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/kitchen_cabinet_counter_nocast");
        CHECK(TechsetOf(nocast) == "wc_l_sm_r0c0n0s0_nocast");
        CHECK(nocast.info.gameFlags == 0x12);
        CHECK(!nocast.techniqueSet->techniques[IW4::TECHNIQUE_BUILD_SHADOWMAP_DEPTH]);
        CHECK(!nocast.techniqueSet->techniques[IW4::TECHNIQUE_BUILD_SHADOWMAP_COLOR]);
        CheckStates(nocast, MaterialIn<IW4::AssetMaterial>(*underpass, "wc/glass_fatory_window01"));
        const auto requirements = Iw4RequirementsOf(*loaded, "wc/kitchen_cabinet_counter_nocast");
        CHECK(requirements.m_baked_primary_light);

        const auto reverse = PortStockAssets<IW4::AssetMaterial>(GameId::IW3,
                                                                 "OAT_IW4_PATH",
                                                                 "OAT_IW3_PATH",
                                                                 "mp_underpass",
                                                                 {"code_post_gfx_mp", "common_mp", "mp_vacant"},
                                                                 {"wc/glass_fatory_window01", "wc/credits_black"},
                                                                 [](Zone&) {});
        const auto vacant = LoadZone("OAT_IW3_PATH", "mp_vacant");
        for (const auto& [name, techset] : std::vector<std::pair<std::string, std::string>>{
                 {"wc/glass_fatory_window01", "wc_l_sm_r0c0n0s0"},
                 {"wc/credits_black",         "wc_l_sm_r0c0"    }
        })
        {
            CAPTURE(name);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*reverse, name);
            CHECK(TechsetOf(ported) == techset);
            CHECK(ported.info.gameFlags == 0x12);
            CHECK(ported.info.sortKey == 4);
            CHECK((ported.stateFlags & 0xc0u) == 0u);
            CHECK(ported.techniqueSet->techniques[IW3::TECHNIQUE_BUILD_SHADOWMAP_DEPTH]);
        }
        CHECK(BitsOf(MaterialIn<IW3::AssetMaterial>(*reverse, "wc/glass_fatory_window01"))
              == BitsOf(MaterialIn<IW3::AssetMaterial>(*vacant, "wc/kitchen_cabinet_counter")));
    }

    TEST_CASE("Stock world decals port both ways with their sorts and polygon offsets", "[porting][iw3][iw4][material][world][decal][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<std::string> impacts{"wc/gfx_impact_concrete01", "wc/gfx_impact_metal01", "wc/gfx_impact_black01"};
        {
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "common_mp", {"code_post_gfx_mp", "common_mp"}, impacts, [](Zone&) {});
            const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
            for (const auto& name : impacts)
            {
                const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, name);
                CheckAgainstStock(ported, MaterialIn<IW4::AssetMaterial>(*commonMp, name), 0x01, false);
                CHECK(ported.info.sortKey == 13);
                CHECK(ported.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
                const auto bits = BitsOf(ported);
                CHECK(std::ranges::any_of(bits,
                                          [](const auto& pair)
                                          {
                                              return (pair.second & 0x30u) == 0x20u;
                                          }));
            }
        }
        {
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "common_mp", {"code_post_gfx_mp", "common_mp"}, impacts, [](Zone&) {});
            const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
            for (const auto& name : impacts)
            {
                const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, name);
                CheckAgainstStock(ported, MaterialIn<IW3::AssetMaterial>(*commonMp, name), porting::iw3_iw4::NO_MARKS_GAME_FLAG, false);
                CHECK(ported.info.sortKey == 24);
                CHECK(ported.cameraRegion == IW3::CAMERA_REGION_DECAL);
            }
        }
        {
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(GameId::IW3,
                                                                    "OAT_IW4_PATH",
                                                                    "OAT_IW3_PATH",
                                                                    "mp_underpass",
                                                                    {"code_post_gfx_mp", "common_mp", "mp_vacant"},
                                                                    {"wc/sign_no_loitering"},
                                                                    [](Zone&) {});
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, "wc/sign_no_loitering");
            CHECK(TechsetOf(ported) == "wc_l_sm_r0c0n0s0");
            CHECK(ported.info.sortKey == 12);
            CHECK(ported.info.gameFlags == 0x56);
            CHECK(ported.cameraRegion == IW3::CAMERA_REGION_LIT);
        }
        {
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                    "OAT_IW3_PATH",
                                                                    "OAT_IW4_PATH",
                                                                    "mp_bloc",
                                                                    {"code_post_gfx_mp", "common_mp", "mp_checkpoint"},
                                                                    {"wc/com_light_switch_socket_01"},
                                                                    [](Zone&) {});
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/com_light_switch_socket_01");
            CHECK(TechsetOf(ported) == "wc_l_sm_t0c0n0s0");
            CHECK(ported.info.sortKey == 9);
            CHECK(ported.info.gameFlags == 0x92);
            CHECK(ported.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
        }
    }

    TEST_CASE("The destination stock decides the fog configuration of extended IW4 world technique sets",
              "[porting][iw3][iw4][material][world][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<std::tuple<std::string, unsigned char, unsigned>> cases{
            {"mp_rust",      1, 1u << 1u                             },
            {"mp_boneyard",  2, 1u << 2u                             },
            {"mp_underpass", 3, porting::iw3_iw4::ALL_WORLD_FOG_TYPES},
        };
        for (const auto& [zone, fogTypes, accepted] : cases)
        {
            CAPTURE(zone);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                    "OAT_IW3_PATH",
                                                                    "OAT_IW4_PATH",
                                                                    "mp_crossfire",
                                                                    {"code_post_gfx_mp", "common_mp", zone},
                                                                    {"wc/me_railing_plaster", "wc/me_signs_03"},
                                                                    [](Zone&) {});
            const auto alphaTested = Iw4RequirementsOf(*loaded, "wc/me_railing_plaster");
            CHECK(alphaTested.m_fog_types == fogTypes);
            CHECK(alphaTested.m_accepted_fog_types == accepted);
            const auto translucent = Iw4RequirementsOf(*loaded, "wc/me_signs_03");
            CHECK(translucent.m_fog_types == 3);
            CHECK(translucent.m_accepted_fog_types == porting::iw3_iw4::ALL_WORLD_FOG_TYPES);
        }
    }

    TEST_CASE("The third IW4 fog configuration holds the techniques of the other two", "[porting][iw4][material][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        std::vector<std::unique_ptr<Zone>> maps;
        for (const auto* name : {"mp_rust", "mp_boneyard", "mp_underpass"})
            maps.emplace_back(LoadZone("OAT_IW4_PATH", name));

        auto checked = 0u;
        for (const auto* name : {"wc_l_sm_r0c0n0s0",
                                 "wc_l_sm_r0c0s0",
                                 "wc_l_sm_r0c0n0",
                                 "wc_l_sm_r0c0",
                                 "wc_l_sm_t0c0n0s0",
                                 "wc_l_sm_t0c0s0",
                                 "wc_l_sm_t0c0n0",
                                 "wc_l_sm_t0c0",
                                 "mc_l_sm_t0c0n0s0",
                                 "mc_ambient_t0c0",
                                 "mc_ambient_t0c0_nocast",
                                 "mc_unlit_replace_lin_nocast"})
        {
            CAPTURE(name);
            std::vector<const IW4::MaterialTechniqueSet*> forms(4, nullptr);
            std::vector<porting::AssetLookup> lookups(4);
            for (const auto& map : maps)
            {
                const auto* asset = map->m_pools.GetAsset<IW4::AssetTechniqueSet>(name);
                REQUIRE(asset);
                REQUIRE(!asset->IsReference());
                const auto lookup = ZonesLookup({map.get(), commonMp.get(), codePostGfxMp.get()});
                const auto fogTypes = porting::iw3_iw4::Iw4FogTypes(*asset->Asset(), lookup);
                REQUIRE(fogTypes);
                forms[*fogTypes] = asset->Asset();
                lookups[*fogTypes] = lookup;
            }
            REQUIRE(forms[1]);
            REQUIRE(forms[2]);
            REQUIRE(forms[3]);

            const auto digest = [&forms, &lookups](const unsigned form, const unsigned slot)
            {
                const auto* technique = forms[form]->techniques[slot];
                REQUIRE(technique);
                const auto value = porting::iw3_iw4::TechniqueDigest(*technique, lookups[form]);
                REQUIRE(value);
                return *value;
            };
            for (unsigned slot = IW4::TECHNIQUE_EMISSIVE; slot < IW4::TECHNIQUE_LIT_END; slot += 2)
            {
                if (!forms[3]->techniques[slot])
                    continue;
                CAPTURE(slot);
                CHECK(digest(3, slot) == digest(1, slot));
                CHECK(digest(1, slot + 1) == digest(1, slot));
                CHECK(digest(3, slot + 1) == digest(2, slot + 1));
                CHECK(digest(2, slot) == digest(2, slot + 1));
                checked++;
            }
        }
        CHECK(checked > 100u);
    }

    TEST_CASE("Destination stocks with model technique sets that suit no common world are refused", "[porting][iw3][iw4][material][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string name = "mc/mtl_ghillie";
        for (const auto& stock : std::vector<std::vector<std::string>>{
                 {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                 {"code_post_gfx_mp", "common_mp", "mp_brecourt", "mp_underpass"},
                 {"code_post_gfx_mp", "common_mp", "mp_brecourt", "mp_rust"},
        })
        {
            CAPTURE(stock);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_bloc", stock, {name}, [](Zone&) {});
            CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*loaded, name)) == "mc_l_sm_t0c0n0s0");
        }

        auto bloc = LoadZone("OAT_IW3_PATH", "mp_bloc");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_bloc"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto rust = LoadZone("OAT_IW4_PATH", "mp_rust");
        const auto boneyard = LoadZone("OAT_IW4_PATH", "mp_boneyard");
        const auto error = PortError(*bloc,
                                     Pointers(dependencies),
                                     "OAT_IW3_PATH",
                                     GameId::IW4,
                                     {codePostGfxMp.get(), commonMp.get(), brecourt.get(), rust.get(), boneyard.get()},
                                     {name});
        CAPTURE(error);
        CHECK(error.contains(
            R"(the destination stock holds technique sets "mc_l_sm_t0c0n0s0" built for different world fog types (fog types 3 in zone "mp_brecourt", fog types 1 in zone "mp_rust", fog types 2 in zone "mp_boneyard"), and no world suits all of them, so the one the zone would use is ambiguous)"));
    }

    TEST_CASE("Materials of one destination zone must suit worlds of the same fog configuration", "[porting][iw3][iw4][material][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto bloc = LoadZone("OAT_IW3_PATH", "mp_bloc");
        const auto carentan = LoadZone("OAT_IW3_PATH", "mp_carentan");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_bloc"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto source = CreateSourceZone(GameId::IW3, "FogConfigurations");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *carentan, "mc/mtl_fishmarket_lobster", "mc/lobster_nocast")->info.gameFlags = 0x10;
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *bloc, "wc/me_plaster_01", "wc/me_plaster_01");

        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(bloc.get());
        scopeZones.emplace_back(carentan.get());
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto rust = LoadZone("OAT_IW4_PATH", "mp_rust");
        const auto boneyard = LoadZone("OAT_IW4_PATH", "mp_boneyard");
        const std::vector<const Zone*> stock{codePostGfxMp.get(), commonMp.get(), rust.get(), boneyard.get()};

        for (const auto& name : {std::string("mc/lobster_nocast"), std::string("wc/me_plaster_01")})
            CHECK(PortError(*source, scopeZones, "OAT_IW3_PATH", GameId::IW4, stock, {name}).empty());

        const auto error = PortError(*source, scopeZones, "OAT_IW3_PATH", GameId::IW4, stock, {"mc/lobster_nocast", "wc/me_plaster_01"});
        CAPTURE(error);
        CHECK(error.contains(
            R"(its technique set "wc_l_sm_r0c0d0n0s0" suits worlds of fog types 2, but "mc/lobster_nocast" already restricts the zone to worlds of fog types 1)"));
    }
} // namespace

namespace
{
    template<typename Technique_t>
    std::vector<porting::iw3_iw4::SamplerChannelOutput> ColorAlphaOutputs(const Technique_t& technique, const porting::AssetLookup& lookup)
    {
        std::vector<porting::iw3_iw4::SamplerChannelOutput> outputs;
        for (auto p = 0u; p < technique.passCount; p++)
        {
            const auto& pass = technique.passArray[p];
            std::optional<unsigned> sampler;
            const auto argCount = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
            for (auto a = 0u; a < argCount; a++)
            {
                if (pass.args[a].type == 2 && pass.args[a].u.nameHash == porting::iw3_iw4::COLOR_MAP_HASH)
                    sampler = pass.args[a].dest;
            }
            if (!sampler)
                continue;

            const auto* shader = pass.pixelShader;
            if (shader && shader->name && shader->name[0] == ',')
            {
                using Shader_t = std::remove_cvref_t<decltype(*shader)>;
                const auto* resolved =
                    lookup(std::is_same_v<Shader_t, IW4::MaterialPixelShader> ? static_cast<asset_type_t>(IW4::ASSET_TYPE_PIXELSHADER) : 0, shader->name + 1);
                REQUIRE(resolved);
                shader = static_cast<const Shader_t*>(resolved->m_ptr);
            }
            REQUIRE(shader);
            const std::span program(reinterpret_cast<const std::uint32_t*>(shader->prog.loadDef.program), shader->prog.loadDef.programSize);
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, *sampler, 3);
            CAPTURE(technique.name);
            REQUIRE(output);
            outputs.emplace_back(*output);
        }
        return outputs;
    }

    template<typename TechsetAsset_t> unsigned CheckDetailColorAlpha(const Zone& zone, const porting::AssetLookup& lookup, const bool masked)
    {
        auto passes = 0u;
        for (const auto* name : {"wc_l_sm_r0c0d0n0s0", "wc_l_sm_r0c0d0s0", "wc_l_sm_r0c0d0n0", "wc_l_sm_r0c0d0", "mc_l_sm_r0c0d0n0s0"})
        {
            const auto* asset = zone.m_pools.GetAsset<TechsetAsset_t>(name);
            if (!asset || asset->IsReference())
                continue;
            const auto model = std::string_view(name).starts_with("mc_");
            CAPTURE(name);
            auto anyColor = false;
            for (const auto* technique : asset->Asset()->techniques)
            {
                if (!technique)
                    continue;
                for (const auto& output : ColorAlphaOutputs(*technique, lookup))
                {
                    anyColor |= output.m_color;
                    if (!model)
                    {
                        CAPTURE(technique->name);
                        CHECK(!output.m_color);
                        CHECK(!output.m_kill);
                        passes++;
                    }
                }
            }
            if (model)
                CHECK(anyColor == masked);
        }
        return passes;
    }

    TEST_CASE("No pass of a world detail technique set colors by the color map's alpha", "[porting][iw3][iw4][material][world][detail][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        {
            const auto showdown = LoadZone("OAT_IW3_PATH", "mp_showdown");
            const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
            CHECK(CheckDetailColorAlpha<IW3::AssetTechniqueSet>(*showdown, ZonesLookup({showdown.get(), commonMp.get()}), false) > 20u);
            CheckDetailColorAlpha<IW3::AssetTechniqueSet>(*commonMp, ZonesLookup({commonMp.get()}), false);
        }

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        for (const auto* map : {"mp_rust", "mp_boneyard", "mp_brecourt"})
        {
            CAPTURE(map);
            const auto zone = LoadZone("OAT_IW4_PATH", map);
            const auto passes = CheckDetailColorAlpha<IW4::AssetTechniqueSet>(*zone, ZonesLookup({zone.get(), commonMp.get(), codePostGfxMp.get()}), true);
            if (std::string_view(map) != "mp_rust")
                CHECK(passes > 20u);
        }
        CheckDetailColorAlpha<IW4::AssetTechniqueSet>(*commonMp, ZonesLookup({commonMp.get(), codePostGfxMp.get()}), true);
    }
} // namespace

namespace
{
    template<typename Material_t> std::pair<std::uint32_t, std::uint32_t> LitBits(const Material_t& material, const unsigned slot)
    {
        const auto entry = reinterpret_cast<const unsigned char*>(material.stateBitsEntry)[slot];
        REQUIRE(entry != 0xff);
        return BitsOf(material)[entry];
    }

    TEST_CASE("Translucent world materials keep their alpha test and depth write both ways", "[porting][iw3][iw4][material][world][blend][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<std::tuple<std::string, std::string, std::uint32_t, std::uint32_t>> iw3{
            {"airlift", "wc/me_poster_flag1",       0x3000u, 0u},
            {"armada",  "wc/ch_tile_floor05_blend", 0x1000u, 1u},
        };
        for (const auto& [zone, name, alphaTest, depthWrite] : iw3)
        {
            CAPTURE(name);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", zone, {"code_post_gfx_mp", "common_mp", "mp_brecourt"}, {name}, [](Zone&) {});
            const auto source = LoadZone("OAT_IW3_PATH", zone);
            const auto& original = MaterialIn<IW3::AssetMaterial>(*source, name);
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, name);
            CHECK((LitBits(original, IW3::TECHNIQUE_LIT).first & 0x3800u) == alphaTest);
            CHECK((LitBits(original, IW3::TECHNIQUE_LIT).second & 1u) == depthWrite);
            for (const auto slot : {IW4::TECHNIQUE_LIT, IW4::TECHNIQUE_LIT_DFOG, IW4::TECHNIQUE_LIT_SUN})
            {
                CHECK((LitBits(ported, slot).first & 0x3800u) == alphaTest);
                CHECK((LitBits(ported, slot).second & 1u) == depthWrite);
            }
            CHECK(ported.info.gameFlags == 0x12);
            CHECK(ported.info.drawSurf.packed == 0u);
        }

        const std::vector<std::tuple<std::string, std::string, std::uint32_t, std::uint32_t>> iw4{
            {"airport", "wc/letters_green",   0x3000u, 0u},
            {"estate",  "wc/ap_glass_sanded", 0x1000u, 1u},
        };
        for (const auto& [zone, name, alphaTest, depthWrite] : iw4)
        {
            CAPTURE(name);
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", zone, {"code_post_gfx_mp", "common_mp", "mp_overgrown"}, {name}, [](Zone&) {});
            const auto source = LoadZone("OAT_IW4_PATH", zone);
            const auto& original = MaterialIn<IW4::AssetMaterial>(*source, name);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, name);
            CHECK((LitBits(original, IW4::TECHNIQUE_LIT).first & 0x3800u) == alphaTest);
            CHECK((LitBits(original, IW4::TECHNIQUE_LIT).second & 1u) == depthWrite);
            for (const auto slot : {IW3::TECHNIQUE_LIT, IW3::TECHNIQUE_LIT_SUN})
            {
                CHECK((LitBits(ported, slot).first & 0x3800u) == alphaTest);
                CHECK((LitBits(ported, slot).second & 1u) == depthWrite);
            }
            CHECK((ported.info.gameFlags & ~porting::iw3_iw4::NO_MARKS_GAME_FLAG) == 0x12);
            CHECK(((ported.info.gameFlags & porting::iw3_iw4::NO_MARKS_GAME_FLAG) != 0)
                  == ((original.info.gameFlags & porting::iw3_iw4::IW4_NO_MARKS_GAME_FLAGS) != 0));
        }
    }
} // namespace
