#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/ColorSpace.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/Material/PixelShaderOutput.h"
#include "Game/IW3IW4/WaterTransfer.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"
#include "Utils/MemoryManager.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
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
    constexpr int D3DFMT_L8 = 50;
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

    template<typename Material_t> auto WaterOf(const Material_t& material) -> decltype(material.textureTable[0].u.water)
    {
        for (auto i = 0u; i < material.textureCount; i++)
        {
            if (material.textureTable[i].semantic == porting::iw3_iw4::WATER_MAP_SEMANTIC)
                return material.textureTable[i].u.water;
        }
        return nullptr;
    }

    template<typename Material_t> std::array<float, 4> ConstantOf(const Material_t& material, const unsigned hash)
    {
        for (auto i = 0u; i < material.constantCount; i++)
        {
            if (material.constantTable[i].nameHash == hash)
            {
                const auto& literal = material.constantTable[i].literal;
                return {literal.x, literal.y, literal.z, literal.w};
            }
        }
        FAIL(std::format("the material has no constant {:#x}", hash));
        return {};
    }

    template<typename Water_t> std::vector<std::pair<float, float>> SpectrumOf(const Water_t& water)
    {
        const auto count = static_cast<size_t>(water.M) * static_cast<size_t>(water.N);
        std::vector<std::pair<float, float>> spectrum;
        for (auto i = 0uz; i < count; i++)
        {
            if constexpr (requires { water.H0; })
                spectrum.emplace_back(water.H0[i].real, water.H0[i].imag);
            else
                spectrum.emplace_back(water.H0Part0[i], water.H0Part1[i]);
        }
        return spectrum;
    }

    template<typename Water_t> std::vector<float> DispersionOf(const Water_t& water)
    {
        return {water.wTerm, water.wTerm + static_cast<size_t>(water.M) * static_cast<size_t>(water.N)};
    }

    template<typename WaterA_t, typename WaterB_t> void CheckSameParameters(const WaterA_t& a, const WaterB_t& b)
    {
        CHECK(a.M == b.M);
        CHECK(a.N == b.N);
        CHECK(a.Lx == b.Lx);
        CHECK(a.Lz == b.Lz);
        CHECK(a.gravity == b.gravity);
        CHECK(a.windvel == b.windvel);
        CHECK(a.winddir[0] == b.winddir[0]);
        CHECK(a.winddir[1] == b.winddir[1]);
        CHECK(a.amplitude == b.amplitude);
    }

    template<typename WaterA_t, typename WaterB_t> void CheckSameSpectrum(const WaterA_t& a, const WaterB_t& b)
    {
        CHECK(SpectrumOf(a) == SpectrumOf(b));
        CHECK(DispersionOf(a) == DispersionOf(b));
    }

    template<typename WaterA_t, typename WaterB_t> void CheckRegeneratedSpectrum(const WaterA_t& a, const WaterB_t& b)
    {
        const auto first = SpectrumOf(a);
        const auto second = SpectrumOf(b);
        REQUIRE(first.size() == second.size());
        auto scale = 0.0f;
        auto difference = 0.0f;
        for (auto i = 0uz; i < first.size(); i++)
        {
            scale = std::max({scale, std::abs(first[i].first), std::abs(first[i].second)});
            difference = std::max({difference, std::abs(first[i].first - second[i].first), std::abs(first[i].second - second[i].second)});
        }
        CHECK(scale > 0.0f);
        CHECK(difference <= scale * 1e-6f);
    }

    template<typename Image_t> void CheckWaterImage(const Image_t& image, const Image_t& stock, const int size)
    {
        CAPTURE(image.name);
        CHECK(static_cast<int>(image.mapType) == 3);
        CHECK(static_cast<int>(image.category) == 5);
        CHECK(image.semantic == stock.semantic);
        CHECK(image.width == static_cast<unsigned>(size));
        CHECK(image.height == static_cast<unsigned>(size));
        CHECK(image.depth == 1);
        CHECK(image.cardMemory.platform[0] == stock.cardMemory.platform[0]);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->format == D3DFMT_L8);
        CHECK(image.texture.loadDef->levelCount == 0);
        CHECK(image.texture.loadDef->flags == 0);
        CHECK(image.texture.loadDef->resourceSize == 0);
    }

    void CheckClose(const std::array<float, 4>& actual, const std::array<float, 4>& expected, const float tolerance)
    {
        for (auto i = 0u; i < 4u; i++)
        {
            CAPTURE(i, actual[i], expected[i]);
            CHECK(std::abs(actual[i] - expected[i]) <= tolerance);
        }
    }

    struct SyntheticWater
    {
        std::vector<IW3::complex_s> m_spectrum;
        std::vector<float> m_dispersion;
        IW3::GfxImageLoadDef m_load_def;
        IW3::GfxImage m_image;
        IW3::water_t m_water;
    };

    std::unique_ptr<SyntheticWater> MakeWater(const int m, const int n)
    {
        auto synthetic = std::make_unique<SyntheticWater>();
        const auto count = static_cast<size_t>(m) * static_cast<size_t>(n);
        for (auto i = 0uz; i < count; i++)
        {
            synthetic->m_spectrum.emplace_back(IW3::complex_s{.real = 1000.0f + static_cast<float>(i) * 1.5f, .imag = -7.0f - static_cast<float>(i) * 0.25f});
            synthetic->m_dispersion.emplace_back(0.5f + static_cast<float>(i) * 0.125f);
        }

        synthetic->m_load_def = {};
        synthetic->m_load_def.dimensions[0] = static_cast<uint16_t>(m);
        synthetic->m_load_def.dimensions[1] = static_cast<uint16_t>(n);
        synthetic->m_load_def.dimensions[2] = 1;
        synthetic->m_load_def.format = D3DFMT_L8;

        synthetic->m_image = {};
        synthetic->m_image.name = "watersetup_test";
        synthetic->m_image.mapType = static_cast<decltype(synthetic->m_image.mapType)>(3);
        synthetic->m_image.semantic = 11;
        synthetic->m_image.category = 5;
        synthetic->m_image.width = static_cast<uint16_t>(m);
        synthetic->m_image.height = static_cast<uint16_t>(n);
        synthetic->m_image.depth = 1;
        synthetic->m_image.texture.loadDef = &synthetic->m_load_def;

        synthetic->m_water = {};
        synthetic->m_water.writable.floatTime = 3.5f;
        synthetic->m_water.H0 = synthetic->m_spectrum.data();
        synthetic->m_water.wTerm = synthetic->m_dispersion.data();
        synthetic->m_water.M = m;
        synthetic->m_water.N = n;
        synthetic->m_water.Lx = 24.0f;
        synthetic->m_water.Lz = 32.0f;
        synthetic->m_water.gravity = 800.0f;
        synthetic->m_water.windvel = 64.0f;
        synthetic->m_water.winddir[0] = 0.6f;
        synthetic->m_water.winddir[1] = 0.8f;
        synthetic->m_water.amplitude = 0.04f;
        synthetic->m_water.codeConstant[0] = 1.0f;
        synthetic->m_water.codeConstant[1] = 2.0f;
        synthetic->m_water.codeConstant[2] = 3.0f;
        synthetic->m_water.codeConstant[3] = 4.0f;
        synthetic->m_water.image = &synthetic->m_image;
        return synthetic;
    }

    TEST_CASE("Water spectra keep every value at its frequency index", "[porting][iw3][iw4][material][world][water]")
    {
        for (const auto size : {4, 32, 64})
        {
            CAPTURE(size);
            const auto source = MakeWater(size, size);
            REQUIRE(!porting::iw3_iw4::CheckWater(source->m_water));

            MemoryManager memory;
            IW4::GfxImage iw4Image{};
            const auto* iw4 = porting::iw3_iw4::BuildWater(memory, source->m_water, &iw4Image);
            CheckSameParameters(*iw4, source->m_water);
            CheckSameSpectrum(*iw4, source->m_water);
            CHECK(iw4->image == &iw4Image);
            CHECK(iw4->writable.floatTime == 0.0f);
            CHECK(std::ranges::all_of(iw4->codeConstant,
                                      [](const float value)
                                      {
                                          return value == 0.0f;
                                      }));

            const auto row = 1;
            const auto column = 2;
            const auto index = row * size + column;
            CHECK(iw4->H0Part0[index] == 1000.0f + static_cast<float>(index) * 1.5f);
            CHECK(iw4->H0Part1[index] == -7.0f - static_cast<float>(index) * 0.25f);
            CHECK(iw4->H0Part0[index] != iw4->H0Part0[column * size + row]);

            IW3::GfxImage iw3Image{};
            const auto* back = porting::iw3_iw4::BuildWater(memory, *iw4, &iw3Image);
            CheckSameParameters(*back, source->m_water);
            CHECK(std::memcmp(back->H0, source->m_spectrum.data(), source->m_spectrum.size() * sizeof(IW3::complex_s)) == 0);
            CHECK(DispersionOf(*back) == source->m_dispersion);
            CHECK(back->image == &iw3Image);
        }
    }

    TEST_CASE("Malformed water structures are refused", "[porting][iw3][iw4][material][world][water]")
    {
        const std::vector<std::tuple<std::function<void(SyntheticWater&)>, std::string>> cases{
            {[](SyntheticWater& water)
             {
                 water.m_water.N = 16;
                 water.m_image.height = 16;
             }, "its water grid is 8x16, but both engines transpose the grid by its row length alone"           },
            {[](SyntheticWater& water)
             {
                 water.m_water.M = 12;
                 water.m_water.N = 12;
             }, "its water grid size 12 is not a power of two from 4 to 64"                                     },
            {[](SyntheticWater& water)
             {
                 water.m_water.M = 2;
                 water.m_water.N = 2;
             }, "its water grid size 2 is not a power of two from 4 to 64"                                      },
            {[](SyntheticWater& water)
             {
                 water.m_water.M = 128;
                 water.m_water.N = 128;
             }, "its water grid size 128 is not a power of two from 4 to 64"                                    },
            {[](SyntheticWater& water)
             {
                 water.m_water.H0 = nullptr;
             }, "its water has no initial wave spectrum"                                                        },
            {[](SyntheticWater& water)
             {
                 water.m_water.wTerm = nullptr;
             }, "its water has no dispersion term"                                                              },
            {[](SyntheticWater& water)
             {
                 water.m_water.image = nullptr;
             }, "its water has no image"                                                                        },
            {[](SyntheticWater& water)
             {
                 water.m_image.width = 16;
             }, R"(its water image "watersetup_test" is not the empty 8x8 L8 water image with a full mip chain)"},
            {[](SyntheticWater& water)
             {
                 water.m_load_def.format = D3DFMT_DXT1;
             }, R"(its water image "watersetup_test" is not the empty 8x8 L8 water image)"                      },
            {[](SyntheticWater& water)
             {
                 water.m_load_def.resourceSize = 64;
             }, R"(its water image "watersetup_test" is not the empty 8x8 L8 water image)"                      },
            {[](SyntheticWater& water)
             {
                 water.m_load_def.levelCount = 1;
                 water.m_load_def.flags = 2;
             }, R"(its water image "watersetup_test" is not the empty 8x8 L8 water image)"                      },
            {[](SyntheticWater& water)
             {
                 water.m_image.category = 0;
             }, R"(its water image "watersetup_test" is not the empty 8x8 L8 water image)"                      },
            {[](SyntheticWater& water)
             {
                 water.m_image.texture.loadDef = nullptr;
             }, R"(its water image "watersetup_test" has no load definition)"                                   },
        };

        for (const auto& [modify, error] : cases)
        {
            CAPTURE(error);
            const auto water = MakeWater(8, 8);
            modify(*water);
            const auto refused = porting::iw3_iw4::CheckWater(water->m_water);
            REQUIRE(refused);
            CHECK(refused->contains(error));
        }

        const auto source = MakeWater(8, 8);
        MemoryManager memory;
        IW4::GfxImageLoadDef loadDef{};
        loadDef.format = D3DFMT_L8;
        IW4::GfxImage image{};
        image.name = "watersetup_test";
        image.mapType = 3;
        image.category = 5;
        image.width = 8;
        image.height = 8;
        image.depth = 1;
        image.texture.loadDef = &loadDef;
        auto* iw4 = porting::iw3_iw4::BuildWater(memory, source->m_water, &image);
        CHECK(!porting::iw3_iw4::CheckWater(*iw4));
        iw4->H0Part1 = nullptr;
        const auto refused = porting::iw3_iw4::CheckWater(*iw4);
        REQUIRE(refused);
        CHECK(refused->contains("its water has no initial wave spectrum"));
    }

    TEST_CASE("Water structures are shared only when their simulation is the same", "[porting][iw3][iw4][material][world][water]")
    {
        const auto source = MakeWater(8, 8);
        MemoryManager memory;
        IW4::GfxImage image{};
        IW4::GfxImage otherImage{};
        auto* first = porting::iw3_iw4::BuildWater(memory, source->m_water, &image);
        auto* same = porting::iw3_iw4::BuildWater(memory, source->m_water, &image);
        auto* otherImageWater = porting::iw3_iw4::BuildWater(memory, source->m_water, &otherImage);
        auto* otherSpectrum = porting::iw3_iw4::BuildWater(memory, source->m_water, &image);
        otherSpectrum->H0Part1[5] += 1.0f;

        porting::iw3_iw4::WaterShares<IW4::water_t> shares;
        CHECK(shares.Share(first) == first);
        CHECK(shares.Share(same) == first);
        CHECK(shares.Share(otherImageWater) == otherImageWater);
        CHECK(shares.Share(otherSpectrum) == otherSpectrum);
    }

    struct WaterPair
    {
        std::string m_iw3_zone;
        std::string m_iw4_zone;
        std::string m_name;
        bool m_same_spectrum;
    };

    const std::vector<WaterPair> WATER_PAIRS{
        {"bog_a",    "dcburning",   "wc/night_water",           true },
        {"airlift",  "roadkill",    "wc/day_water_mud",         true },
        {"ambush",   "mp_quarry",   "wc/water_chechnya_puddle", true },
        {"jeepride", "mp_highrise", "wc/_default_water",        false},
    };

    TEST_CASE("Stock IW3 water materials port to IW4", "[porting][iw3][iw4][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : WATER_PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto port = PortStockAssetsWithIwd<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", pair.m_iw3_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw4_zone}, {pair.m_name}, [](Zone&) {});
            const auto source = LoadZone("OAT_IW3_PATH", pair.m_iw3_zone);
            const auto stock = LoadZone("OAT_IW4_PATH", pair.m_iw4_zone);
            const auto& ported = MaterialIn<IW4::AssetMaterial>(*port.m_zone, pair.m_name);
            const auto& sourceMaterial = MaterialIn<IW3::AssetMaterial>(*source, pair.m_name);
            const auto& stockMaterial = MaterialIn<IW4::AssetMaterial>(*stock, pair.m_name);

            CheckStates(ported, stockMaterial);
            CheckLayout(ported, stockMaterial);
            CHECK(ported.info.sortKey == stockMaterial.info.sortKey);
            CHECK(ported.info.gameFlags == stockMaterial.info.gameFlags);

            const auto sourceEnv = ConstantOf(sourceMaterial, porting::iw3_iw4::ENV_MAP_PARMS_HASH);
            CHECK(ConstantOf(ported, porting::iw3_iw4::ENV_MAP_PARMS_HASH) == std::array{sourceEnv[0], sourceEnv[1], sourceEnv[2], 2.5f});
            CheckClose(ConstantOf(ported, porting::iw3_iw4::WATER_COLOR_HASH), ConstantOf(stockMaterial, porting::iw3_iw4::WATER_COLOR_HASH), 2e-6f);

            const auto* water = WaterOf(ported);
            const auto* sourceWater = WaterOf(sourceMaterial);
            const auto* stockWater = WaterOf(stockMaterial);
            REQUIRE(water);
            REQUIRE(sourceWater);
            REQUIRE(stockWater);
            CheckSameParameters(*water, *sourceWater);
            CheckSameParameters(*water, *stockWater);
            CheckSameSpectrum(*water, *sourceWater);
            if (pair.m_same_spectrum)
                CheckRegeneratedSpectrum(*water, *stockWater);
            CHECK(water->writable.floatTime == 0.0f);

            REQUIRE(water->image);
            CHECK(std::string(water->image->name) == sourceWater->image->name);
            CheckWaterImage(*water->image, *stockWater->image, sourceWater->M);
            const auto* registered = port.m_zone->m_pools.GetAsset<IW4::AssetImage>(sourceWater->image->name);
            REQUIRE(registered);
            CHECK(registered->Asset() == water->image);
            CHECK((!port.m_iwd || !port.m_iwd->Open(std::format("images/{}.iwi", sourceWater->image->name)).IsOpen()));

            const auto properties = porting::iw3_iw4::RecoverLit(ported, *ported.techniqueSet, porting::iw3_iw4::FindIw4LitFamilies("wc_water"));
            REQUIRE(properties);
            const auto requirements = porting::iw3_iw4::Iw4WorldRequirements(*ported.techniqueSet, *properties, material_test::ZoneLookup(*port.m_zone));
            REQUIRE(requirements);
            CHECK(requirements->m_reflection_probe);
            CHECK(!requirements->m_primary_lightmap);
            CHECK(!requirements->m_secondary_lightmap);
            CHECK(!requirements->m_baked_primary_light);
            REQUIRE(requirements->m_fog_types);
            CHECK(requirements->m_accepted_fog_types == porting::iw3_iw4::AcceptedWorldFogTypes(*properties->m_family, *requirements->m_fog_types));
        }
    }

    TEST_CASE("Stock IW4 water materials port to IW3", "[porting][iw4][iw3][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& pair : WATER_PAIRS)
        {
            CAPTURE(pair.m_name);
            const auto port = PortStockAssetsWithIwd<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", pair.m_iw4_zone, {"code_post_gfx_mp", "common_mp", pair.m_iw3_zone}, {pair.m_name}, [](Zone&) {});
            const auto source = LoadZone("OAT_IW4_PATH", pair.m_iw4_zone);
            const auto stock = LoadZone("OAT_IW3_PATH", pair.m_iw3_zone);
            const auto& ported = MaterialIn<IW3::AssetMaterial>(*port.m_zone, pair.m_name);
            const auto& sourceMaterial = MaterialIn<IW4::AssetMaterial>(*source, pair.m_name);
            const auto& stockMaterial = MaterialIn<IW3::AssetMaterial>(*stock, pair.m_name);

            CheckStates(ported, stockMaterial);
            CheckLayout(ported, stockMaterial);
            CHECK(ported.info.sortKey == stockMaterial.info.sortKey);
            CHECK(ported.info.gameFlags == stockMaterial.info.gameFlags);

            const auto sourceEnv = ConstantOf(sourceMaterial, porting::iw3_iw4::ENV_MAP_PARMS_HASH);
            CHECK(ConstantOf(ported, porting::iw3_iw4::ENV_MAP_PARMS_HASH) == std::array{sourceEnv[0], sourceEnv[1], sourceEnv[2], 2.5f});
            CheckClose(ConstantOf(ported, porting::iw3_iw4::WATER_COLOR_HASH), ConstantOf(stockMaterial, porting::iw3_iw4::WATER_COLOR_HASH), 1e-5f);

            const auto* water = WaterOf(ported);
            const auto* sourceWater = WaterOf(sourceMaterial);
            const auto* stockWater = WaterOf(stockMaterial);
            REQUIRE(water);
            REQUIRE(sourceWater);
            REQUIRE(stockWater);
            CheckSameParameters(*water, *sourceWater);
            CheckSameParameters(*water, *stockWater);
            CheckSameSpectrum(*water, *sourceWater);
            if (pair.m_same_spectrum)
                CheckRegeneratedSpectrum(*water, *stockWater);
            CHECK(water->writable.floatTime == 0.0f);

            REQUIRE(water->image);
            CHECK(std::string(water->image->name) == sourceWater->image->name);
            CheckWaterImage(*water->image, *stockWater->image, sourceWater->M);
            const auto* registered = port.m_zone->m_pools.GetAsset<IW3::AssetImage>(sourceWater->image->name);
            REQUIRE(registered);
            CHECK(registered->Asset() == water->image);
            CHECK((!port.m_iwd || !port.m_iwd->Open(std::format("images/{}.iwi", sourceWater->image->name)).IsOpen()));

            const auto properties = porting::iw3_iw4::RecoverLit(ported, *ported.techniqueSet, porting::iw3_iw4::FindIw3LitFamilies("wc_water"));
            REQUIRE(properties);
            const auto requirements = porting::iw3_iw4::Iw3WorldRequirements(*ported.techniqueSet, *properties);
            CHECK(requirements.m_reflection_probe);
            CHECK(!requirements.m_primary_lightmap);
            CHECK(!requirements.m_secondary_lightmap);
        }
    }

    template<typename MaterialAsset_t> std::pair<std::string, std::string> SharedWaterPair(const Zone& zone)
    {
        std::vector<std::pair<const void*, std::string>> waters;
        for (const auto* asset : zone.m_pools.template PoolAssets<MaterialAsset_t>())
        {
            if (asset->IsReference())
                continue;
            if (const auto* water = WaterOf(*asset->Asset()))
            {
                const auto existing = std::ranges::find(waters, static_cast<const void*>(water), &std::pair<const void*, std::string>::first);
                if (existing != waters.end())
                    return {existing->second, asset->m_name};
                waters.emplace_back(water, asset->m_name);
            }
        }
        FAIL("the zone has no shared water");
        return {};
    }

    TEST_CASE("Materials sharing a water simulation share it when ported", "[porting][iw3][iw4][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        {
            const auto [first, second] = SharedWaterPair<IW3::AssetMaterial>(*LoadZone("OAT_IW3_PATH", "mp_cargoship"));
            CAPTURE(first, second);
            const auto port = PortStockAssetsWithIwd<IW3::AssetMaterial>(
                GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", "mp_cargoship", {"code_post_gfx_mp", "common_mp", "mp_brecourt"}, {first, second}, [](Zone&) {});
            const auto* a = WaterOf(MaterialIn<IW4::AssetMaterial>(*port.m_zone, first));
            const auto* b = WaterOf(MaterialIn<IW4::AssetMaterial>(*port.m_zone, second));
            REQUIRE(a);
            CHECK(a == b);
        }
        {
            const auto [first, second] = SharedWaterPair<IW4::AssetMaterial>(*LoadZone("OAT_IW4_PATH", "mp_estate"));
            CAPTURE(first, second);
            const auto port = PortStockAssetsWithIwd<IW4::AssetMaterial>(
                GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", "mp_estate", {"code_post_gfx_mp", "common_mp", "mp_cargoship"}, {first, second}, [](Zone&) {});
            const auto* a = WaterOf(MaterialIn<IW3::AssetMaterial>(*port.m_zone, first));
            const auto* b = WaterOf(MaterialIn<IW3::AssetMaterial>(*port.m_zone, second));
            REQUIRE(a);
            CHECK(a == b);
        }
    }

    TEST_CASE("Water narrows the destination to the worlds its technique set suits", "[porting][iw3][iw4][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto backlot = LoadZone("OAT_IW3_PATH", "mp_backlot");
        const auto crash = LoadZone("OAT_IW3_PATH", "mp_crash");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_backlot"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto source = CreateSourceZone(GameId::IW3, "WaterFog");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *backlot, "wc/day_water_mud", "wc/day_water_mud");
        CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *crash, "wc/sky_mp_crash", "wc/sky_mp_crash");
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(backlot.get());
        scopeZones.emplace_back(crash.get());
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        const porting::SourceScope scope(*source, scopeZones, resources.get());

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto quarry = LoadZone("OAT_IW4_PATH", "mp_quarry");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto boneyard = LoadZone("OAT_IW4_PATH", "boneyard");

        for (const auto& [stockZone, accepted] : std::vector<std::pair<const Zone*, unsigned>>{
                 {quarry.get(),   1u << 1u                             },
                 {brecourt.get(), porting::iw3_iw4::ALL_WORLD_FOG_TYPES},
        })
        {
            for (const auto& order : std::vector<std::vector<std::string>>{
                     {"wc/day_water_mud", "wc/sky_mp_crash" },
                     {"wc/sky_mp_crash",  "wc/day_water_mud"},
            })
            {
                CAPTURE(stockZone->m_name, order);
                Destination destination(GameId::IW4, "WaterFog");
                porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), stockZone}));
                for (const auto& name : order)
                {
                    CAPTURE(name);
                    const auto result = porter.Port<IW3::AssetMaterial>(name);
                    CHECK(result.has_value());
                    if (!result)
                        UNSCOPED_INFO(result.error());
                }
                CHECK(destination.m_zone->IsValid());

                const auto* ported = destination.m_zone->m_pools.GetAsset<IW4::AssetMaterial>("wc/day_water_mud");
                REQUIRE(ported);
                const auto properties =
                    porting::iw3_iw4::RecoverLit(*ported->Asset(), *ported->Asset()->techniqueSet, porting::iw3_iw4::FindIw4LitFamilies("wc_water"));
                REQUIRE(properties);
                const auto requirements = porting::iw3_iw4::Iw4WorldRequirements(
                    *ported->Asset()->techniqueSet, *properties, ZonesLookup({stockZone, commonMp.get(), codePostGfxMp.get()}));
                REQUIRE(requirements);
                CHECK(requirements->m_accepted_fog_types == accepted);
            }
        }

        Destination destination(GameId::IW4, "WaterFogConflict");
        porting::AssetPorter porter(
            scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), quarry.get(), boneyard.get()}));
        const auto result = porter.Port<IW3::AssetMaterial>("wc/day_water_mud");
        REQUIRE(!result);
        CAPTURE(result.error());
        CHECK(result.error().contains(R"(the destination stock holds technique sets "wc_water" built for different world fog types)"));
    }

    std::vector<std::vector<unsigned>> PatchSampler(IW4::MaterialTechniqueSet& patched,
                                                    std::vector<IW4::MaterialPixelShader>& shaders,
                                                    std::vector<IW4::MaterialTechnique>& techniques,
                                                    std::vector<IW4::MaterialPass>& passes,
                                                    const porting::AssetLookup& lookup,
                                                    const unsigned reg,
                                                    const unsigned type)
    {
        std::vector<std::vector<unsigned>> programs;
        programs.reserve(IW4::TECHNIQUE_COUNT);
        shaders.reserve(IW4::TECHNIQUE_COUNT);
        techniques.reserve(IW4::TECHNIQUE_COUNT);
        passes.reserve(IW4::TECHNIQUE_COUNT);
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
                    && ((program[i + 2] >> 11) & 3u) == 1u && (program[i + 2] & 0x7ffu) == reg)
                    program[i + 1] = (program[i + 1] & ~(0xfu << 27)) | (type << 27);
            }
            auto& patchedShader = shaders.emplace_back(*shader);
            patchedShader.name = "water_patched";
            patchedShader.prog.loadDef.program = program.data();
            auto& pass = passes.emplace_back(copy.passArray[0]);
            pass.pixelShader = &patchedShader;
            auto& stored = techniques.emplace_back(copy);
            stored.passArray[0] = pass;
            copies.emplace_back(technique, &stored);
            technique = &stored;
        }
        return programs;
    }

    TEST_CASE("Water technique sets that sample the water map or the probe as another texture type are refused",
              "[porting][iw3][iw4][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto lookup = ZonesLookup({brecourt.get(), commonMp.get(), codePostGfxMp.get()});
        const auto* family = porting::iw3_iw4::FindIw4LitFamily("wc_water");
        REQUIRE(family);
        const auto& stockSet = *brecourt->m_pools.GetAsset<IW4::AssetTechniqueSet>("wc_water")->Asset();
        CHECK(!porting::iw3_iw4::CheckLitTechset(stockSet, *family, lookup));

        for (const auto& [reg, type, error] : std::vector<std::tuple<unsigned, unsigned, std::string>>{
                 {4u, porting::iw3_iw4::SAMPLER_TEXTURE_CUBE, "samples the water map as texture type 3 in pass 0, while the water image is a 2D height map"},
                 {1u, porting::iw3_iw4::SAMPLER_TEXTURE_2D,   "samples the reflection probe as texture type 2 in pass 0, while the probe is a cube map"    },
        })
        {
            CAPTURE(reg, type);
            auto patched = stockSet;
            std::vector<IW4::MaterialPixelShader> shaders;
            std::vector<IW4::MaterialTechnique> techniques;
            std::vector<IW4::MaterialPass> passes;
            const auto programs = PatchSampler(patched, shaders, techniques, passes, lookup, reg, type);
            REQUIRE(!programs.empty());
            const auto refused = porting::iw3_iw4::CheckLitTechset(patched, *family, lookup);
            REQUIRE(refused);
            CHECK(refused->contains(error));
        }
    }

    TEST_CASE("Unsupported water material configurations and missing destination sets are refused", "[porting][iw3][iw4][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto backlot = LoadZone("OAT_IW3_PATH", "mp_backlot");
        std::vector<std::unique_ptr<Zone>> dependencies;
        for (const auto& dependency : DependencyZones("mp_backlot"))
            dependencies.emplace_back(LoadZone("OAT_IW3_PATH", dependency));
        auto scopeZones = Pointers(dependencies);
        scopeZones.emplace_back(backlot.get());

        const auto codePostGfxMp = LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW4_PATH", "common_mp");
        const auto brecourt = LoadZone("OAT_IW4_PATH", "mp_brecourt");
        const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");

        const std::vector<std::tuple<std::function<void(IW3::Material&, Zone&)>, std::vector<const Zone*>, std::string>> cases{
            {[](IW3::Material& material, Zone&)
             {
                 material.info.sortKey = 6;
             }, {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its sort key 6"                                                                                                                                                            },
            {[](IW3::Material& material, Zone&)
             {
                 material.info.gameFlags = 0x04;
             }, {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its game flags 0x4 are not 0x10"                                                                                                                                           },
            {[](IW3::Material& material, Zone&)
             {
                 material.constantTable[1].literal.w = 0.5f;
             }, {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its waterColor alpha 0.5 is not the 1 the water template writes"                                                                                                           },
            {[](IW3::Material& material, Zone&)
             {
                 material.constantTable[0].literal.w = 1.0f;
             }, {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its envMapParms w 1 is not the sun intensity 2.5 the water template writes"                                                                                                },
            {[](IW3::Material& material, Zone& zone)
             {
                 auto* textures = zone.Memory().Alloc<IW3::MaterialTextureDef>(material.textureCount);
                 std::memcpy(textures, material.textureTable, sizeof(*textures) * material.textureCount);
                 for (auto i = 0u; i < material.textureCount; i++)
                 {
                     if (textures[i].semantic != porting::iw3_iw4::WATER_MAP_SEMANTIC)
                         continue;
                     auto* water = zone.Memory().Alloc<IW3::water_t>();
                     *water = *textures[i].u.water;
                     water->M = 48;
                     water->N = 48;
                     textures[i].u.water = water;
                 }
                 material.textureTable = textures;
             }, {codePostGfxMp.get(), commonMp.get(), brecourt.get()},
             "its water map could not be ported: its water grid size 48 is not a power of two"                                                                                           },
            {[](IW3::Material&,          Zone&) {},     {codePostGfxMp.get(), commonMp.get()},                 R"(no zone of the destination stock contains IW4 techniqueset "wc_water")"},
        };
        for (const auto& [modify, stock, error] : cases)
        {
            CAPTURE(error);
            auto source = CreateSourceZone(GameId::IW3, "WaterRefusals");
            modify(*CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *backlot, "wc/day_water_mud", "wc/day_water_mud"), *source);
            const porting::SourceScope scope(*source, scopeZones, resources.get());
            Destination destination(GameId::IW4, "WaterRefused");
            porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock(stock));
            const auto result = porter.Port<IW3::AssetMaterial>("wc/day_water_mud");
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
        }
    }

    TEST_CASE("IW4 water with an unpaired sort key or on models is refused", "[porting][iw4][iw3][material][world][water][stockzones]")
    {
        if (!HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto codePostGfxMp = LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        const auto commonMp = LoadZone("OAT_IW3_PATH", "common_mp");
        const auto cargoship = LoadZone("OAT_IW3_PATH", "mp_cargoship");
        for (const auto& [zoneName, name, error] : std::vector<std::tuple<std::string, std::string, std::string>>{
                 {"gulag",     "wc/gulag_sewers", "its sort key 19"                                           },
                 {"mp_favela", "mc/favela_water", R"(its technique set "mc_water" has no IW3 counterpart yet)"},
        })
        {
            CAPTURE(name);
            const auto zone = LoadZone("OAT_IW4_PATH", zoneName);
            std::vector<std::unique_ptr<Zone>> dependencies;
            for (const auto& dependency : DependencyZones(zoneName))
                dependencies.emplace_back(LoadZone("OAT_IW4_PATH", dependency));
            const auto resources = LoadResources(std::filesystem::path(std::getenv("OAT_IW4_PATH")) / "main");
            const porting::SourceScope scope(*zone, Pointers(dependencies), resources.get());
            Destination destination(GameId::IW3, "WaterRefused");
            porting::AssetPorter porter(scope, destination.m_context, porting_test::ComparisonStock({codePostGfxMp.get(), commonMp.get(), cargoship.get()}));
            const auto result = porter.Port<IW4::AssetMaterial>(name);
            REQUIRE(!result);
            CAPTURE(result.error());
            CHECK(result.error().contains(error));
        }
    }
} // namespace
