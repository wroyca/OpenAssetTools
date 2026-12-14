#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/Material/PixelShaderOutput.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace stock_material_test;

namespace
{
    constexpr std::uint32_t SAMPLER_MIP_FIELD = 0x18u;
    constexpr int D3DFMT_DXT1 = 0x31545844;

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

    unsigned char SamplerOf(const auto& texture)
    {
        unsigned char state;
        std::memcpy(&state, &texture.samplerState, 1);
        return state;
    }

    template<typename Material_t> void CheckSky(const Material_t& ported, const Material_t& stock)
    {
        CAPTURE(ported.info.name);
        CheckStates(ported, stock);
        CheckLayout(ported, stock);
        CHECK(ported.info.sortKey == stock.info.sortKey);
        CHECK(ported.info.gameFlags == stock.info.gameFlags);
        CHECK(ported.info.drawSurf.packed == 0u);
        REQUIRE(ported.textureCount == 1);
        CHECK((SamplerOf(ported.textureTable[0]) & ~SAMPLER_MIP_FIELD) == (SamplerOf(stock.textureTable[0]) & ~SAMPLER_MIP_FIELD));
        REQUIRE(ported.textureTable[0].u.image);
        CHECK(ported.textureTable[0].u.image->mapType == 5);
        CHECK(std::string(ported.textureTable[0].u.image->name) == stock.textureTable[0].u.image->name);
        for (const auto* technique : ported.techniqueSet->techniques)
        {
            if (!technique)
                continue;
            for (auto p = 0u; p < technique->passCount; p++)
                CHECK(technique->passArray[p].customSamplerFlags == 0);
        }
    }

