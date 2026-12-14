#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "Porting/NamespaceIsolation.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace stock_material_test;

namespace
{
    struct Pair
    {
        std::string m_iw3_zone;
        std::string m_iw4_zone;
        std::string m_name;
        std::string m_iw3_techset;
        std::string m_iw4_techset;
    };

    const std::vector<Pair> PAIRS{
        {"icbm",                "co_hunted",           "gfx_bird",                                  "effect",                              "effect_blend"                        },
        {"village_defend",      "boneyard",            "gfx_flare_wtr",                             "effect_add",                          "effect_add"                          },
        {"common_mp",           "common_mp",           "gfx_exp_spark",                             "effect_add_nofog",                    "effect_add_nofog"                    },
        {"icbm",                "dc_whitehouse",       "gfx_smk_white_atlas_nofog",                 "effect_nofog",                        "effect_blend_nofog"                  },
        {"common_mp",           "common_mp",           "gfx_foliage_stick",                         "effect",                              "effect_replace_lin"                  },
        {"ambush",              "dc_whitehouse",       "gfx_fire_ball_atlas_sa",                    "effect_add",                          "effect_screen"                       },
        {"localized_common_mp", "code_post_gfx_mp",    "gfx_tracer",                                "effect_add_nofog",                    "effect_screen_nofog"                 },
        {"icbm",                "favela",              "gfx_fire_atlas",                            "effect_zfeather_add",                 "effect_zfeather_add"                 },
        {"common_mp",           "common_mp",           "gfx_exp_igc",                               "effect_zfeather_add_nofog",           "effect_zfeather_add_nofog"           },
        {"ambush",              "boneyard",            "gfx_ash_fallout",                           "effect_zfeather",                     "effect_zfeather_blend"               },
        {"common_mp",           "common_mp",           "gfx_mist",                                  "effect_zfeather_nofog",               "effect_zfeather_blend_nofog"         },
        {"common_mp",           "common_mp",           "gfx_smoke_trail02_godray",                  "effect_falloff",                      "effect_falloff_blend"                },
        {"common",              "boneyard",            "gfx_fire_ball_atlas_z60",                   "effect_zfeather_add",                 "effect_zfeather_screen"              },
        {"localized_common_mp", "localized_common_mp", "waypoint_bomb_headicon",                    "effect",                              "effect_blend"                        },
        {"localized_common_mp", "localized_common_mp", "headiconyouinkillcam",                      "effect",                              "effect_blend"                        },
        {"armada",              "boneyard",            "mc/gfx_car_taillight_red_orange",           "mc_effect",                           "mc_effect_blend"                     },
        {"code_post_gfx",       "code_post_gfx_mp",    "mc/gfx_missing_fx",                         "mc_effect_nofog",                     "mc_effect_blend_nofog"               },
        {"common_mp",           "so_intel_boneyard",   "mc/mtl_weapon_acog_reticle",                "mc_effect",                           "mc_effect_replace"                   },
        {"village_assault",     "co_hunted",           "mc/gfx_grass_piece1",                       "mc_effect",                           "mc_effect_replace_lin"               },
        {"common",              "common",              "cloud_glass",                               "particle_cloud",                      "particle_cloud"                      },
        {"common",              "common",              "cloud_outdoor",                             "particle_cloud",                      "particle_cloud"                      },
        {"airlift",             "dcburning",           "cloud_spark_rndhit_64",                     "particle_cloud_add",                  "particle_cloud_add"                  },
        {"airlift",             "af_caves",            "cloud_spark_rndhit_64_sort",                "particle_cloud_add",                  "particle_cloud_add"                  },
        {"airlift",             "common_mp",           "cloud_spark_rndhit_64_outdoor",             "particle_cloud_outdoor_add",          "particle_cloud_outdoor_add"          },
        {"airlift",             "common_mp",           "cloud_spark_rndhit_64_sort_outdoor",        "particle_cloud_outdoor_add",          "particle_cloud_outdoor_add"          },
        {"airlift",             "af_caves",            "cloud_dust_mote",                           "particle_cloud",                      "particle_cloud"                      },
        {"airplane",            "airport",             "gfx_wind_hl_atlas_add_godray",              "effect_zfeather_falloff_add",         "effect_zfeather_falloff_add"         },
        {"aftermath",           "af_caves",            "gfx_wind_hl_atlas_z20_godray",              "effect_zfeather_falloff",             "effect_zfeather_falloff_blend"       },
        {"mp_citystreets",
         "af_caves",                                   "gfx_spotlight_lensflare_rainbow_z5_eye10",
         "effect_zfeather_add_nofog_eyeoffset",                                                                                            "effect_zfeather_add_nofog_eyeoffset" },
        {"hunted",              "af_caves",            "gfx_spotlight_lensflare_eye50_z40",         "effect_zfeather_add_nofog_eyeoffset", "effect_zfeather_add_nofog_eyeoffset" },
        {"launchfacility_b",    "af_caves",            "gfx_flare_halogen_glw_z10_eye20",           "effect_zfeather_add_nofog_eyeoffset", "effect_zfeather_add_nofog_eyeoffset" },
        {"cargoship",           "dc_whitehouse",       "gfx_wind_rain_atlas",                       "effect_zfeather_outdoor",             "effect_zfeather_outdoor_blend"       },
        {"common",              "common",              "gfx_spotlight_beam",                        "effect_zfeather_falloff_add_nofog",   "effect_zfeather_falloff_screen_nofog"},
        {"blackout",            "af_caves",            "gfx_spotlight_lensflare_rainbow_z5_godray", "effect_zfeather_falloff_add_nofog",   "effect_zfeather_falloff_add_nofog"   },
    };

