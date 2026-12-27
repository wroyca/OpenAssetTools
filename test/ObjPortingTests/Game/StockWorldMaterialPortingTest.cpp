#include "Game/IW3/IW3.h"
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
#include <cstdlib>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <optional>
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
    const std::vector<std::string> WORLD_PAIRS{"wc/kitchen_cabinet_counter", "wc/me_wire_black", "wc/ch_wallpaintchipped_4"};
    const std::vector<std::string> WORLD_LAYOUT_PAIRS{"wc/me_cargocontainerwhite_trimwide", "wc/me_cargocontainerwhite_trimtall"};

    std::vector<std::string> WorldNames()
    {
        auto names = WORLD_PAIRS;
        names.insert(names.end(), WORLD_LAYOUT_PAIRS.begin(), WORLD_LAYOUT_PAIRS.end());
        return names;
    }

    template<typename Material_t> void CheckWorldLayout(const Material_t& ported, const Material_t& stock)
    {
        CAPTURE(ported.info.name);
        CheckStates(ported, stock);
        CheckLayout(ported, stock);
        CHECK(ported.info.gameFlags == stock.info.gameFlags);
        CHECK(ported.info.sortKey == stock.info.sortKey);
        CHECK(ported.info.surfaceTypeBits == stock.info.surfaceTypeBits);
    }

    template<typename Material_t> void CheckRendererLightmaps(const Material_t& material)
    {
        CAPTURE(material.info.name);
        for (auto i = 0u; i < material.textureCount; i++)
        {
            CHECK(material.textureTable[i].semantic != 0);
            REQUIRE(material.textureTable[i].u.image);
            CHECK(!std::string_view(material.textureTable[i].u.image->name).contains("lightmap"));
        }
    }

    template<typename Material_t> void CheckSharedDependencies(const std::vector<const Material_t*>& materials)
    {
        std::map<std::string, std::vector<const void*>> images;
        std::map<std::string, std::vector<const void*>> techsets;
        for (const auto* material : materials)
        {
            techsets[material->techniqueSet->name].emplace_back(material->techniqueSet);
            for (auto i = 0u; i < material->textureCount; i++)
                images[material->textureTable[i].u.image->name].emplace_back(material->textureTable[i].u.image);
        }

        auto sharedImages = 0u;
        for (const auto& [name, pointers] : images)
        {
            CAPTURE(name);
            CHECK(std::ranges::all_of(pointers,
                                      [&pointers](const void* pointer)
                                      {
                                          return pointer == pointers.front();
                                      }));
            if (pointers.size() > 1)
                sharedImages++;
        }
        CHECK(sharedImages > 0);

        auto sharedTechsets = 0u;
        for (const auto& [name, pointers] : techsets)
        {
            CAPTURE(name);
            CHECK(std::ranges::all_of(pointers,
                                      [&pointers](const void* pointer)
                                      {
                                          return pointer == pointers.front();
                                      }));
            if (pointers.size() > 1)
                sharedTechsets++;
        }
        CHECK(sharedTechsets > 0);
    }

    struct PortedWorld
    {
        std::unique_ptr<Zone> m_zone;
        std::vector<std::string> m_external;
        std::vector<std::string> m_embedded;
    };

    template<typename SourceAsset_t>
    PortedWorld PortWorldAssets(const GameId destinationGame,
                                const char* sourceVariable,
                                const char* destinationVariable,
                                const std::string& zoneName,
                                const std::vector<std::string>& stockNames,
                                const std::vector<std::string>& assets)
    {
        const fs::path sourceZoneDirectory = fs::path(std::getenv(sourceVariable)) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(std::getenv(destinationVariable)) / "zone" / "english";

        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        for (const auto& name : stockNames)
        {
            stockZones.emplace_back(LoadStockZone(destinationZoneDirectory, name));
            stockPointers.emplace_back(stockZones.back().get());
        }
        const auto stock = porting_test::ComparisonStock(stockPointers);

        std::vector<std::string> external;
        std::vector<std::string> embedded;
        Destination destination(destinationGame, "mod", true);
        {
            const auto resources = LoadResources(fs::path(std::getenv(sourceVariable)) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones(zoneName))
            {
                dependencies.emplace_back(LoadStockZone(sourceZoneDirectory, name));
                dependencyPointers.emplace_back(dependencies.back().get());
            }
            const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
            for (const auto& asset : assets)
            {
                const auto& material = MaterialIn<SourceAsset_t>(*source, asset);
                for (auto i = 0u; i < material.textureCount; i++)
                {
                    const auto* image = material.textureTable[i].u.image;
                    REQUIRE(image);
                    using Image_t = std::remove_cvref_t<decltype(*image)>;
                    const std::string name = image->name[0] == ',' ? image->name + 1 : image->name;
                    const Image_t* resolved = image->name[0] == ',' ? nullptr : image;
                    for (const auto* zone : dependencyPointers)
                    {
                        if (resolved)
                            break;
                        for (const auto* asset :
                             zone->m_pools.PoolAssets<std::conditional_t<std::is_same_v<Image_t, IW3::GfxImage>, IW3::AssetImage, IW4::AssetImage>>())
                        {
                            if (!asset->IsReference() && asset->m_name == name)
                                resolved = asset->Asset();
                        }
                    }
                    REQUIRE(resolved);
                    auto& kind = !resolved->texture.loadDef || resolved->texture.loadDef->resourceSize == 0 ? external : embedded;
                    if (std::ranges::find(kind, name) == kind.end())
                        kind.emplace_back(name);
                }
            }

            const porting::SourceScope scope(*source, dependencyPointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& asset : assets)
            {
                CAPTURE(asset);
                const auto result = porter.template Port<SourceAsset_t>(asset);
                if (!result)
                    FAIL(result.error());
            }
            porter.Complete();
        }

        auto loaded = WriteAndLoad(destination);
        const auto* iwd = destination.m_out.GetMockedFile("mod.iwd");
        std::vector<std::string> missing;
        for (const auto& name : external)
        {
            if (!iwd
                || std::string_view(reinterpret_cast<const char*>(iwd->m_data.data()), iwd->m_data.size()).find(std::format("images/{}.iwi", name))
                       == std::string_view::npos)
                missing.emplace_back(name);
        }
        CHECK(missing.empty());
        return PortedWorld{.m_zone = std::move(loaded), .m_external = std::move(external), .m_embedded = std::move(embedded)};
    }

    std::optional<unsigned char> FogTypesOf(const Zone& zone, const std::string& name)
    {
        const auto& material = MaterialIn<IW4::AssetMaterial>(zone, name);
        const auto* family = porting::iw3_iw4::FindIw4LitFamily(material.techniqueSet->name);
        REQUIRE(family);
        const auto properties = porting::iw3_iw4::RecoverLit(material, *material.techniqueSet, *family);
        REQUIRE(properties);
        const auto requirements = porting::iw3_iw4::Iw4WorldRequirements(*material.techniqueSet, *properties, material_test::ZoneLookup(zone));
        REQUIRE(requirements);
        CHECK(requirements->m_primary_lightmap);
        CHECK(requirements->m_secondary_lightmap);
        CHECK(requirements->m_reflection_probe == family->m_specular);
        CHECK(requirements->m_baked_primary_light);
        return requirements->m_fog_types;
    }

    TEST_CASE("Stock IW3 world materials port to their IW4 stock counterparts", "[porting][iw3][iw4][material][world][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortWorldAssets<IW3::AssetMaterial>(
            GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_vacant", {"code_post_gfx_mp", "common_mp", "mp_underpass"}, WorldNames());
        const auto& loaded = ported.m_zone;
        CAPTURE(ported.m_external, ported.m_embedded);
        CHECK(!ported.m_external.empty());
        CHECK(!ported.m_embedded.empty());

        const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");
        for (const auto& name : WORLD_PAIRS)
            CheckSameAsStock(MaterialIn<IW4::AssetMaterial>(*loaded, name), MaterialIn<IW4::AssetMaterial>(*underpass, name));
        for (const auto& name : WORLD_LAYOUT_PAIRS)
            CheckWorldLayout(MaterialIn<IW4::AssetMaterial>(*loaded, name), MaterialIn<IW4::AssetMaterial>(*underpass, name));

        std::vector<const IW4::Material*> materials;
        for (const auto& name : WorldNames())
        {
            const auto& material = MaterialIn<IW4::AssetMaterial>(*loaded, name);
            materials.emplace_back(&material);
            CHECK(material.info.drawSurf.packed == 0u);
            CHECK((material.info.gameFlags & porting::iw3_iw4::BAKED_PRIMARY_LIGHT_GAME_FLAG) != 0);
            CheckRendererLightmaps(material);
            CHECK(FogTypesOf(*loaded, name) == 3);
        }
        CheckSharedDependencies(materials);
    }

    TEST_CASE("Stock IW4 world materials port to their IW3 stock counterparts", "[porting][iw4][iw3][material][world][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto ported = PortWorldAssets<IW4::AssetMaterial>(
            GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "mp_underpass", {"code_post_gfx_mp", "common_mp", "mp_vacant"}, WorldNames());
        const auto& loaded = ported.m_zone;
        CAPTURE(ported.m_external, ported.m_embedded);
        CHECK(!ported.m_external.empty());
        CHECK(!ported.m_embedded.empty());

        const auto vacant = LoadZone("OAT_IW3_PATH", "mp_vacant");
        for (const auto& name : WORLD_PAIRS)
            CheckSameAsStock(MaterialIn<IW3::AssetMaterial>(*loaded, name), MaterialIn<IW3::AssetMaterial>(*vacant, name));
        for (const auto& name : WORLD_LAYOUT_PAIRS)
            CheckWorldLayout(MaterialIn<IW3::AssetMaterial>(*loaded, name), MaterialIn<IW3::AssetMaterial>(*vacant, name));

        std::vector<const IW3::Material*> materials;
        for (const auto& name : WorldNames())
        {
            const auto& material = MaterialIn<IW3::AssetMaterial>(*loaded, name);
            materials.emplace_back(&material);
            CHECK(material.info.drawSurf.packed == 0u);
            CHECK(MaterialIn<IW3::AssetMaterial>(*vacant, name).info.drawSurf.packed != 0u);
            CheckRendererLightmaps(material);

            const auto* family = porting::iw3_iw4::FindIw3LitFamily(material.techniqueSet->name);
            REQUIRE(family);
            const auto properties = porting::iw3_iw4::RecoverLit(material, *material.techniqueSet, *family);
            REQUIRE(properties);
            const auto requirements = porting::iw3_iw4::Iw3WorldRequirements(*material.techniqueSet, *properties);
            CHECK(requirements.m_primary_lightmap);
            CHECK(requirements.m_secondary_lightmap);
            CHECK(requirements.m_baked_primary_light);
            CHECK(!requirements.m_fog_types);
        }
        CheckSharedDependencies(materials);
    }

    TEST_CASE("Stock IW4 world materials of every fog configuration port to IW3", "[porting][iw4][iw3][material][world][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<std::tuple<std::string, std::string, unsigned char>> cases{
            {"mp_rust",      "wc/me_metal_rust_02", 1},
            {"mp_boneyard",  "wc/metal_gray_trim",  2},
            {"mp_underpass", WORLD_PAIRS.front(),   3},
        };
        for (const auto& [zone, name, fogTypes] : cases)
        {
            CAPTURE(zone, name);
            const auto source = LoadZone("OAT_IW4_PATH", zone);
            const auto& material = MaterialIn<IW4::AssetMaterial>(*source, name);
            const auto* family = porting::iw3_iw4::FindIw4LitFamily(material.techniqueSet->name);
            REQUIRE(family);
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> zones{source.get()};
            for (const auto& dependency : DependencyZones(zone))
            {
                dependencies.emplace_back(LoadZone("OAT_IW4_PATH", dependency));
                zones.emplace_back(dependencies.back().get());
            }
            const porting::AssetLookup lookup = [&zones](const asset_type_t type, const std::string& assetName) -> const XAssetInfoGeneric*
            {
                for (const auto* candidate : zones)
                {
                    const auto* asset = candidate->m_pools.GetAsset(type, assetName);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                return nullptr;
            };
            const auto found = porting::iw3_iw4::Iw4FogTypes(*material.techniqueSet, lookup);
            REQUIRE(found);
            CHECK(*found == fogTypes);

            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", zone, {"code_post_gfx_mp", "common_mp", "mp_vacant"}, {name}, [](const Zone&) {});
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, name);
            CHECK(TechsetOf(ported) == "wc_l_sm_r0c0n0s0");
            CHECK(ported.info.gameFlags == 0x52);
            CHECK(ported.info.sortKey == 4);
        }
    }

    TEST_CASE("The destination stock decides the fog configuration of an IW4 world technique set", "[porting][iw3][iw4][material][world][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto& name = WORLD_PAIRS.front();
        const std::vector<std::pair<std::string, unsigned char>> cases{
            {"mp_rust",      1},
            {"mp_boneyard",  2},
            {"mp_underpass", 3},
        };
        for (const auto& [zone, fogTypes] : cases)
        {
            CAPTURE(zone);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_vacant", {"code_post_gfx_mp", "common_mp", zone}, {name}, [](const Zone&) {});
            CHECK(FogTypesOf(*loaded, name) == fogTypes);

            const auto& techset = *MaterialIn<IW4::AssetMaterial>(*loaded, name).techniqueSet;
            REQUIRE(techset.techniques[IW4::TECHNIQUE_LIT]);
            REQUIRE(techset.techniques[IW4::TECHNIQUE_LIT_DFOG]);
            CHECK(std::string_view(techset.techniques[IW4::TECHNIQUE_LIT]->name).contains("dfog") == (fogTypes == 2));
            CHECK(std::string_view(techset.techniques[IW4::TECHNIQUE_LIT_DFOG]->name).contains("dfog") == ((fogTypes & 2) != 0));
        }
    }

    TEST_CASE("Destination stocks with world technique sets that suit no common world are refused", "[porting][iw3][iw4][material][world][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto vacant = LoadZone("OAT_IW3_PATH", "mp_vacant");
        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");
        const auto rust = LoadZone("OAT_IW4_PATH", "mp_rust");
        const auto boneyard = LoadZone("OAT_IW4_PATH", "mp_boneyard");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*vacant, {commonMp.get(), codePostGfxMp.get()}, resources.get());
        {
            Destination destination(GameId::IW4, "Narrowed");
            porting::AssetPorter porter(
                scope, destination.m_context, porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get(), underpass.get(), rust.get()}));
            const auto result = porter.Port<IW3::AssetMaterial>(WORLD_PAIRS.front());
            CHECK(result.has_value());
        }
        {
            Destination destination(GameId::IW4, "Refused");
            porting::AssetPorter porter(
                scope, destination.m_context, porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get(), rust.get(), boneyard.get()}));
            const auto result = porter.Port<IW3::AssetMaterial>(WORLD_PAIRS.front());
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(
                R"(the destination stock holds technique sets "wc_l_sm_r0c0n0s0" built for different world fog types (fog types 1 in zone "mp_rust", fog types 2 in zone "mp_boneyard"), and no world suits all of them, so the one the zone would use is ambiguous)"));
            CHECK(!destination.m_zone->IsValid());
        }
    }

    TEST_CASE("World and model technique sets with the same material arguments don't stand in for each other",
              "[porting][iw3][iw4][material][world][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        {
            const auto vacant = LoadZone("OAT_IW3_PATH", "mp_vacant");
            const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
            const auto* world = vacant->m_pools.GetAsset<IW3::AssetTechniqueSet>("wc_l_sm_r0c0n0s0");
            const auto* model = commonMp->m_pools.GetAsset<IW3::AssetTechniqueSet>("mc_l_sm_r0c0n0s0");
            REQUIRE(world);
            REQUIRE(model);
            const auto* worldFamily = porting::iw3_iw4::FindIw3LitFamily("wc_l_sm_r0c0n0s0");
            const auto* modelFamily = porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_r0c0n0s0");
            REQUIRE(worldFamily);
            REQUIRE(modelFamily);
            CHECK(!porting::iw3_iw4::CheckLitTechset(*world->Asset(), *worldFamily));

            const auto asWorld = porting::iw3_iw4::CheckLitTechset(*model->Asset(), *worldFamily);
            REQUIRE(asWorld);
            CHECK(asWorld->contains("doesn't sample the secondary lightmap that lights world surfaces"));
            const auto asModel = porting::iw3_iw4::CheckLitTechset(*world->Asset(), *modelFamily);
            REQUIRE(asModel);
            CHECK(asModel->contains("samples a lightmap, which models don't have"));
        }

        {
            const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");
            const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
            const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
            const auto lookup = [&underpass, &commonMp, &codePostGfxMp](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
            {
                for (const auto* zone : {underpass.get(), commonMp.get(), codePostGfxMp.get()})
                {
                    const auto* asset = zone->m_pools.GetAsset(type, name);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                return nullptr;
            };
            const auto* world = underpass->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_l_sm_r0c0n0s0");
            const auto* model = commonMp->m_pools.GetAsset<IW4::AssetTechniqueSet>("mc_l_sm_r0c0n0s0");
            REQUIRE(world);
            REQUIRE(model);
            const auto* worldFamily = porting::iw3_iw4::FindIw4LitFamily("wc_l_sm_r0c0n0s0");
            const auto* modelFamily = porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_r0c0n0s0");
            REQUIRE(worldFamily);
            REQUIRE(modelFamily);
            CHECK(!porting::iw3_iw4::CheckLitTechset(*world->Asset(), *worldFamily, lookup));

            const auto asWorld = porting::iw3_iw4::CheckLitTechset(*model->Asset(), *worldFamily, lookup);
            REQUIRE(asWorld);
            CHECK(asWorld->contains("doesn't sample the secondary lightmap that lights world surfaces"));
            const auto asModel = porting::iw3_iw4::CheckLitTechset(*world->Asset(), *modelFamily, lookup);
            REQUIRE(asModel);
            CHECK(asModel->contains("samples a lightmap, which models don't have"));
        }
    }

    TEST_CASE("Modified stock IW3 world materials are refused", "[porting][iw3][iw4][material][world][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto vacant = LoadZone("OAT_IW3_PATH", "mp_vacant");
        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw4CodePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw4CommonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");
        const auto stock = porting_test::ComparisonStock({iw4CodePostGfxMp.get(), iw4CommonMp.get(), underpass.get()});

        const auto world = [&vacant](Zone& zone, const std::string& name)
        {
            return CopyMaterial<IW3::AssetMaterial>(zone, IW3::ASSET_TYPE_MATERIAL, *vacant, WORLD_PAIRS.front(), name);
        };

        auto source = CreateSourceZone(GameId::IW3, "ModifiedWorld");
        std::vector<std::pair<std::string, std::string>> cases;

        world(*source, "wc/world_unlit_flag")->info.gameFlags = 0x50;
        cases.emplace_back("wc/world_unlit_flag", "its game flags 0x50 are none of 0x52, 0x12, with or without the no-marks flag 0x4");

        world(*source, "wc/world_alpha_flag")->info.gameFlags = 0x92;
        cases.emplace_back("wc/world_alpha_flag", "its game flags 0x92 are none of 0x52, 0x12, with or without the no-marks flag 0x4");

        world(*source, "wc/world_translucent_sort")->info.sortKey = 43;
        cases.emplace_back("wc/world_translucent_sort", "its sort key 43 is not the opaque one, 4, the window inside one, 38, nor a decal one");

        auto* offset = world(*source, "wc/world_offset");
        for (auto i = 0u; i < offset->stateBitsCount; i++)
        {
            auto& bits1 = offset->stateBitsTable[i].loadBits.raw[1];
            if ((bits1 & 0x30u) == 0u)
                bits1 |= 0x10u;
        }
        cases.emplace_back("wc/world_offset", "it has a polygon offset but its sort key 4 is not a decal one");

        world(*source, "mc/world_named_as_model");
        cases.emplace_back("mc/world_named_as_model", "its name lacks the wc/ prefix that selects the world variant of its technique set");

        auto* atlas = world(*source, "wc/world_atlas");
        atlas->info.textureAtlasRowCount = 2;
        cases.emplace_back("wc/world_atlas", "it has a texture atlas");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, {vacant.get(), commonMp.get(), codePostGfxMp.get()}, resources.get());
        for (const auto& [name, error] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW4, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW3::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
        }

        auto* techset = vacant->m_pools.GetAsset<IW3::AssetTechniqueSet>("wc_l_sm_r0c0n0s0")->Asset();
        const auto* model = commonMp->m_pools.GetAsset<IW3::AssetTechniqueSet>("mc_l_sm_r0c0n0s0")->Asset();
        std::ranges::copy(model->techniques, techset->techniques);
        world(*source, "wc/world_model_techset");
        Destination destination(GameId::IW4, "Refused");
        porting::AssetPorter porter(scope, destination.m_context, stock);
        const auto result = porter.Port<IW3::AssetMaterial>("wc/world_model_techset");
        REQUIRE(!result);
        CAPTURE(result.error());
        CHECK(result.error().contains(R"(its technique set "wc_l_sm_r0c0n0s0" is not the stock one: its technique)"));
        CHECK(result.error().contains("doesn't sample the secondary lightmap that lights world surfaces"));
    }

    TEST_CASE("Stock IW4 world materials outside the rules are refused", "[porting][iw4][iw3][material][world][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto underpass = LoadZone("OAT_IW4_PATH", "mp_underpass");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto iw3CodePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto iw3CommonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto vacant = LoadZone("OAT_IW3_PATH", "mp_vacant");

        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
        const porting::SourceScope scope(*underpass, {commonMp.get(), codePostGfxMp.get()}, resources.get());
        const std::vector<std::tuple<std::string, std::string, std::vector<const Zone*>>> cases{
            {"wc/asphalt_wet_road",
             R"(its technique set "wc_l_sm_r0c0n0s0p0" has no IW3 counterpart yet)",             {iw3CodePostGfxMp.get(), iw3CommonMp.get(), vacant.get()}},
            {WORLD_PAIRS.front(),
             R"(no zone of the destination stock contains IW3 techniqueset "wc_l_sm_r0c0n0s0")", {iw3CodePostGfxMp.get(), iw3CommonMp.get()}              },
        };
        for (const auto& [name, error, zones] : cases)
        {
            CAPTURE(name);
            Destination destination(GameId::IW3, "Refused");
            porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(zones));
            const auto result = porter.Port<IW4::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
        }
    }
} // namespace