    template<typename Image_t> void CheckSkyImage(const Image_t& image)
    {
        CAPTURE(image.name);
        CHECK(image.mapType == 5);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->format == D3DFMT_DXT1);
        CHECK(image.texture.loadDef->resourceSize == 0);
    }

    void CheckSameCubePayload(const std::vector<unsigned char>& source,
                              const std::size_t sourceHeader,
                              const std::vector<unsigned char>& written,
                              const std::size_t writtenHeader)
    {
        REQUIRE(source.size() - sourceHeader == written.size() - writtenHeader);
        const std::span sourcePayload(source.data() + sourceHeader, source.size() - sourceHeader);
        const std::span writtenPayload(written.data() + writtenHeader, written.size() - writtenHeader);
        CHECK(std::ranges::equal(sourcePayload, writtenPayload));

        const auto face = sourcePayload.size() / 6u;
        std::set<std::vector<unsigned char>> faces;
        for (auto f = 0u; f < 6u; f++)
            faces.emplace(sourcePayload.begin() + static_cast<std::ptrdiff_t>(f * face), sourcePayload.begin() + static_cast<std::ptrdiff_t>((f + 1u) * face));
        CHECK(faces.size() == 6u);
    }

    struct SkyPair
    {
        std::string m_iw3_zone;
        std::string m_iw4_zone;
        std::string m_name;
    };

    const std::vector<SkyPair> SKY_PAIRS{
        {"mp_crash",    "mp_nightshift", "wc/sky_mp_crash"   },
        {"scoutsniper", "so_ghillies",   "wc/sky_scoutsniper"},
        {"hunted",      "co_hunted",     "wc/sky_hunted"     },
    };

    TEST_CASE("Stock IW3 sky materials port to their IW4 stock counterparts", "[porting][iw3][iw4][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : SKY_PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto loaded = PortStockAssets<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", pair.m_iw3_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw4_zone}, {pair.m_name}, [](Zone&) {});
            const auto stock = LoadZone("OAT_IW4_PATH", pair.m_iw4_zone);
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*loaded, pair.m_name);
            const auto& stockMaterial = MaterialIn<IW4::AssetMaterial>(*stock, pair.m_name);
            CheckSky(ported, stockMaterial);
            CHECK(ported.textureTable[0].u.image->semantic == stockMaterial.textureTable[0].u.image->semantic);
            CHECK(ported.textureTable[0].u.image->category == stockMaterial.textureTable[0].u.image->category);
            CHECK(ported.textureTable[0].u.image->useSrgbReads == stockMaterial.textureTable[0].u.image->useSrgbReads);
            CheckSkyImage(*ported.textureTable[0].u.image);

            const auto* family = porting::iw3_iw4::FindIw4LitFamily("wc_sky");
            REQUIRE(family);
            const auto properties = porting::iw3_iw4::RecoverLit(ported, *ported.techniqueSet, *family);
            REQUIRE(properties);
            CHECK(properties->m_sort == porting::iw3_iw4::LitSort::SKY);
            CHECK(properties->m_no_marks);
            const auto requirements = porting::iw3_iw4::Iw4WorldRequirements(*ported.techniqueSet, *properties, material_test::ZoneLookup(*loaded));
            REQUIRE(requirements);
            CHECK(!requirements->m_primary_lightmap);
            CHECK(!requirements->m_secondary_lightmap);
            CHECK(!requirements->m_reflection_probe);
            CHECK(!requirements->m_baked_primary_light);
            CHECK(requirements->m_fog_types == 1);
            CHECK(requirements->m_accepted_fog_types == porting::iw3_iw4::ALL_WORLD_FOG_TYPES);
        }
    }

    TEST_CASE("Stock IW4 sky materials port to their IW3 stock counterparts", "[porting][iw4][iw3][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : SKY_PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto loaded = PortStockAssets<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", pair.m_iw4_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw3_zone}, {pair.m_name}, [](Zone&) {});
            const auto stock = LoadZone("OAT_IW3_PATH", pair.m_iw3_zone);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*loaded, pair.m_name);
            const auto& stockMaterial = MaterialIn<IW3::AssetMaterial>(*stock, pair.m_name);
            CheckSky(ported, stockMaterial);
            CHECK(ported.textureTable[0].u.image->semantic == stockMaterial.textureTable[0].u.image->semantic);
            CHECK(ported.textureTable[0].u.image->category == stockMaterial.textureTable[0].u.image->category);
            CheckSkyImage(*ported.textureTable[0].u.image);

            const auto* family = porting::iw3_iw4::FindIw3LitFamily("wc_sky");
            REQUIRE(family);
            const auto properties = porting::iw3_iw4::RecoverLit(ported, *ported.techniqueSet, *family);
            REQUIRE(properties);
            const auto requirements = porting::iw3_iw4::Iw3WorldRequirements(*ported.techniqueSet, *properties);
            CHECK(!requirements.m_primary_lightmap);
            CHECK(!requirements.m_baked_primary_light);
            CHECK(!requirements.m_fog_types);
        }
    }

    TEST_CASE("Sky cube maps keep their faces when ported", "[porting][iw3][iw4][material][world][sky][iwi][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        {
            const auto port = PortStockAssetsWithIwd<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_crash", {"code_post_gfx_mp", "common_mp", "mp_brecourt"}, {"wc/sky_mp_crash"}, [](Zone&) {});
            const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
            const auto source = ReadAll(*resources, "images/mp_crash_ft.iwi");
            const auto written = ReadAll(*port.m_iwd, "images/mp_crash_ft.iwi");
            REQUIRE(source[3] == 6);
            REQUIRE(written[3] == 8);
            CHECK((source[5] & 0x04) != 0);
            std::uint32_t flags;
            std::memcpy(&flags, written.data() + 4, sizeof(flags));
            CHECK((flags & 0x30000u) == 0x10000u);
            CHECK((flags & 0x2u) != 0u);
            CHECK(written[8] == source[4]);
            CheckSameCubePayload(source, 28, written, 32);
        }
        {
            const auto port = PortStockAssetsWithIwd<IW4::AssetMaterial>(GameId::IW3,
                                                                         "OAT_IW4_PATH",
                                                                         "OAT_IW3_PATH",
                                                                         "mp_brecourt",
                                                                         {"code_post_gfx_mp", "common_mp", "mp_crash"},
                                                                         {"wc/sky_mp_brecourt"},
                                                                         [](Zone&) {});
            const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
            const auto source = ReadAll(*resources, "images/sky_mp_brecourt_ft.iwi");
            const auto written = ReadAll(*port.m_iwd, "images/sky_mp_brecourt_ft.iwi");
            REQUIRE(source[3] == 8);
            REQUIRE(written[3] == 6);
            CHECK((written[5] & 0x04) != 0);
            CheckSameCubePayload(source, 32, written, 28);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*port.m_zone, "wc/sky_mp_brecourt");
            CHECK(ported.info.sortKey == 5);
            CHECK(ported.info.gameFlags == 0x0c);
            CHECK(ported.cameraRegion == IW3::CAMERA_REGION_LIT);
            CheckSkyImage(*ported.textureTable[0].u.image);
        }
    }

    TEST_CASE("Sky materials that share an image share its port", "[porting][iw3][iw4][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto loaded = PortStockAssets<IW3::AssetMaterial>(GameId::IW4,
                                                                "OAT_IW3_PATH",
                                                                "OAT_IW4_PATH",
                                                                "mp_citystreets",
                                                                {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                                                                {"wc/sky_armada", "wc/sky_armada_copy"},
                                                                [](Zone& source)
                                                                {
                                                                    CopyMaterial<IW3::AssetMaterial>(
                                                                        source, IW3::ASSET_TYPE_MATERIAL, source, "wc/sky_armada", "wc/sky_armada_copy");
                                                                });
        const auto& first = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/sky_armada");
        const auto& second = MaterialIn<IW4::AssetMaterial>(*loaded, "wc/sky_armada_copy");
        REQUIRE(first.textureTable[0].u.image);
        CHECK(first.textureTable[0].u.image == second.textureTable[0].u.image);
        CHECK(std::string(first.textureTable[0].u.image->name) == "fallujah_ft");
        CHECK(loaded->m_pools.GetAsset<IW4::AssetImage>("fallujah_ft"));
    }

    TEST_CASE("Sky technique sets suit every world fog configuration", "[porting][iw3][iw4][material][world][sky][fog][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto crash = LoadZone("OAT_IW3_PATH", "mp_crash");
        const auto bloc = LoadZone("OAT_IW3_PATH", "mp_bloc");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_bloc"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto source = CreateSourceZone(GameId::IW3, "SkyFog");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *bloc, "wc/me_plaster_01", "wc/me_plaster_01");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *crash, "wc/sky_mp_crash", "wc/sky_mp_crash");
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(bloc.get());
        scopeZones.emplace_back(crash.get());

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto boneyard = LoadZone("OAT_IW4_PATH", "mp_boneyard");
        const auto rust = LoadZone("OAT_IW4_PATH", "mp_rust");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, scopeZones, resources.get());

        for (const auto& order : std::vector<std::vector<std::string>>{
                 {"wc/me_plaster_01", "wc/sky_mp_crash" },
                 {"wc/sky_mp_crash",  "wc/me_plaster_01"},
        })
        {
            CAPTURE(order);
            Destination destination(GameId::IW4, "SkyFog");
            porting::AssetPorter porter(
                scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), boneyard.get(), rust.get(), brecourt.get()}));
            for (const auto& name : order)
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

    TEST_CASE("Sky technique sets that sample the color map as another texture type are refused", "[porting][iw3][iw4][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto lookup = ZonesLookup({brecourt.get(), commonMp.get(), codePostGfxMp.get()});
        const auto* family = porting::iw3_iw4::FindIw4LitFamily("wc_sky");
        REQUIRE(family);
        const auto& stockSet = *brecourt->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_sky")->Asset();
        CHECK(!porting::iw3_iw4::CheckLitTechset(stockSet, *family, lookup));

        const auto unlit = porting::iw3_iw4::CheckLitTechset(*brecourt->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_unlit_add_lin")->Asset(), *family, lookup);
        REQUIRE(unlit);

        std::vector<std::vector<unsigned>> programs;
        std::vector<IW4::MaterialPixelShader> shaders;
        std::vector<IW4::MaterialTechnique> techniques;
        shaders.reserve(IW4::TECHNIQUE_COUNT);
        techniques.reserve(IW4::TECHNIQUE_COUNT);
        programs.reserve(IW4::TECHNIQUE_COUNT);
        auto patched = stockSet;
        std::vector<std::pair<const IW4::MaterialTechnique*, IW4::MaterialTechnique*>> copies;
        for (auto& technique : patched.techniques)
        {
            if (!technique)
                continue;
            const auto existing = std::ranges::find(copies, technique, &std::pair<const IW4::MaterialTechnique*, IW4::MaterialTechnique*>::first);
            if (existing != copies.end())
            {
                technique = existing->second;
                continue;
            }
            REQUIRE(technique->passCount == 1);
            auto copy = *technique;
            const auto* shader = copy.passArray[0].pixelShader;
            if (shader->name && shader->name[0] == ',')
                shader = static_cast<const IW4::MaterialPixelShader*>(lookup(IW4::ASSET_TYPE_PIXELSHADER, shader->name + 1)->m_ptr);
            const auto& loadDef = shader->prog.loadDef;
            auto& program = programs.emplace_back(loadDef.program, loadDef.program + loadDef.programSize);
            for (auto i = 1u; i + 2u < program.size(); i++)
            {
                if ((program[i] & 0xffffu) == 31u && ((program[i] >> 24) & 0xfu) == 2u && ((program[i + 2] >> 28) & 7u) == 2u
                    && ((program[i + 2] >> 11) & 3u) == 1u)
                    program[i + 1] = (program[i + 1] & ~(0xfu << 27)) | (porting::iw3_iw4::SAMPLER_TEXTURE_2D << 27);
            }
            auto& patchedShader = shaders.emplace_back(*shader);
            patchedShader.name = "sky_2d";
            patchedShader.prog.loadDef.program = program.data();
            copy.passArray[0].pixelShader = &patchedShader;
            auto& stored = techniques.emplace_back(copy);
            copies.emplace_back(technique, &stored);
            technique = &stored;
        }
        CHECK(*porting::iw3_iw4::SamplerTextureType(programs.front(), 4) == porting::iw3_iw4::SAMPLER_TEXTURE_2D);

        const auto refused = porting::iw3_iw4::CheckLitTechset(patched, *family, lookup);
        REQUIRE(refused);
        CHECK(refused->contains("samples the color map as texture type 2 in pass 0, while a sky samples a cube map"));
    }

    TEST_CASE("Unsupported sky material configurations and missing destination sets are refused", "[porting][iw3][iw4][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto crash = LoadZone("OAT_IW3_PATH", "mp_crash");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_crash"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(crash.get());

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");

        const auto* flat = crash->m_pools.GetAsset<IW3::AssetImage>("ch_concretewall02_col");
        const std::vector<std::tuple<std::function<void(IW3::Material&, Zone&)>, std::vector<const Zone*>, std::string>> cases{
            {[](IW3::Material& material,     Zone&)
             {
                 material.info.gameFlags = 0x04;
             },     {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its game flags 0x4 are not 0x8, with or without the no-marks flag 0x4"                                                                                                       },
            {[](IW3::Material& material,     Zone&)
             {
                 material.info.sortKey = 6;
             },     {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its sort key 6 is not the sky one, 5"                                                                                                                                        },
            {[flat](IW3::Material& material, Zone& zone)
             {
                 auto* textures = zone.Memory().Alloc<IW3::MaterialTextureDef>(1);
                 textures[0] = material.textureTable[0];
                 textures[0].u.image = flat ? const_cast<IW3::GfxImage*>(flat->Asset()) : nullptr;
                 material.textureTable = textures;
             }, {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             R"(its color map "ch_concretewall02_col" has mapType 3, while a sky samples a cube map)"                                                                                      },
            {[](IW3::Material&,              Zone&) {},     {codePostGfxMp.get(), commonMp.get()},                 R"(no zone of the destination stock contains IW4 techniqueset "wc_sky")"},
        };
        REQUIRE(flat);
        for (const auto& [modify, stock, error] : cases)
        {
            CAPTURE(error);
            auto source = CreateSourceZone(GameId::IW3, "SkyRefusals");
            modify(*CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *crash, "wc/sky_mp_crash", "wc/sky_mp_crash"), *source);
            const porting::SourceScope scope(*source, scopeZones, resources.get());
            Destination destination(GameId::IW4, "SkyRefused");
            porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(stock));
            const auto result = porter.Port<IW3::AssetMaterial>("wc/sky_mp_crash");
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
        }
    }

    TEST_CASE("IW4 skies whose image carries an intensity alpha are refused", "[porting][iw4][iw3][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto invasion = LoadZone("OAT_IW4_PATH", "invasion");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("invasion"))
            dependencies.emplace_back(LoadZone("OAT_IW4_PATH", dependency));
        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto crash = LoadZone("OAT_IW3_PATH", "mp_crash");
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
        const porting::SourceScope scope(*invasion, Pointers(dependencies), resources.get());
        Destination destination(GameId::IW3, "SkyAlpha");
        porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), crash.get()}));
        const auto result = porter.Port<IW4::AssetMaterial>("wc/sky_invasion");
        REQUIRE(!result);
        CAPTURE(result.error());
        CHECK(result.error().contains(R"(its color map "invasion_ft" has alpha below 1, which IW4's sky shader multiplies into the color and IW3's ignores)"));
        CHECK(!destination.m_zone->IsValid());
    }

    TEST_CASE("Sky images of any format port when their alpha is opaque", "[porting][iw3][iw4][material][world][sky][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto crash = LoadZone("OAT_IW3_PATH", "mp_crash");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_crash"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(crash.get());
        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");

        for (const auto alpha : {0xffu, 0x80u})
        {
            CAPTURE(alpha);
            auto source = CreateSourceZone(GameId::IW3, "SkyDxt5");
            auto* material = CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *crash, "wc/sky_mp_crash", "wc/sky_mp_crash");
            auto& memory = source->Memory();

            constexpr auto blockSize = 16u;
            constexpr auto faceCount = 6u;
            auto* loadDef = static_cast<IW3::GfxImageLoadDef*>(memory.AllocRaw(offsetof(IW3::GfxImageLoadDef, data) + blockSize * faceCount));
            loadDef->levelCount = 1;
            loadDef->flags = 0x06;
            loadDef->dimensions[0] = 4;
            loadDef->dimensions[1] = 4;
            loadDef->dimensions[2] = 1;
            loadDef->format = 0x35545844;
            loadDef->resourceSize = blockSize * faceCount;
            for (auto face = 0u; face < faceCount; face++)
            {
                auto* block = reinterpret_cast<unsigned char*>(loadDef->data) + face * blockSize;
                std::memset(block, 0, blockSize);
                block[0] = static_cast<unsigned char>(alpha);
                block[1] = static_cast<unsigned char>(alpha);
                block[8] = static_cast<unsigned char>(0x1fu * (face + 1u));
            }

            auto* image = memory.Alloc<IW3::GfxImage>();
            *image = *material->textureTable[0].u.image;
            image->name = memory.Dup("sky_dxt5_test");
            image->width = 4;
            image->height = 4;
            image->depth = 1;
            image->texture.loadDef = loadDef;
            auto* imageInfo = source->m_pools.AddAsset(IW3::ASSET_TYPE_IMAGE, "sky_dxt5_test", image, {}, {}, {});
            source->m_pools.GetAsset<IW3::AssetMaterial>("wc/sky_mp_crash")->m_dependencies.emplace_back(imageInfo);

            auto* textures = memory.Alloc<IW3::MaterialTextureDef>(1);
            textures[0] = material->textureTable[0];
            textures[0].u.image = image;
            material->textureTable = textures;

            const porting::SourceScope scope(*source, scopeZones, resources.get());
            Destination destination(GameId::IW4, "SkyDxt5");
            porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), brecourt.get()}));
            const auto result = porter.Port<IW3::AssetMaterial>("wc/sky_mp_crash");
            if (alpha == 0xffu)
            {
                REQUIRE(result);
                const auto& ported = *static_cast<const IW4::Material*>((*result)->m_ptr);
                REQUIRE(ported.textureTable[0].u.image);
                CHECK(std::string(ported.textureTable[0].u.image->name) == "sky_dxt5_test");
                CHECK(ported.textureTable[0].u.image->texture.loadDef->format == 0x35545844);
                CHECK(destination.m_zone->IsValid());
            }
            else
            {
                REQUIRE(!result);
                CAPTURE(result.error());
                CHECK(result.error().contains(R"(its color map "sky_dxt5_test" has alpha below 1)"));
                CHECK(!destination.m_zone->IsValid());
            }
        }
    }
} // namespace