    template<typename Material_t> void CheckEffectAgainstStock(const Material_t& ported, const Material_t& stock)
    {
        CheckSameAsStock(ported, stock);
        CHECK(ported.info.textureAtlasRowCount == stock.info.textureAtlasRowCount);
        CHECK(ported.info.textureAtlasColumnCount == stock.info.textureAtlasColumnCount);
        CHECK(ported.info.surfaceTypeBits == stock.info.surfaceTypeBits);
        REQUIRE(ported.textureCount == 1);
        REQUIRE(ported.textureTable[0].u.image);
    }

    TEST_CASE("Stock IW3 effect materials port to their IW4 stock counterparts", "[porting][iw3][iw4][material][effect][stockzones]")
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
            CheckEffectAgainstStock(ported, MaterialIn<IW4::AssetMaterial>(*stock, pair.m_name));
        }
    }

    TEST_CASE("Stock IW4 effect materials port to their IW3 stock counterparts", "[porting][iw4][iw3][material][effect][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", pair.m_iw4_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw3_zone}, {pair.m_name}, [](Zone&) {});
            const auto stock = LoadZone("OAT_IW3_PATH", pair.m_iw3_zone);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, pair.m_name);
            CHECK(TechsetOf(ported) == pair.m_iw3_techset);
            CheckEffectAgainstStock(ported, MaterialIn<IW3::AssetMaterial>(*stock, pair.m_name));
        }
    }

    TEST_CASE("Effect atlases port whole with their frame layout", "[porting][iw3][iw4][material][effect][atlas][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string name = "gfx_smk_white_atlas_nofog";
        const auto source = LoadZone("OAT_IW3_PATH", "icbm");
        const auto& sourceMaterial = MaterialIn<IW3::AssetMaterial>(*source, name);
        REQUIRE(sourceMaterial.info.textureAtlasRowCount * sourceMaterial.info.textureAtlasColumnCount > 1);
        std::string imageName = sourceMaterial.textureTable[0].u.image->name;
        if (imageName.starts_with(','))
            imageName.erase(0, 1);
        const IW3::GfxImage* sourceImage = nullptr;
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("icbm"))
        {
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
            const auto* info = dependencies.back()->m_pools.GetAsset<IW3::AssetImage>(imageName);
            if (info && !info->IsReference())
                sourceImage = info->Asset();
        }
        if (const auto* info = source->m_pools.GetAsset<IW3::AssetImage>(imageName); info && !info->IsReference())
            sourceImage = info->Asset();
        REQUIRE(sourceImage);
        REQUIRE(sourceImage->width > 0);
        const auto sourceWidth = sourceImage->width;
        const auto sourceHeight = sourceImage->height;

        const auto port = PortStockAssetsWithIwd<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "icbm", {"code_post_gfx_mp", "common_mp"}, {name}, [](Zone&) {});
        const auto& ported = MaterialIn<IW4::AssetMaterial>(*port.m_zone, name);
        CHECK(ported.info.textureAtlasRowCount == sourceMaterial.info.textureAtlasRowCount);
        CHECK(ported.info.textureAtlasColumnCount == sourceMaterial.info.textureAtlasColumnCount);
        REQUIRE(ported.textureCount == 1);
        const auto& image = *ported.textureTable[0].u.image;
        CHECK(std::string(image.name) == imageName);
        CHECK(image.width == sourceWidth);
        CHECK(image.height == sourceHeight);
        REQUIRE(port.m_iwd);
        CHECK(port.m_iwd->Open(std::format("images/{}.iwi", image.name)).IsOpen());
    }

    template<typename Material_t> void SetFeather(Material_t& material, const float depth)
    {
        for (auto i = 0u; i < material.constantCount; i++)
        {
            if (material.constantTable[i].nameHash == porting::iw3_iw4::FEATHER_PARMS_HASH)
            {
                material.constantTable[i].literal.x = 1.0f / depth;
                material.constantTable[i].literal.y = depth;
            }
        }
    }

    template<typename Material_t> std::array<float, 4> FeatherOf(const Material_t& material)
    {
        for (auto i = 0u; i < material.constantCount; i++)
        {
            const auto& constant = material.constantTable[i];
            if (constant.nameHash == porting::iw3_iw4::FEATHER_PARMS_HASH)
                return {constant.literal.x, constant.literal.y, constant.literal.z, constant.literal.w};
        }
        FAIL("no featherParms");
        return {};
    }

    TEST_CASE("Effect materials keep their authored depth test, cull, feathering and decal offset", "[porting][iw3][iw4][material][effect][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto stock = porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get()});

        auto source = porting_test::CreateSourceZone(GameId::IW3, "AuthoredEffects");
        const auto copy = [&commonMp, &source](const std::string& stockName, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *commonMp, stockName, name);
        };

        copy("gfx_dirt_splash", "gfx_depth_disabled")->stateBitsTable[0].loadBits.raw[1] = 0x2u;
        copy("gfx_dirt_splash", "gfx_depth_always")->stateBitsTable[0].loadBits.raw[1] = 0x0u;
        auto* culled = copy("gfx_jet_flame", "gfx_add_no_cull");
        culled->stateBitsTable[0].loadBits.raw[0] = (culled->stateBitsTable[0].loadBits.raw[0] & ~0xc000u) | 0x4000u;
        SetFeather(*copy("gfx_bloodburst06_atlas", "gfx_feather_64"), 64.0f);
        copy("gfx_mud_splash02", "gfx_impact_decal");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, {commonMp.get(), codePostGfxMp.get()}, resources.get());
        {
            Destination refused(GameId::IW4, "AuthoredDecal");
            porting::AssetPorter porter(scope, refused.m_context, stock);
            const auto decal = porter.Port<IW3::AssetMaterial>("gfx_impact_decal");
            REQUIRE(!decal);
            CHECK(decal.error().contains(
                R"(its IW4 sort 13 is one at which IW4 draws only materials with a lit technique, and its technique set "effect_blend_nofog" has no one)"));
            CHECK(!refused.m_zone->IsValid());
        }
        {
            Destination iw4x(GameId::IW4, "AuthoredDecalIw4x");
            porting::AssetPorter porter(scope, iw4x.m_context, stock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities()));
            const auto decal = porter.Port<IW3::AssetMaterial>("gfx_impact_decal");
            if (!decal)
                FAIL(decal.error());
            porter.Complete();
            REQUIRE(iw4x.m_zone->IsValid());

            const auto& material = MaterialIn<IW4::AssetMaterial>(*iw4x.m_zone, "gfx_impact_decal");
            CHECK(material.info.sortKey == 13);
            CHECK(material.stateBitsTable[0].loadBits.raw[0] == 0x19289165u);
            CHECK(material.stateBitsTable[0].loadBits.raw[1] == 0x2cu);
            CHECK(material.cameraRegion == IW4::CAMERA_REGION_EMISSIVE);
            CHECK(TechsetOf(material) == "effect_blend_nofog");
            CHECK(material.techniqueSet->techniques[IW4::TECHNIQUE_LIT] == nullptr);
            CHECK(material.techniqueSet->techniques[IW4::TECHNIQUE_EMISSIVE] != nullptr);

            REQUIRE(porter.RuntimeRequirements().size() == 1u);
            CHECK(porter.RuntimeRequirements()[0].m_capability == porting::RuntimeCapability::IW4X_MIXED_LIT_SORT);
            CHECK(porter.RuntimeRequirements()[0].m_asset_type == IW4::ASSET_TYPE_MATERIAL);
            CHECK(porter.RuntimeRequirements()[0].m_asset_name == "gfx_impact_decal");
        }
        Destination destination(GameId::IW4, "Authored");
        porting::AssetPorter porter(scope, destination.m_context, stock);
        for (const auto* name : {"gfx_depth_disabled", "gfx_depth_always", "gfx_add_no_cull", "gfx_feather_64"})
        {
            CAPTURE(name);
            const auto result = porter.Port<IW3::AssetMaterial>(name);
            if (!result)
                FAIL(result.error());
        }
        porter.Complete();

        const auto bits = [&destination](const std::string& name)
        {
            const auto& material = MaterialIn<IW4::AssetMaterial>(*destination.m_zone, name);
            return std::pair{material.stateBitsTable[0].loadBits.raw[0], material.stateBitsTable[0].loadBits.raw[1]};
        };
        CHECK(bits("gfx_depth_disabled") == std::pair{0x19289165u, 0x2u});
        CHECK(bits("gfx_depth_always") == std::pair{0x19289165u, 0x0u});
        CHECK(bits("gfx_add_no_cull") == std::pair{0x19214922u, 0xcu});
        CHECK(FeatherOf(MaterialIn<IW4::AssetMaterial>(*destination.m_zone, "gfx_feather_64")) == std::array{1.0f / 64.0f, 64.0f, 0.0f, 0.0f});
        CHECK(TechsetOf(MaterialIn<IW4::AssetMaterial>(*destination.m_zone, "gfx_feather_64")) == "effect_zfeather_blend");
    }

    TEST_CASE("Effect materials outside the rules are refused", "[porting][iw3][iw4][material][effect][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto stock = porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get()});

        auto source = porting_test::CreateSourceZone(GameId::IW3, "RefusedEffects");
        const auto copy = [&commonMp, &source](const std::string& stockName, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *commonMp, stockName, name);
        };

        std::vector<std::pair<std::string, std::string>> cases;
        auto* feather = copy("gfx_bloodburst06_atlas", "gfx_bad_feather");
        SetFeather(*feather, 64.0f);
        for (auto i = 0u; i < feather->constantCount; i++)
        {
            if (feather->constantTable[i].nameHash == porting::iw3_iw4::FEATHER_PARMS_HASH)
                feather->constantTable[i].literal.x = 0.5f;
        }
        cases.emplace_back("gfx_bad_feather", "its featherParms (0.5, 64, 0, 0) are not the (1 / depth, depth, 0, 0) the material template writes");

        copy("gfx_dirt_splash", "gfx_after_effects_bottom")->info.sortKey = 56;
        cases.emplace_back("gfx_after_effects_bottom", "its sort key 56 is not one of the translucent ones");

        copy("gfx_dirt_splash", "gfx_sky_flag")->info.gameFlags = 0x8;
        cases.emplace_back("gfx_sky_flag", "its game flags 0x8 are not 0x0, with or without the no-marks flag 0x4");

        copy("gfx_dirt_splash", "mc/gfx_prefixed");
        cases.emplace_back("mc/gfx_prefixed", "its name carries a technique set prefix");

        copy("gfx_jet_flame", "gfx_blended_add")->stateBitsTable[0].loadBits.raw[0] = 0x19285165u;
        cases.emplace_back("gfx_blended_add", "its render states are not the additive ones of its technique set");

        copy("gfx_dirt_splash", "gfx_offset")->stateBitsTable[0].loadBits.raw[1] |= 0x10u;
        cases.emplace_back("gfx_offset", "it has a polygon offset but its sort key 48 is not a decal one");

        copy("gfx_dirt_splash", "gfx_alpha_tested_blend")->stateBitsTable[0].loadBits.raw[0] = 0x19287165u;
        cases.emplace_back("gfx_alpha_tested_blend", "its render states are not the blended ones of its technique set");

        copy("gfx_smoke_trail02_godray", "gfx_falloff_add")->stateBitsTable[0].loadBits.raw[0] = 0x18128922u;
        cases.emplace_back("gfx_falloff_add", "its render states are not the blended ones of its technique set");

        auto* multiply = copy("gfx_dirt_splash", "gfx_multiply");
        multiply->stateBitsTable[0].loadBits.raw[0] = 0x19284131u;
        cases.emplace_back("gfx_multiply", "its render states are not the");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, {commonMp.get(), codePostGfxMp.get()}, resources.get());
        const auto refuse = [&scope, &stock](const std::string& name, const std::string& error)
        {
            CAPTURE(name);
            Destination destination(GameId::IW4, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW3::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
        };
        for (const auto& [name, error] : cases)
            refuse(name, error);

        auto& addNofog = *commonMp->m_pools.GetAsset<IW3::AssetTechniqueSet>("effect_add_nofog")->Asset();
        const auto& nofog = *codePostGfxMp->m_pools.GetAsset<IW3::AssetTechniqueSet>("effect_nofog")->Asset();
        std::ranges::copy(nofog.techniques, addNofog.techniques);
        refuse("gfx_jet_flame", "adds color that isn't scaled by the color map's alpha");

        auto& feathered = *commonMp->m_pools.GetAsset<IW3::AssetTechniqueSet>("effect_zfeather")->Asset();
        auto& pass = feathered.techniques[IW3::TECHNIQUE_EMISSIVE]->passArray[0];
        const auto argCount = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
        for (auto a = 0u; a < argCount; a++)
        {
            if (pass.args[a].type == 4 && pass.args[a].u.codeSampler == IW3::TEXTURE_SRC_CODE_FLOATZ)
                pass.args[a].u.codeSampler = IW3::TEXTURE_SRC_CODE_BLACK;
        }
        refuse("gfx_bloodburst06_atlas", "feathers by depth but doesn't sample the renderer's floatz depth");

        auto& reticleTechset = *commonMp->m_pools.GetAsset<IW3::AssetTechniqueSet>("mc_effect")->Asset();
        auto& reticleShader = *reticleTechset.techniques[IW3::TECHNIQUE_EMISSIVE]->passArray[0].pixelShader;
        auto& loadDef = reticleShader.prog.loadDef;
        REQUIRE(loadDef.programSize > 3u);
        REQUIRE((loadDef.program[1] & 0xffffu) == 0xfffeu);
        auto* program = static_cast<unsigned*>(source->Memory().AllocRaw(loadDef.programSize * sizeof(unsigned)));
        std::copy_n(loadDef.program, loadDef.programSize, program);
        const auto commentLength = (program[1] >> 16) & 0x7fffu;
        REQUIRE(commentLength + 2u < loadDef.programSize);
        program[1u + commentLength] ^= 0x20000000u;
        loadDef.program = program;
        refuse("mc/mtl_weapon_acog_reticle", "blends premultiplied color, but its pixel shader's color doesn't depend on the color map's");
    }

    TEST_CASE("Feathered falloff, eye offset and source alpha cloud materials outside their rules are refused",
              "[porting][iw3][iw4][material][effect][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto citystreets = LoadZone("OAT_IW3_PATH", "mp_citystreets");
        const auto airplane = LoadZone("OAT_IW3_PATH", "airplane");
        const auto aftermath = LoadZone("OAT_IW3_PATH", "aftermath");
        const auto common = LoadZone("OAT_IW3_PATH", "common");
        const auto airlift = LoadZone("OAT_IW3_PATH", "airlift");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto stock = porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get()});

        auto source = porting_test::CreateSourceZone(GameId::IW3, "RefusedFeatheredEffects");
        const auto copy = [&source](const Zone& zone, const std::string& stockName, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, zone, stockName, name);
        };

        std::vector<std::pair<std::string, std::string>> cases;
        copy(*citystreets, "gfx_spotlight_lensflare_rainbow_z5_eye10", "gfx_eyeoffset_blended")->stateBitsTable[0].loadBits.raw[0] = 0x19289165u;
        cases.emplace_back("gfx_eyeoffset_blended", "its render states are not the additive ones of its technique set");

        copy(*airplane, "gfx_wind_hl_atlas_add_godray", "gfx_falloff_add_blended")->stateBitsTable[0].loadBits.raw[0] = 0x19289165u;
        cases.emplace_back("gfx_falloff_add_blended", "its render states are not the additive ones of its technique set");

        copy(*aftermath, "gfx_wind_hl_atlas_z20_godray", "gfx_falloff_blend_added")->stateBitsTable[0].loadBits.raw[0] = 0x18128922u;
        cases.emplace_back("gfx_falloff_blend_added", "its render states are not the blended ones of its technique set");

        copy(*common, "gfx_spotlight_beam", "gfx_falloff_nofog_blended")->stateBitsTable[0].loadBits.raw[0] = 0x19289165u;
        cases.emplace_back("gfx_falloff_nofog_blended", "its render states are not the");

        copy(*commonMp, "gfx_jet_flame", "gfx_add_source_alpha_one")->stateBitsTable[0].loadBits.raw[0] = 0x19289125u;
        cases.emplace_back("gfx_add_source_alpha_one", "its render states are not the additive ones of its technique set");

        copy(*airlift, "cloud_dust_mote", "cloud_dust_mote_opaque")->info.sortKey = 0;
        cases.emplace_back("cloud_dust_mote_opaque", "its sort key 0 is not one of the translucent ones");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(
            *source, {commonMp.get(), codePostGfxMp.get(), citystreets.get(), airplane.get(), aftermath.get(), common.get(), airlift.get()}, resources.get());
        for (const auto& [name, error] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW4, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW3::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
        }
    }

    TEST_CASE("IW4 effect materials outside the rules are refused", "[porting][iw4][iw3][material][effect][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw3CodePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw3CommonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto stock = porting_test::ComparisonStock({iw3CodePostGfxMp.get(), iw3CommonMp.get()});

        auto source = porting_test::CreateSourceZone(GameId::IW4, "RefusedEffects");
        const auto copy = [&commonMp, &source](const std::string& stockName, const std::string& name)
        {
            return CopyMaterial<IW4::AssetMaterial>(*source, IW4::ASSET_TYPE_MATERIAL, *commonMp, stockName, name);
        };

        std::vector<std::pair<std::string, std::string>> cases;
        copy("gfx_exp_spark", "gfx_after_effects_bottom")->info.sortKey = 49;
        cases.emplace_back("gfx_after_effects_bottom", "its sort key 49 is not one of the translucent ones");
        copy("gfx_exp_spark", "gfx_sky_flag")->info.gameFlags = 0x8;
        cases.emplace_back("gfx_sky_flag", "its game flags 0x8 are not 0x0");
        copy("gfx_exp_spark", "gfx_unpaired_alpha")->stateBitsTable[0].loadBits.raw[0] = 0x18128922u;
        cases.emplace_back("gfx_unpaired_alpha", "its render states are not the additive ones of its technique set");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
        const porting::SourceScope scope(*source, {commonMp.get(), codePostGfxMp.get()}, resources.get());
        for (const auto& [name, error] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW3, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW4::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
        }
    }

    TEST_CASE("Effect materials keep requested names protected and relocate conflicting images", "[porting][iw3][iw4][material][effect][namespace][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        auto conflicts = porting_test::CreateSourceZone(GameId::IW4, "EffectImages");
        const auto& sourceMaterial = MaterialIn<IW3::AssetMaterial>(*commonMp, "gfx_dirt_splash");
        std::string imageName = sourceMaterial.textureTable[0].u.image->name;
        if (imageName.starts_with(','))
            imageName.erase(0, 1);
        image_test::AddIW4Image(*conflicts, imageName, image_test::ImageSpec{.m_seed = 5});
        const auto iw4Resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
        const porting::DestinationStock stock({iw4CodePostGfxMp.get(), iw4CommonMp.get(), conflicts.get()}, iw4Resources.get());

        auto source = porting_test::CreateSourceZone(GameId::IW3, "IsolatedEffects");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *commonMp, "gfx_dirt_splash", "gfx_isolated_a");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *commonMp, "gfx_dirt_splash", "gfx_isolated_b");
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, {commonMp.get(), codePostGfxMp.get()}, resources.get());

        {
            Destination refused(GameId::IW4, "Protected");
            porting::AssetPorter porter(scope, refused.m_context, stock);
            const auto result = porter.Port<IW3::AssetMaterial>("gfx_exp_spark");
            REQUIRE(!result);
            CHECK(result.error().contains(R"(it would replace IW4 material "gfx_exp_spark" of zone "common_mp")"));
        }

        const auto* sourceImage = commonMp->m_pools.GetAsset<IW3::AssetImage>(imageName);
        REQUIRE(sourceImage);
        REQUIRE(!sourceImage->IsReference());
        const auto privateName = porting::PrivateAssetName(*sourceImage);

        Destination destination(GameId::IW4, "Isolated", true);
        {
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto* name : {"gfx_isolated_a", "gfx_isolated_b"})
            {
                const auto result = porter.Port<IW3::AssetMaterial>(name);
                if (!result)
                    FAIL(result.error());
            }
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetImage>(imageName));
        const auto* image = loaded->m_pools.GetAsset<IW4::AssetImage>(privateName);
        REQUIRE(image);
        for (const auto* name : {"gfx_isolated_a", "gfx_isolated_b"})
        {
            const auto& material = MaterialIn<IW4::AssetMaterial>(*loaded, name);
            CHECK(material.textureTable[0].u.image == image->Asset());
            CHECK(TechsetOf(material) == "effect_blend");
        }
        const auto iwd = LoadWrittenIwd(destination);
        if (!image->Asset()->texture.loadDef || image->Asset()->texture.loadDef->resourceSize == 0)
        {
            REQUIRE(iwd);
            CHECK(iwd->Open(std::format("images/{}.iwi", privateName)).IsOpen());
            CHECK(!iwd->Open(std::format("images/{}.iwi", imageName)).IsOpen());
        }
    }

    TEST_CASE("Additive unlit model materials port to IW4 and reload", "[porting][iw3][iw4][material][unlit][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string name = "mc/mtl_weapon_trinium_sight_glow";
        const auto loaded = PortStockAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "common_mp", {"code_post_gfx_mp", "common_mp"}, {name}, [](Zone&) {});
        const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, name);
        CHECK(TechsetOf(ported) == "mc_unlit_add_lin");
        const auto stock = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto& expected = MaterialIn<IW4::AssetMaterial>(*stock, name);
        CHECK(ported.info.sortKey == 33);
        CHECK(ported.info.sortKey == expected.info.sortKey);
        REQUIRE(ported.techniqueSet);
        CHECK(ported.techniqueSet->techniques[IW4::TECHNIQUE_LIT] != nullptr);
        for (const auto* material : stock->m_pools.PoolAssets<IW4::AssetMaterial>())
        {
            const auto& stockMaterial = *material->Asset();
            if (stockMaterial.info.sortKey != ported.info.sortKey || !stockMaterial.techniqueSet)
                continue;
            INFO(material->m_name);
            CHECK(stockMaterial.techniqueSet->techniques[IW4::TECHNIQUE_LIT] != nullptr);
        }
    }
} // namespace

namespace
{
    TEST_CASE("IW4x keeps refusing model effects without a lit technique at lit sorts", "[porting][iw3][iw4][material][effect][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto stock =
            porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get()}).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

        auto source = porting_test::CreateSourceZone(GameId::IW3, "MixedSorts");
        const auto copy = [&commonMp, &source](const std::string& stockName, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *commonMp, stockName, name);
        };
        copy("mc/gfx_grass_piece1", "mc/model_effect_decal")->info.sortKey = 24;

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, {commonMp.get(), codePostGfxMp.get()}, resources.get());
        Destination destination(GameId::IW4, "MixedSorts");
        porting::AssetPorter porter(scope, destination.m_context, stock);
        const auto result = porter.Port<IW3::AssetMaterial>("mc/model_effect_decal");
        REQUIRE(!result);
        CHECK(result.error().contains(
            R"(its IW4 sort 13 is one at which IW4 draws only materials with a lit technique, and its technique set "mc_effect_replace_lin" has no one, and only effect geometry is known to draw without one there)"));
        CHECK(porter.RuntimeRequirements().empty());
        CHECK(!destination.m_zone->IsValid());
    }
} // namespace
