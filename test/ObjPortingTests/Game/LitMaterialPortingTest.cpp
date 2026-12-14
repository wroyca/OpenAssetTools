#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "LitMaterialTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <cstdlib>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>

using namespace porting_test;
using namespace image_test;
using namespace lit_test;

namespace
{
    ImageSpec LitImageSpec(const unsigned seed, const int semantic)
    {
        ImageSpec spec;
        spec.m_seed = seed;
        spec.m_semantic = semantic;
        return spec;
    }

    std::vector<XAssetInfoGeneric*> AddIW3LitImages(Zone& zone, const std::string& prefix)
    {
        return {
            AddIW3Image(zone, prefix + "_spec", LitImageSpec(1, 8)),
            AddIW3Image(zone, prefix + "_nml", LitImageSpec(2, 5)),
            AddIW3Image(zone, prefix + "_col", LitImageSpec(3, 2)),
        };
    }

    std::vector<XAssetInfoGeneric*> AddIW4LitImages(Zone& zone, const std::string& prefix)
    {
        return {
            AddIW4Image(zone, prefix + "_spec", LitImageSpec(1, 8)),
            AddIW4Image(zone, prefix + "_nml", LitImageSpec(2, 5)),
            AddIW4Image(zone, prefix + "_col", LitImageSpec(3, 2)),
        };
    }

    TEST_CASE("IW3 lit model materials outside the established rules are refused", "[porting][iw3][iw4][material][lit]")
    {
        auto withBits = [](std::vector<Bits> bits, const size_t index, const std::uint32_t bits0, const std::uint32_t bits1)
        {
            bits[index] = {bits0, bits1};
            return bits;
        };

        const auto [name, spec, error] = GENERATE_COPY(
            std::tuple{
                std::string("mc/lit"), LitSpec{.m_sort_key = 16},
                 std::string("its sort key 16 is not the opaque one, 4, nor a decal one")
        },
            std::tuple{std::string("mc/lit"),
                       LitSpec{.m_bits = withBits(
                                   withBits(withBits(withBits(IW3_BITS_CULL_BACK, 0, 0x00128812u, 0x1du), 1, 0x18128812u, 0x1du), 3, 0x18124812u, 0x1du),
                                   4,
                                   0x18128928u,
                                   0xe0040058u),
                               .m_entries = IW3_ENTRIES_CULL_BACK},
                       std::string("it has a polygon offset but its sort key 4 is not a decal one")},
            std::tuple{std::string("mc/lit"), LitSpec{.m_game_flags = 0x30}, std::string("its game flags 0x30 are none of 0x50, 0x10")},
            std::tuple{std::string("mc/lit"), LitSpec{.m_surface_type_bits = 3}, std::string("its surface type bits 0x3 name more than one surface type")},
            std::tuple{std::string("mc/lit"),
                       LitSpec{.m_env_map_parms = {0.8f, 2.0f, 2.5f, 1.0f}},
                       std::string("its envMapParms w 1 is not the 0.625 the material template writes")},
            std::tuple{std::string("mc/lit"),
                       LitSpec{.m_bits = withBits(IW3_BITS_CULL_BACK, 1, 0x1812c812u, 0xdu), .m_entries = IW3_ENTRIES_CULL_BACK},
                       std::string("its render states are not the opaque ones of its technique set with back or no culling")},
            std::tuple{std::string("mc/lit"),
                       LitSpec{.m_bits = withBits(IW3_BITS_CULL_BACK, 1, 0x18128812u, 0x1du), .m_entries = IW3_ENTRIES_CULL_BACK},
                       std::string("its render states are not the opaque ones of its technique set with back or no culling")},
            std::tuple{std::string("mc/lit"),
                       LitSpec{.m_state_flags = STATE_FLAGS_CULL_NONE, .m_state_flags_set = true},
                       std::string("its state flags and camera region are not those the linker derives")},
            std::tuple{std::string("lit"), LitSpec{}, std::string("its name lacks the mc/ prefix that selects the model variant of its technique set")},
            std::tuple{std::string("mc/lit"), LitSpec{.m_specular = false}, std::string("it has 2 textures where its technique set takes 3")},
            std::tuple{std::string("mc/lit"), LitSpec{}, std::string(R"(its technique set "mc_l_sm_r0c0n0s0" is not the stock one: )")});
        CAPTURE(error);

        auto source = CreateSourceZone(GameId::IW3, "LitRefusedSource");
        auto* techset = AddSyntheticLitTechset<IW3::MaterialTechniqueSet, IW3::MaterialTechnique, IW3::MaterialShaderArgument>(
            *source, IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_r0c0n0s0", IW3_ENTRIES_CULL_BACK);
        AddIW3LitMaterial(*source, name, AddIW3LitImages(*source, "lit"), techset, spec);

        Destination destination(GameId::IW4, "LitRefusedIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(!porter.Port<IW3::AssetMaterial>(name));
        CHECK(destination.m_zone->InvalidationReason().starts_with(
            std::format(R"(Could not port IW3 material "{}" of zone "LitRefusedSource": {})", name, error)));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }

    TEST_CASE("IW4 lit model materials outside the established rules are refused", "[porting][iw4][iw3][material][lit]")
    {
        const auto [spec, error] = GENERATE(
            std::pair{
                LitSpec{.m_sort_key = 17},
                std::string("its sort key 17 is not the opaque one, 1, nor a decal one")
        },
            std::pair{LitSpec{.m_surface_type_bits = 1u << 28}, std::string("its surface type 29 has no counterpart")},
            std::pair{LitSpec{.m_state_flags = 123, .m_state_flags_set = true},
                      std::string("its state flags and camera region are not those of its technique set")},
            std::pair{LitSpec{}, std::string(R"(its technique set "mc_l_sm_r0c0n0s0" is not the stock one: )")});
        CAPTURE(error);

        auto source = CreateSourceZone(GameId::IW4, "LitRefusedIW4Source");
        auto* techset = AddSyntheticLitTechset<IW4::MaterialTechniqueSet, IW4::MaterialTechnique, IW4::MaterialShaderArgument>(
            *source, IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_r0c0n0s0", Iw4Entries());
        AddIW4LitMaterial(*source, "mc/lit", AddIW4LitImages(*source, "lit"), techset, spec);

        Destination destination(GameId::IW3, "LitRefusedIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(!porter.Port<IW4::AssetMaterial>("mc/lit"));
        CHECK(destination.m_zone->InvalidationReason().starts_with(
            std::format(R"(Could not port IW4 material "mc/lit" of zone "LitRefusedIW4Source": {})", error)));
    }

    TEST_CASE("The derived lit model state tables are the stock ones", "[porting][iw3][iw4][material][lit]")
    {
        using porting::iw3_iw4::LitCull;
        const auto iw3Back = porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_r0c0n0s0"), LitCull::BACK);
        const auto iw3None = porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_r0c0n0s0"), LitCull::NONE);
        const auto iw4Back = porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_r0c0n0s0"), LitCull::BACK);
        const auto iw4None = porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_r0c0n0s0"), LitCull::NONE);
        CHECK(iw3Back.m_entries == IW3_ENTRIES_CULL_BACK);
        CHECK(iw3Back.m_bits == IW3_BITS_CULL_BACK);
        CHECK(iw3None.m_entries == IW3_ENTRIES_CULL_NONE);
        CHECK(iw3None.m_bits == IW3_BITS_CULL_NONE);
        CHECK(iw4Back.m_entries == Iw4Entries());
        CHECK(iw4Back.m_bits == IW4_BITS_CULL_BACK);
        CHECK(iw4None.m_entries == Iw4Entries());
        CHECK(iw4None.m_bits == IW4_BITS_CULL_NONE);
    }

    struct StockZones
    {
        std::unique_ptr<Zone> m_code_post_gfx_mp;
        std::unique_ptr<Zone> m_common_mp;
    };

    std::optional<StockZones> LoadStock(const char* environmentVariable)
    {
        const auto* root = std::getenv(environmentVariable);
        if (!root)
            return std::nullopt;

        const auto directory = stock_test::fs::path(root) / "zone" / "english";
        return StockZones{stock_test::LoadStockZone(directory, "code_post_gfx_mp"), stock_test::LoadStockZone(directory, "common_mp")};
    }

    template<typename TechsetAsset_t> XAssetInfoGeneric* StockTechset(const StockZones& zones, const std::string& name)
    {
        for (const auto* zone : {zones.m_common_mp.get(), zones.m_code_post_gfx_mp.get()})
        {
            if (auto* techset = zone->m_pools.GetAsset(TechsetAsset_t::EnumEntry, name); techset && !techset->IsReference())
                return techset;
        }
        return nullptr;
    }

    template<typename Material_t>
    void CheckLitMaterial(const Material_t& material,
                          const std::vector<std::string>& images,
                          const std::vector<std::array<float, 4>>& constants,
                          const std::vector<Bits>& bits,
                          const std::vector<unsigned char>& entries,
                          const unsigned char sortKey,
                          const unsigned char stateFlags,
                          const unsigned char cameraRegion,
                          const std::optional<unsigned> detailSemantic = std::nullopt,
                          const unsigned char gameFlags = 0x50)
    {
        CHECK(material.info.gameFlags == gameFlags);
        CHECK(material.info.sortKey == sortKey);
        CHECK(material.info.surfaceTypeBits == 1u << 12);
        CHECK(material.info.drawSurf.packed == 0u);
        CHECK(material.info.hashIndex == 0u);
        CHECK(material.stateFlags == stateFlags);
        CHECK(material.cameraRegion == cameraRegion);

        REQUIRE(material.textureCount == images.size());
        const auto specular = images.size() - (detailSemantic ? 1u : 0u) == 3u;
        auto hashes = specular ? std::vector{SPECULAR_MAP_HASH, NORMAL_MAP_HASH, COLOR_MAP_HASH} : std::vector{NORMAL_MAP_HASH, COLOR_MAP_HASH};
        auto semantics = specular ? std::vector{8u, 5u, 2u} : std::vector{5u, 2u};
        if (detailSemantic)
        {
            hashes.emplace_back(DETAIL_MAP_HASH);
            semantics.emplace_back(*detailSemantic);
        }
        for (auto i = 0u; i < images.size(); i++)
        {
            const auto& texture = material.textureTable[i];
            CHECK(texture.nameHash == hashes[i]);
            CHECK(texture.semantic == semantics[i]);
            unsigned char samplerState;
            std::memcpy(&samplerState, &texture.samplerState, 1);
            CHECK(samplerState == 11);
            REQUIRE(texture.u.image);
            CHECK(std::string(texture.u.image->name) == images[i]);
        }

        REQUIRE(material.constantCount == constants.size());
        for (auto i = 0u; i < constants.size(); i++)
        {
            const auto& literal = material.constantTable[i].literal;
            CHECK(std::array{literal.x, literal.y, literal.z, literal.w} == constants[i]);
        }

        REQUIRE(material.stateBitsCount == bits.size());
        for (auto i = 0u; i < bits.size(); i++)
            CHECK(Bits{material.stateBitsTable[i].loadBits.raw[0], material.stateBitsTable[i].loadBits.raw[1]} == bits[i]);
        CHECK(std::vector<unsigned char>(reinterpret_cast<const unsigned char*>(material.stateBitsEntry),
                                         reinterpret_cast<const unsigned char*>(material.stateBitsEntry) + entries.size())
              == entries);
    }

    void CheckSharedStock(const Zone& destination, const std::vector<std::string>& techsetNames, const std::vector<const Zone*>& stockZones)
    {
        std::map<const XAssetInfoGeneric*, unsigned> users;
        for (const auto& techsetName : techsetNames)
        {
            CAPTURE(techsetName);
            const auto* techset = destination.m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, techsetName);
            REQUIRE(techset);
            CHECK(std::ranges::find(stockZones, techset->m_zone) != stockZones.end());
            for (const auto* dependency : techset->m_dependencies)
            {
                CAPTURE(dependency->m_name);
                CHECK(!dependency->IsReference());
                CHECK(destination.m_pools.GetAsset(dependency->m_type, dependency->m_name) == dependency);
                users[dependency]++;
            }
        }

        CHECK(std::ranges::any_of(users,
                                  [&techsetNames](const auto& user)
                                  {
                                      return user.second == techsetNames.size();
                                  }));
    }

    TEST_CASE("IW3 lit model materials port to IW4 with the stock technique sets", "[porting][iw3][iw4][material][lit][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const porting::DestinationStock stock({iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()});
        Destination destination(GameId::IW4, "LitIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "LitIW3Source");
            const auto images = AddIW3LitImages(*source, "crate");
            auto* full = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0n0s0");
            auto* specular = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0s0");
            auto* plain = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0n0");
            REQUIRE(full);
            REQUIRE(specular);
            REQUIRE(plain);
            AddIW3LitMaterial(*source,
                              "mc/crate",
                              images,
                              full,
                              {
                                  .m_color_tint = {1.0f, 0.75f, 0.5f, 1.0f}
            });
            AddIW3LitMaterial(*source,
                              "mc/crate_twosided",
                              images,
                              specular,
                              {
                                  .m_cull_back = false, .m_env_map_parms = {0.4f, 1.2f, 4.0f, 0.625f}
            });
            AddIW3LitMaterial(*source, "mc/crate_dull", images, plain, {.m_specular = false});

            const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()});
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto* name : {"mc/crate", "mc/crate_twosided", "mc/crate_dull"})
            {
                const auto material = porter.Port<IW3::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();

            CheckSharedStock(*destination.m_zone,
                             {"mc_l_sm_r0c0n0s0", "mc_l_sm_r0c0s0", "mc_l_sm_r0c0n0"},
                             {iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()});
        }
        iw3Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw4Stock.reset();

        const auto lookup = material_test::ZoneLookup(*loadedZone);
        const auto* crate = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/crate");
        const auto* twoSided = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/crate_twosided");
        const auto* dull = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/crate_dull");
        REQUIRE(crate);
        REQUIRE(twoSided);
        REQUIRE(dull);

        CheckLitMaterial(*crate->Asset(),
                         {
                             "crate_spec", "crate_nml", "crate_col"
        },
                         {{0.2f, 0.5f, 2.5f, 2.0f}, {1.0f, 0.75f, 0.5f, 1.0f}},
                         IW4_BITS_CULL_BACK,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE);
        CheckLitMaterial(*twoSided->Asset(),
                         {
                             "crate_spec", "crate_nml", "crate_col"
        },
                         {{0.1f, 0.3f, 4.0f, 2.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW4_BITS_CULL_NONE,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_NONE,
                         IW4::CAMERA_REGION_LIT_OPAQUE);
        CheckLitMaterial(*dull->Asset(),
                         {
                             "crate_nml", "crate_col"
        },
                         {{1.0f, 1.0f, 1.0f, 1.0f}},
                         IW4_BITS_CULL_BACK,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE);

        for (const auto* material : {crate, twoSided, dull})
        {
            const auto& techset = *material->Asset()->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw4LitFamily(techset.name), lookup));
        }
        CHECK(crate->Asset()->textureTable[0].u.image == twoSided->Asset()->textureTable[0].u.image);
    }

    TEST_CASE("IW4 lit model materials port to IW3 with the stock technique sets", "[porting][iw4][iw3][material][lit][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const porting::DestinationStock stock({iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()});
        Destination destination(GameId::IW3, "LitIW3");
        {
            auto source = CreateSourceZone(GameId::IW4, "LitIW4Source");
            const auto images = AddIW4LitImages(*source, "barrel");
            auto* full = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0n0s0");
            auto* plain = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0");
            REQUIRE(full);
            REQUIRE(plain);
            AddIW4LitMaterial(*source,
                              "mc/barrel",
                              images,
                              full,
                              {
                                  .m_cull_back = false, .m_color_tint = {0.5f, 0.5f, 0.5f, 1.0f}
            });
            AddIW4LitMaterial(*source, "mc/barrel_plain", images, plain, {.m_specular = false});

            const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get()});
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto* name : {"mc/barrel", "mc/barrel_plain"})
            {
                const auto material = porter.Port<IW4::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();

            for (const auto* name : {"mc_l_sm_r0c0n0s0", "mc_l_sm_r0c0"})
            {
                const auto* techset = destination.m_zone->m_pools.GetAsset<IW3::AssetTechniqueSet>(name);
                REQUIRE(techset);
                CHECK(techset->Asset() == StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, name)->m_ptr);
                CHECK(techset->m_dependencies.empty());
            }
        }
        iw4Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw3Stock.reset();

        const auto* barrel = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/barrel");
        const auto* plain = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/barrel_plain");
        REQUIRE(barrel);
        REQUIRE(plain);

        CheckLitMaterial(*barrel->Asset(),
                         {
                             "barrel_spec", "barrel_nml", "barrel_col"
        },
                         {{0.8f, 2.0f, 2.5f, 0.625f}, {0.5f, 0.5f, 0.5f, 1.0f}},
                         IW3_BITS_CULL_NONE,
                         IW3_ENTRIES_CULL_NONE,
                         4,
                         STATE_FLAGS_CULL_NONE,
                         IW3::CAMERA_REGION_LIT);
        CheckLitMaterial(*plain->Asset(),
                         {
                             "barrel_nml", "barrel_col"
        },
                         {{1.0f, 1.0f, 1.0f, 1.0f}},
                         IW3_BITS_CULL_BACK,
                         IW3_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT);

        for (const auto* material : {barrel, plain})
        {
            const auto& techset = *material->Asset()->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw3LitFamily(techset.name)));
        }
    }

    TEST_CASE("A stock IW4 lit technique set whose shader stubs don't resolve is refused", "[porting][iw4][iw3][material][lit][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto source = CreateSourceZone(GameId::IW4, "LitStubSource");
        auto* full = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0n0s0");
        REQUIRE(full);
        AddIW4LitMaterial(*source, "mc/barrel", AddIW4LitImages(*source, "barrel"), full);

        Destination destination(GameId::IW3, "LitStubIW3");
        const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock({iw3Stock->m_common_mp.get()}));
        REQUIRE(!porter.Port<IW4::AssetMaterial>("mc/barrel"));
        CHECK(destination.m_zone->InvalidationReason().starts_with(
            R"(Could not port IW4 material "mc/barrel" of zone "LitStubSource": its technique set "mc_l_sm_r0c0n0s0" is not the stock one: )"));
    }

    const std::vector<uint8_t> DXT1_OPAQUE{0x00, 0xf8, 0x1f, 0x00, 0xe4, 0xe4, 0xe4, 0xe4};
    const std::vector<uint8_t> DXT1_PUNCH_THROUGH{0x1f, 0x00, 0x00, 0xf8, 0xe4, 0xe4, 0xe4, 0xff};
    const std::vector<uint8_t> DXT5_OPAQUE{0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00, 0xe4, 0xe4, 0xe4, 0xe4};
    const std::vector<uint8_t> DXT5_MASKED{0xff, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x90, 0x00, 0xf8, 0x1f, 0x00, 0xe4, 0xe4, 0xe4, 0xe4};

    ImageSpec ColorMapSpec(const int format, std::vector<uint8_t> unit)
    {
        ImageSpec spec = LitImageSpec(3, 2);
        spec.m_format = format;
        spec.m_unit = std::move(unit);
        return spec;
    }

    std::unique_ptr<Zone> LoadStockMap(const char* environmentVariable, const std::string& name)
    {
        return stock_test::LoadStockZone(stock_test::fs::path(std::getenv(environmentVariable)) / "zone" / "english", name);
    }

    XAssetInfoGeneric* ZoneTechset(Zone& zone, const asset_type_t type, const std::string& name)
    {
        auto* techset = zone.m_pools.GetAsset(type, name);
        return techset && !techset->IsReference() ? techset : nullptr;
    }

    template<typename Add_t> XAssetInfoGeneric* SharedDetail(Zone& zone, const asset_type_t type, const Add_t& add)
    {
        if (auto* existing = zone.m_pools.GetAsset(type, "shared_dtl"))
            return existing;
        return add();
    }

    std::vector<XAssetInfoGeneric*> AddIW3DetailImages(Zone& zone, const std::string& prefix, const std::vector<uint8_t>& colorUnit)
    {
        return {
            AddIW3Image(zone, prefix + "_spec", LitImageSpec(1, 8)),
            AddIW3Image(zone, prefix + "_nml", LitImageSpec(2, 5)),
            AddIW3Image(zone, prefix + "_col", ColorMapSpec(oat::D3DFMT_DXT1, colorUnit)),
            SharedDetail(zone,
                         IW3::ASSET_TYPE_IMAGE,
                         [&zone]
                         {
                             return AddIW3Image(zone, "shared_dtl", LitImageSpec(4, 2));
                         }),
        };
    }

    std::vector<XAssetInfoGeneric*> AddIW4DetailImages(Zone& zone, const std::string& prefix, const std::vector<uint8_t>& colorUnit)
    {
        return {
            AddIW4Image(zone, prefix + "_spec", LitImageSpec(1, 8)),
            AddIW4Image(zone, prefix + "_nml", LitImageSpec(2, 5)),
            AddIW4Image(zone, prefix + "_col", ColorMapSpec(oat::D3DFMT_DXT5, colorUnit)),
            SharedDetail(zone,
                         IW4::ASSET_TYPE_IMAGE,
                         [&zone]
                         {
                             return AddIW4Image(zone, "shared_dtl", LitImageSpec(4, 3));
                         }),
        };
    }

    TEST_CASE("IW3 detail-mapped lit model materials port to IW4 with the stock technique sets", "[porting][iw3][iw4][material][lit][detail][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const porting::DestinationStock stock({iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()});
        Destination destination(GameId::IW4, "DetailIW4");
        {
            auto overgrown = LoadStockMap("OAT_IW3_PATH", "mp_overgrown");
            auto source = CreateSourceZone(GameId::IW3, "DetailIW3Source");
            const auto hull = AddIW3DetailImages(*source, "hull", DXT1_OPAQUE);
            const auto crate = AddIW3DetailImages(*source, "crate", DXT1_OPAQUE);
            auto* full = ZoneTechset(*overgrown, IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_r0c0d0n0s0");
            auto* normal = ZoneTechset(*overgrown, IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_r0c0d0n0");
            auto* specular = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0d0s0");
            auto* plain = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0d0");
            REQUIRE(full);
            REQUIRE(normal);
            REQUIRE(specular);
            REQUIRE(plain);
            AddIW3LitMaterial(*source,
                              "mc/hull",
                              hull,
                              full,
                              {
                                  .m_color_tint = {1.0f, 0.75f, 0.5f, 1.0f},
                                    .m_detail_scale = std::array{4.0f, 4.0f,  0.0f, 0.0f}
            });
            AddIW3LitMaterial(*source,
                              "mc/hull_fine",
                              hull,
                              specular,
                              {
                                  .m_cull_back = false, .m_env_map_parms = {0.4f, 1.2f, 4.0f, 0.625f},
                                       .m_detail_scale = std::array{2.4f, 1.2f, 0.0f, 0.0f  }
            });
            AddIW3LitMaterial(*source,
                              "mc/crate_plain",
                              crate,
                              plain,
                              {
                                  .m_specular = false, .m_detail_scale = std::array{9.6f, 9.6f, 0.0f, 0.0f}
            });
            AddIW3LitMaterial(*source,
                              "mc/crate_normal",
                              crate,
                              normal,
                              {
                                  .m_specular = false, .m_detail_scale = std::array{1.0f, 1.0f, 0.0f, 0.0f}
            });

            const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get(), overgrown.get()});
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto* name : {"mc/hull", "mc/hull_fine", "mc/crate_plain", "mc/crate_normal"})
            {
                const auto material = porter.Port<IW3::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();

            CheckSharedStock(*destination.m_zone,
                             {"mc_l_sm_r0c0d0n0s0", "mc_l_sm_r0c0d0s0", "mc_l_sm_r0c0d0", "mc_l_sm_r0c0d0n0"},
                             {iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()});
        }
        iw3Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw4Stock.reset();

        const auto lookup = material_test::ZoneLookup(*loadedZone);
        const auto* hull = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/hull");
        const auto* hullFine = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/hull_fine");
        const auto* cratePlain = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/crate_plain");
        const auto* crateNormal = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/crate_normal");
        REQUIRE(hull);
        REQUIRE(hullFine);
        REQUIRE(cratePlain);
        REQUIRE(crateNormal);

        CheckLitMaterial(*hull->Asset(),
                         {
                             "hull_spec", "hull_nml", "hull_col", "shared_dtl"
        },
                         {{4.0f, 4.0f, 0.0f, 0.0f}, {0.2f, 0.5f, 2.5f, 2.0f}, {1.0f, 0.75f, 0.5f, 1.0f}},
                         IW4_BITS_CULL_BACK,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         3u);
        CheckLitMaterial(*hullFine->Asset(),
                         {
                             "hull_spec", "hull_nml", "hull_col", "shared_dtl"
        },
                         {{2.4f, 1.2f, 0.0f, 0.0f}, {0.1f, 0.3f, 4.0f, 2.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW4_BITS_CULL_NONE,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_NONE,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         3u);
        CheckLitMaterial(*cratePlain->Asset(),
                         {
                             "crate_nml", "crate_col", "shared_dtl"
        },
                         {{9.6f, 9.6f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW4_BITS_CULL_BACK,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         3u);
        CheckLitMaterial(*crateNormal->Asset(),
                         {
                             "crate_nml", "crate_col", "shared_dtl"
        },
                         {{1.0f, 1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW4_BITS_CULL_BACK,
                         Iw4Entries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         3u);

        for (const auto* material : {hull, hullFine, cratePlain, crateNormal})
        {
            const auto& techset = *material->Asset()->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw4LitFamily(techset.name), lookup));
        }

        const auto* detail = hull->Asset()->textureTable[3].u.image;
        for (const auto* material : {hullFine, cratePlain, crateNormal})
            CHECK(material->Asset()->textureTable[material->Asset()->textureCount - 1].u.image == detail);
        CHECK(detail->semantic == 2);
        const auto* detailAsset = loadedZone->m_pools.GetAsset<IW4::AssetImage>("shared_dtl");
        REQUIRE(detailAsset);
        CHECK(detailAsset->Asset() == detail);
    }

    TEST_CASE("IW4 detail-mapped lit model materials port to IW3 with the stock technique sets", "[porting][iw4][iw3][material][lit][detail][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto overgrown = LoadStockMap("OAT_IW3_PATH", "mp_overgrown");
        const porting::DestinationStock stock({iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get(), overgrown.get()});
        Destination destination(GameId::IW3, "DetailIW3");
        {
            auto source = CreateSourceZone(GameId::IW4, "DetailIW4Source");
            const auto rifle = AddIW4DetailImages(*source, "rifle", DXT5_OPAQUE);
            const std::vector<std::pair<const char*, LitSpec>> materials{
                {"mc/rifle",          {.m_color_tint = {0.5f, 0.5f, 0.5f, 1.0f}, .m_detail_scale = std::array{9.6f, 9.6f, 0.0f, 0.0f}}},
                {"mc/rifle_specular", {.m_cull_back = false, .m_detail_scale = std::array{3.2f, 1.6f, 0.0f, 0.0f}}                    },
                {"mc/rifle_normal",   {.m_specular = false, .m_detail_scale = std::array{256.0f, 256.0f, 0.0f, 0.0f}}                 },
                {"mc/rifle_plain",    {.m_specular = false, .m_detail_scale = std::array{1.0f, 2.0f, 0.0f, 0.0f}}                     },
            };
            const std::vector<const char*> techsets{"mc_l_sm_r0c0d0n0s0", "mc_l_sm_r0c0d0s0", "mc_l_sm_r0c0d0n0", "mc_l_sm_r0c0d0"};
            for (auto i = 0u; i < materials.size(); i++)
            {
                auto* techset = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, techsets[i]);
                REQUIRE(techset);
                AddIW4LitMaterial(*source, materials[i].first, rifle, techset, materials[i].second);
            }

            const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get()});
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& [name, spec] : materials)
            {
                const auto material = porter.Port<IW4::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();
        }
        iw4Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw3Stock.reset();
        overgrown.reset();

        const auto* rifle = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/rifle");
        const auto* rifleSpecular = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/rifle_specular");
        const auto* rifleNormal = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/rifle_normal");
        const auto* riflePlain = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/rifle_plain");
        REQUIRE(rifle);
        REQUIRE(rifleSpecular);
        REQUIRE(rifleNormal);
        REQUIRE(riflePlain);

        CheckLitMaterial(*rifle->Asset(),
                         {
                             "rifle_spec", "rifle_nml", "rifle_col", "shared_dtl"
        },
                         {{9.6f, 9.6f, 0.0f, 0.0f}, {0.8f, 2.0f, 2.5f, 0.625f}, {0.5f, 0.5f, 0.5f, 1.0f}},
                         IW3_BITS_CULL_BACK,
                         IW3_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT,
                         2u);
        CheckLitMaterial(*rifleSpecular->Asset(),
                         {
                             "rifle_spec", "rifle_nml", "rifle_col", "shared_dtl"
        },
                         {{3.2f, 1.6f, 0.0f, 0.0f}, {0.8f, 2.0f, 2.5f, 0.625f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW3_BITS_CULL_NONE,
                         IW3_ENTRIES_CULL_NONE,
                         4,
                         STATE_FLAGS_CULL_NONE,
                         IW3::CAMERA_REGION_LIT,
                         2u);
        CheckLitMaterial(*rifleNormal->Asset(),
                         {
                             "rifle_nml", "rifle_col", "shared_dtl"
        },
                         {{256.0f, 256.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW3_BITS_CULL_BACK,
                         IW3_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT,
                         2u);
        CheckLitMaterial(*riflePlain->Asset(),
                         {
                             "rifle_nml", "rifle_col", "shared_dtl"
        },
                         {{1.0f, 2.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
                         IW3_BITS_CULL_BACK,
                         IW3_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT,
                         2u);

        for (const auto* material : {rifle, rifleSpecular, rifleNormal, riflePlain})
        {
            const auto& techset = *material->Asset()->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw3LitFamily(techset.name)));
            CHECK(material->Asset()->textureTable[material->Asset()->textureCount - 1].u.image == rifle->Asset()->textureTable[3].u.image);
        }

        const auto* detail = loadedZone->m_pools.GetAsset<IW3::AssetImage>("shared_dtl");
        REQUIRE(detail);
        CHECK(detail->Asset()->semantic == 2);
    }

    TEST_CASE("IW3 detail-mapped lit model materials outside the established rules are refused", "[porting][iw3][iw4][material][lit][detail][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto source = CreateSourceZone(GameId::IW3, "DetailRefusedIW3Source");
        auto* specular = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0d0s0");
        REQUIRE(specular);

        auto colorUnit = DXT1_OPAQUE;
        LitSpec spec{
            .m_detail_scale = std::array{4.0f, 4.0f, 0.0f, 0.0f}
        };
        std::vector<const Zone*> stockZones{iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
        std::unique_ptr<Zone> incompatible;
        std::string expectedError;

        SECTION("color map with punch-through alpha")
        {
            colorUnit = DXT1_PUNCH_THROUGH;
            expectedError = R"(its color map "hull_col" is not opaque, and IW4 masks the detail map by that alpha, which IW3 ignores)";
        }

        SECTION("missing detail map")
        {
            spec.m_detail_texture = false;
            expectedError = "it has 3 textures where its technique set takes 4";
        }

        SECTION("detail scale with z and w")
        {
            spec.m_detail_scale = std::array{4.0f, 4.0f, 1.0f, 0.0f};
            expectedError = "its detailScale z and w (1, 0) are not the zeros the material template writes";
        }

        SECTION("no destination technique set")
        {
            stockZones = {iw4Stock->m_code_post_gfx_mp.get()};
            expectedError = "its technique set could not be resolved";
        }

        SECTION("destination technique set that ignores the detail map")
        {
            const auto* withoutDetail = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0s0");
            REQUIRE(withoutDetail);
            incompatible = CreateSourceZone(GameId::IW4, "DetailIncompatibleIW4");
            auto* renamed = incompatible->Memory().Alloc<IW4::MaterialTechniqueSet>();
            *renamed = *static_cast<const IW4::MaterialTechniqueSet*>(withoutDetail->m_ptr);
            renamed->name = incompatible->Memory().Dup("mc_l_sm_r0c0d0s0");
            incompatible->m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_r0c0d0s0", renamed, withoutDetail->m_dependencies, {}, {});
            stockZones = {incompatible.get(), iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
            expectedError = "none of its techniques samples the material texture 0xeb529b4d";
        }

        AddIW3LitMaterial(*source, "mc/hull", AddIW3DetailImages(*source, "hull", colorUnit), specular, spec);

        Destination destination(GameId::IW4, "DetailRefusedIW4");
        const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
        const auto ported = porter.Port<IW3::AssetMaterial>("mc/hull");
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
    }

    TEST_CASE("IW4 detail-mapped lit model materials outside the established rules are refused", "[porting][iw4][iw3][material][lit][detail][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto source = CreateSourceZone(GameId::IW4, "DetailRefusedIW4Source");
        auto* specular = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0d0s0");
        auto* full = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0d0n0s0");
        REQUIRE(specular);
        REQUIRE(full);

        auto colorUnit = DXT5_OPAQUE;
        auto* techset = specular;
        LitSpec spec{
            .m_detail_scale = std::array{4.0f, 4.0f, 0.0f, 0.0f}
        };
        std::string expectedError;

        SECTION("color map with an alpha mask")
        {
            colorUnit = DXT5_MASKED;
            expectedError = R"(its color map "rifle_col" is not opaque, and IW4 masks the detail map by that alpha, which IW3 can't)";
        }

        SECTION("missing detail map")
        {
            spec.m_detail_texture = false;
            expectedError = "it has 3 textures where its technique set takes 4";
        }

        SECTION("no destination technique set")
        {
            techset = full;
            expectedError = "its technique set could not be resolved";
        }

        AddIW4LitMaterial(*source, "mc/rifle", AddIW4DetailImages(*source, "rifle", colorUnit), techset, spec);

        Destination destination(GameId::IW3, "DetailRefusedIW3");
        const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock({iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()}));
        const auto ported = porter.Port<IW4::AssetMaterial>("mc/rifle");
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
    }

    TEST_CASE("Engine images port as references to the destination's own", "[porting][iw3][iw4][material][lit][builtin][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const bool fromIw3 = GENERATE(true, false);
        CAPTURE(fromIw3);
        auto& sourceStock = fromIw3 ? *iw3Stock : *iw4Stock;
        auto& destinationStock = fromIw3 ? *iw4Stock : *iw3Stock;
        const auto sourceImageType = fromIw3 ? static_cast<asset_type_t>(IW3::ASSET_TYPE_IMAGE) : static_cast<asset_type_t>(IW4::ASSET_TYPE_IMAGE);
        const auto destinationImageType = fromIw3 ? static_cast<asset_type_t>(IW4::ASSET_TYPE_IMAGE) : static_cast<asset_type_t>(IW3::ASSET_TYPE_IMAGE);

        auto* identity = sourceStock.m_code_post_gfx_mp->m_pools.GetAsset(sourceImageType, "$identitynormalmap");
        REQUIRE(identity);
        REQUIRE(!identity->IsReference());

        auto source = CreateSourceZone(fromIw3 ? GameId::IW3 : GameId::IW4, "BuiltinSource");
        std::vector<const Zone*> stockZones{destinationStock.m_code_post_gfx_mp.get(), destinationStock.m_common_mp.get()};
        std::string expectedError;

        SECTION("same pixels") {}

        SECTION("other pixels under the engine's name")
        {
            ImageSpec spec;
            spec.m_width = 1;
            spec.m_height = 1;
            spec.m_mip_maps = false;
            spec.m_seed = 7;
            identity = fromIw3 ? AddIW3Image(*source, "$identitynormalmap", spec) : AddIW4Image(*source, "$identitynormalmap", spec);
            if (fromIw3)
                static_cast<IW3::GfxImage*>(identity->m_ptr)->noPicmip = false;
            else
                static_cast<IW4::GfxImage*>(identity->m_ptr)->noPicmip = false;
            expectedError = "its pixels differ from the converted image's";
        }

        SECTION("no engine image in the destination stock")
        {
            stockZones = {destinationStock.m_common_mp.get()};
            expectedError = R"(no zone of the destination stock contains)";
        }

        std::vector<XAssetInfoGeneric*> images;
        if (fromIw3)
        {
            images = {AddIW3Image(*source, "rock_spec", LitImageSpec(1, 8)), identity, AddIW3Image(*source, "rock_col", LitImageSpec(3, 2))};
            AddIW3LitMaterial(*source, "mc/rock", images, StockTechset<IW3::AssetTechniqueSet>(sourceStock, "mc_l_sm_r0c0s0"));
            AddIW3LitMaterial(*source, "mc/rock_twosided", images, StockTechset<IW3::AssetTechniqueSet>(sourceStock, "mc_l_sm_r0c0s0"), {.m_cull_back = false});
        }
        else
        {
            images = {AddIW4Image(*source, "rock_spec", LitImageSpec(1, 8)), identity, AddIW4Image(*source, "rock_col", LitImageSpec(3, 2))};
            AddIW4LitMaterial(*source, "mc/rock", images, StockTechset<IW4::AssetTechniqueSet>(sourceStock, "mc_l_sm_r0c0s0"));
            AddIW4LitMaterial(*source, "mc/rock_twosided", images, StockTechset<IW4::AssetTechniqueSet>(sourceStock, "mc_l_sm_r0c0s0"), {.m_cull_back = false});
        }

        Destination destination(fromIw3 ? GameId::IW4 : GameId::IW3, "mod", true);
        {
            const porting::SourceScope scope(*source, {sourceStock.m_common_mp.get(), sourceStock.m_code_post_gfx_mp.get()});
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
            for (const auto* name : {"mc/rock", "mc/rock_twosided"})
            {
                const auto material = fromIw3 ? porter.Port<IW3::AssetMaterial>(name) : porter.Port<IW4::AssetMaterial>(name);
                if (!expectedError.empty())
                {
                    REQUIRE(!material);
                    CAPTURE(material.error());
                    CHECK(material.error().find(expectedError) != std::string::npos);
                    return;
                }
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();
        }

        CHECK(!destination.m_zone->m_pools.GetAsset(destinationImageType, "$identitynormalmap"));
        const auto* reference = destination.m_zone->m_pools.GetAssetOrAssetReference(destinationImageType, "$identitynormalmap");
        REQUIRE(reference);
        CHECK(reference->IsReference());
        CHECK(reference->m_zone == destination.m_zone.get());

        source.reset();
        const auto loadedZone = WriteAndLoad(destination);
        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        CHECK(!iwd->Open("images/$identitynormalmap.iwi").IsOpen());

        const auto* loadedReference = loadedZone->m_pools.GetAssetOrAssetReference(destinationImageType, "$identitynormalmap");
        REQUIRE(loadedReference);
        CHECK(loadedReference->IsReference());
        for (const auto* name : {"mc/rock", "mc/rock_twosided"})
        {
            const auto* material = loadedZone->m_pools.GetAsset(
                fromIw3 ? static_cast<asset_type_t>(IW4::ASSET_TYPE_MATERIAL) : static_cast<asset_type_t>(IW3::ASSET_TYPE_MATERIAL), name);
            REQUIRE(material);
            CHECK(std::ranges::find(material->m_dependencies, loadedReference) != material->m_dependencies.end());
        }
    }

    TEST_CASE("The derived alpha-tested lit model state tables are the stock ones", "[porting][iw3][iw4][material][lit][alphatest]")
    {
        using porting::iw3_iw4::LitAlphaTest;
        using porting::iw3_iw4::LitCull;
        const auto iw3Back = porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_t0c0n0s0"), LitCull::BACK, LitAlphaTest::GE128);
        const auto iw3None = porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_t0c0n0s0"), LitCull::NONE, LitAlphaTest::GE128);
        const auto iw4Back = porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_t0c0n0s0"), LitCull::BACK, LitAlphaTest::GE128);
        const auto iw4None = porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_t0c0n0s0"), LitCull::NONE, LitAlphaTest::GE128);
        CHECK(iw3Back.m_entries == IW3_ALPHA_TESTED_ENTRIES_CULL_BACK);
        CHECK(iw3Back.m_bits == IW3_ALPHA_TESTED_BITS_CULL_BACK);
        CHECK(iw3None.m_entries == IW3_ALPHA_TESTED_ENTRIES_CULL_NONE);
        CHECK(iw3None.m_bits == IW3_ALPHA_TESTED_BITS_CULL_NONE);
        CHECK(iw4Back.m_entries == Iw4AlphaTestedEntries());
        CHECK(iw4Back.m_bits == IW4_ALPHA_TESTED_BITS_CULL_BACK);
        CHECK(iw4None.m_entries == Iw4AlphaTestedEntries());
        CHECK(iw4None.m_bits == IW4_ALPHA_TESTED_BITS_CULL_NONE);
    }

    const std::vector<uint8_t> A8R8G8B8_ALPHA_BOUNDARY{0x10, 0x20, 0x30, 0x00, 0x10, 0x20, 0x30, 0x7f, 0x10, 0x20, 0x30, 0x80, 0x10, 0x20, 0x30, 0xff};
    const std::vector<uint8_t> DXT3_ALPHA_BOUNDARY{0x70, 0xf8, 0x70, 0xf8, 0x70, 0xf8, 0x70, 0xf8, 0x00, 0xf8, 0x1f, 0x00, 0xe4, 0xe4, 0xe4, 0xe4};

    struct CutoutFormat
    {
        const char* m_name;
        int m_format;
        std::vector<uint8_t> m_unit;
    };

    std::vector<CutoutFormat> CutoutFormats()
    {
        return {
            {"A8R8G8B8 with alpha 0, 127, 128 and 255", oat::D3DFMT_A8R8G8B8, A8R8G8B8_ALPHA_BOUNDARY},
            {"DXT1 with punch-through texels",          oat::D3DFMT_DXT1,     DXT1_PUNCH_THROUGH     },
            {"DXT3 with alpha 0, 7, 8 and 15",          oat::D3DFMT_DXT3,     DXT3_ALPHA_BOUNDARY    },
            {"DXT5 with an alpha mask",                 oat::D3DFMT_DXT5,     DXT5_MASKED            },
        };
    }

    template<typename AddImage_t>
    std::vector<XAssetInfoGeneric*> AddCutoutImages(Zone& zone, const std::string& prefix, const ImageSpec& colorMap, const AddImage_t& addImage)
    {
        return {
            addImage(zone, prefix + "_spec", LitImageSpec(1, 8)),
            addImage(zone, prefix + "_nml", LitImageSpec(2, 5)),
            addImage(zone, prefix + "_col", colorMap),
        };
    }

    LitSpec Iw3CutoutSpec(LitSpec spec)
    {
        spec.m_entries = spec.m_cull_back ? IW3_ALPHA_TESTED_ENTRIES_CULL_BACK : IW3_ALPHA_TESTED_ENTRIES_CULL_NONE;
        spec.m_bits = spec.m_cull_back ? IW3_ALPHA_TESTED_BITS_CULL_BACK : IW3_ALPHA_TESTED_BITS_CULL_NONE;
        return spec;
    }

    LitSpec Iw4CutoutSpec(LitSpec spec)
    {
        if (spec.m_game_flags == 0x50)
            spec.m_game_flags = 0x90;
        spec.m_entries = Iw4AlphaTestedEntries();
        spec.m_bits = spec.m_cull_back ? IW4_ALPHA_TESTED_BITS_CULL_BACK : IW4_ALPHA_TESTED_BITS_CULL_NONE;
        return spec;
    }

    TEST_CASE("IW3 alpha-tested lit model materials port to IW4 with the stock technique sets", "[porting][iw3][iw4][material][lit][alphatest][stockzones]")
    {
        const auto format = GENERATE(from_range(CutoutFormats()));
        CAPTURE(format.m_name);

        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto brecourt = LoadStockMap("OAT_IW4_PATH", "mp_brecourt");
        const std::vector<const Zone*> stockZones{iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get(), brecourt.get()};
        const auto colorMap = ColorMapSpec(format.m_format, format.m_unit);
        Destination destination(GameId::IW4, "CutoutIW4");
        {
            auto showdown = LoadStockMap("OAT_IW3_PATH", "mp_showdown");
            auto source = CreateSourceZone(GameId::IW3, "CutoutIW3Source");
            const auto fence = AddCutoutImages(*source, "fence", colorMap, AddIW3Image);
            auto* full = ZoneTechset(*showdown, IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_t0c0n0s0");
            auto* normal = ZoneTechset(*showdown, IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_t0c0n0");
            auto* specular = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_t0c0s0");
            REQUIRE(full);
            REQUIRE(normal);
            REQUIRE(specular);
            AddIW3LitMaterial(*source, "mc/fence", fence, full, Iw3CutoutSpec({.m_cull_back = false, .m_game_flags = 0x54}));
            AddIW3LitMaterial(*source,
                              "mc/leaves",
                              fence,
                              full,
                              Iw3CutoutSpec({
                                  .m_color_tint = {0.5f, 1.0f, 0.5f, 1.0f}
            }));
            AddIW3LitMaterial(*source, "mc/cage", fence, normal, Iw3CutoutSpec({.m_specular = false}));
            AddIW3LitMaterial(*source, "mc/sign", fence, specular, Iw3CutoutSpec({}));

            const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get(), showdown.get()});
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
            for (const auto* name : {"mc/fence", "mc/leaves", "mc/cage", "mc/sign"})
            {
                const auto material = porter.Port<IW3::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();

            CheckSharedStock(*destination.m_zone, {"mc_l_sm_t0c0n0s0", "mc_l_sm_t0c0n0", "mc_l_sm_t0c0s0"}, stockZones);
        }
        iw3Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw4Stock.reset();
        brecourt.reset();

        const auto lookup = material_test::ZoneLookup(*loadedZone);
        const auto* fence = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/fence");
        const auto* leaves = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/leaves");
        const auto* cage = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/cage");
        const auto* sign = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/sign");
        REQUIRE(fence);
        REQUIRE(leaves);
        REQUIRE(cage);
        REQUIRE(sign);

        const std::vector<std::string> all{"fence_spec", "fence_nml", "fence_col"};
        const std::vector<std::string> withoutSpecular{"fence_nml", "fence_col"};
        const std::array iw4EnvMapParms{0.2f, 0.5f, 2.5f, 2.0f};
        const std::array white{1.0f, 1.0f, 1.0f, 1.0f};
        CheckLitMaterial(*fence->Asset(),
                         all,
                         {iw4EnvMapParms, white},
                         IW4_ALPHA_TESTED_BITS_CULL_NONE,
                         Iw4AlphaTestedEntries(),
                         1,
                         STATE_FLAGS_CULL_NONE,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         std::nullopt,
                         0x94);
        CheckLitMaterial(*leaves->Asset(),
                         all,
                         {
                             iw4EnvMapParms, {0.5f, 1.0f, 0.5f, 1.0f}
        },
                         IW4_ALPHA_TESTED_BITS_CULL_BACK,
                         Iw4AlphaTestedEntries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         std::nullopt,
                         0x90);
        CheckLitMaterial(*cage->Asset(),
                         withoutSpecular,
                         {white},
                         IW4_ALPHA_TESTED_BITS_CULL_BACK,
                         Iw4AlphaTestedEntries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         std::nullopt,
                         0x90);
        CheckLitMaterial(*sign->Asset(),
                         all,
                         {iw4EnvMapParms, white},
                         IW4_ALPHA_TESTED_BITS_CULL_BACK,
                         Iw4AlphaTestedEntries(),
                         1,
                         STATE_FLAGS_CULL_BACK,
                         IW4::CAMERA_REGION_LIT_OPAQUE,
                         std::nullopt,
                         0x90);

        for (const auto* material : {fence, leaves, cage, sign})
        {
            const auto& techset = *material->Asset()->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw4LitFamily(techset.name), lookup));
        }
        CHECK(fence->Asset()->techniqueSet == leaves->Asset()->techniqueSet);

        const auto* colorImage = loadedZone->m_pools.GetAsset<IW4::AssetImage>("fence_col");
        REQUIRE(colorImage);
        CheckIW4Image(*colorImage->Asset(), colorMap);
        for (const auto* material : {fence, leaves, cage, sign})
            CHECK(material->Asset()->textureTable[material->Asset()->textureCount - 1].u.image == colorImage->Asset());
    }

    TEST_CASE("IW4 alpha-tested lit model materials port to IW3 with the stock technique sets", "[porting][iw4][iw3][material][lit][alphatest][stockzones]")
    {
        const auto format = GENERATE(from_range(CutoutFormats()));
        CAPTURE(format.m_name);

        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto showdown = LoadStockMap("OAT_IW3_PATH", "mp_showdown");
        const std::vector<const Zone*> stockZones{iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get(), showdown.get()};
        auto colorMap = ColorMapSpec(format.m_format, format.m_unit);
        Destination destination(GameId::IW3, "CutoutIW3");
        {
            auto rust = LoadStockMap("OAT_IW4_PATH", "mp_rust");
            auto source = CreateSourceZone(GameId::IW4, "CutoutIW4Source");
            const auto fence = AddCutoutImages(*source, "fence", colorMap, AddIW4Image);
            auto* full = ZoneTechset(*rust, IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_t0c0n0s0");
            auto* normal = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_t0c0n0");
            auto* specular = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_t0c0s0");
            REQUIRE(full);
            REQUIRE(normal);
            REQUIRE(specular);
            AddIW4LitMaterial(*source, "mc/fence", fence, full, Iw4CutoutSpec({.m_cull_back = false, .m_game_flags = 0x94}));
            AddIW4LitMaterial(*source,
                              "mc/leaves",
                              fence,
                              full,
                              Iw4CutoutSpec({
                                  .m_color_tint = {0.5f, 1.0f, 0.5f, 1.0f}
            }));
            AddIW4LitMaterial(*source, "mc/cage", fence, normal, Iw4CutoutSpec({.m_specular = false}));
            AddIW4LitMaterial(*source, "mc/sign", fence, specular, Iw4CutoutSpec({}));

            const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get(), rust.get()});
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
            for (const auto* name : {"mc/fence", "mc/leaves", "mc/cage", "mc/sign"})
            {
                const auto material = porter.Port<IW4::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();
        }
        iw4Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw3Stock.reset();
        showdown.reset();

        const auto* fence = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/fence");
        const auto* leaves = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/leaves");
        const auto* cage = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/cage");
        const auto* sign = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("mc/sign");
        REQUIRE(fence);
        REQUIRE(leaves);
        REQUIRE(cage);
        REQUIRE(sign);

        const std::vector<std::string> all{"fence_spec", "fence_nml", "fence_col"};
        const std::vector<std::string> withoutSpecular{"fence_nml", "fence_col"};
        const std::array iw3EnvMapParms{0.8f, 2.0f, 2.5f, 0.625f};
        const std::array white{1.0f, 1.0f, 1.0f, 1.0f};
        CheckLitMaterial(*fence->Asset(),
                         all,
                         {iw3EnvMapParms, white},
                         IW3_ALPHA_TESTED_BITS_CULL_NONE,
                         IW3_ALPHA_TESTED_ENTRIES_CULL_NONE,
                         4,
                         STATE_FLAGS_CULL_NONE,
                         IW3::CAMERA_REGION_LIT,
                         std::nullopt,
                         0x54);
        CheckLitMaterial(*leaves->Asset(),
                         all,
                         {
                             iw3EnvMapParms, {0.5f, 1.0f, 0.5f, 1.0f}
        },
                         IW3_ALPHA_TESTED_BITS_CULL_BACK,
                         IW3_ALPHA_TESTED_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT);
        CheckLitMaterial(*cage->Asset(),
                         withoutSpecular,
                         {white},
                         IW3_ALPHA_TESTED_BITS_CULL_BACK,
                         IW3_ALPHA_TESTED_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT);
        CheckLitMaterial(*sign->Asset(),
                         all,
                         {iw3EnvMapParms, white},
                         IW3_ALPHA_TESTED_BITS_CULL_BACK,
                         IW3_ALPHA_TESTED_ENTRIES_CULL_BACK,
                         4,
                         STATE_FLAGS_CULL_BACK,
                         IW3::CAMERA_REGION_LIT);

        for (const auto* material : {fence, leaves, cage, sign})
        {
            const auto& techset = *material->Asset()->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw3LitFamily(techset.name)));
        }

        const auto* colorImage = loadedZone->m_pools.GetAsset<IW3::AssetImage>("fence_col");
        REQUIRE(colorImage);
        CheckIW3Image(*colorImage->Asset(), colorMap);
    }

    TEST_CASE("IW3 alpha-tested lit model materials outside the established rules are refused", "[porting][iw3][iw4][material][lit][alphatest][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto showdown = LoadStockMap("OAT_IW3_PATH", "mp_showdown");
        auto brecourt = LoadStockMap("OAT_IW4_PATH", "mp_brecourt");
        auto source = CreateSourceZone(GameId::IW3, "CutoutRefusedIW3Source");
        auto* techset = ZoneTechset(*showdown, IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_t0c0n0s0");
        REQUIRE(techset);

        auto spec = Iw3CutoutSpec({});
        std::vector<const Zone*> stockZones{iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get(), brecourt.get()};
        std::unique_ptr<Zone> incompatible;
        std::string expectedError;

        SECTION("alpha test greater than zero")
        {
            spec.m_bits[4].first = (spec.m_bits[4].first & ~0x3800u) | 0x1000u;
            expectedError = "its render states are not the alpha-tested ones of its technique set with back or no culling";
        }

        SECTION("alpha test less than 128")
        {
            spec.m_bits[0].first = (spec.m_bits[0].first & ~0x3800u) | 0x2000u;
            expectedError = "its render states are not the alpha-tested ones of its technique set with back or no culling";
        }

        SECTION("shadow pass without the alpha test")
        {
            spec.m_bits[3].first = (spec.m_bits[3].first & ~0x3800u) | 0x0800u;
            expectedError = "its render states are not the alpha-tested ones of its technique set with back or no culling";
        }

        SECTION("opaque render states")
        {
            spec.m_entries = IW3_ENTRIES_CULL_BACK;
            spec.m_bits = IW3_BITS_CULL_BACK;
            expectedError = "its render states are not the alpha-tested ones of its technique set with back or no culling";
        }

        SECTION("alpha-tested render states on an opaque technique set")
        {
            techset = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0n0s0");
            REQUIRE(techset);
            expectedError = "its render states are not the opaque ones of its technique set with back or no culling";
        }

        SECTION("no shadow selects a non-casting set the stock lacks")
        {
            spec.m_game_flags = 0x10;
            expectedError = "its technique set could not be resolved";
        }

        SECTION("unestablished sort key")
        {
            spec.m_sort_key = 16;
            expectedError = "its sort key 16 is not the opaque one, 4, nor a decal one";
        }

        SECTION("no destination technique set")
        {
            stockZones = {iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
            expectedError = "its technique set could not be resolved";
        }

        SECTION("destination technique set without the alpha test")
        {
            const auto* opaque = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0n0s0");
            REQUIRE(opaque);
            incompatible = CreateSourceZone(GameId::IW4, "CutoutIncompatibleIW4");
            auto* renamed = incompatible->Memory().Alloc<IW4::MaterialTechniqueSet>();
            *renamed = *static_cast<const IW4::MaterialTechniqueSet*>(opaque->m_ptr);
            renamed->name = incompatible->Memory().Dup("mc_l_sm_t0c0n0s0");
            incompatible->m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_t0c0n0s0", renamed, opaque->m_dependencies, {}, {});
            stockZones = {incompatible.get(), iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
            expectedError = "decides visibility by the color map's alpha but doesn't sample the color map";
        }

        AddIW3LitMaterial(
            *source, "mc/fence", AddCutoutImages(*source, "fence", ColorMapSpec(oat::D3DFMT_DXT1, DXT1_PUNCH_THROUGH), AddIW3Image), techset, spec);

        Destination destination(GameId::IW4, "CutoutRefusedIW4");
        const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get(), showdown.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
        const auto ported = porter.Port<IW3::AssetMaterial>("mc/fence");
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
    }

    TEST_CASE("IW4 alpha-tested lit model materials outside the established rules are refused", "[porting][iw4][iw3][material][lit][alphatest][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto showdown = LoadStockMap("OAT_IW3_PATH", "mp_showdown");
        auto rust = LoadStockMap("OAT_IW4_PATH", "mp_rust");
        auto source = CreateSourceZone(GameId::IW4, "CutoutRefusedIW4Source");
        auto* techset = ZoneTechset(*rust, IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_t0c0n0s0");
        REQUIRE(techset);

        auto spec = Iw4CutoutSpec({});
        std::vector<const Zone*> stockZones{iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get(), showdown.get()};
        std::string expectedError;

        SECTION("opaque shadow caster")
        {
            spec.m_game_flags = 0x50;
            expectedError = "its game flags 0x50 are not 0x90, with or without the no-marks flags 0x1 and 0x4";
        }

        SECTION("no shadow")
        {
            spec.m_game_flags = 0x10;
            expectedError = "its game flags 0x10 are not 0x90, with or without the no-marks flags 0x1 and 0x4";
        }

        SECTION("unestablished game flag")
        {
            spec.m_game_flags = 0xb0;
            expectedError = "its game flags 0xb0 are not 0x90, with or without the no-marks flags 0x1 and 0x4";
        }

        SECTION("alpha test greater than zero")
        {
            spec.m_bits[4].first = (spec.m_bits[4].first & ~0x3800u) | 0x1000u;
            expectedError = "its render states are not the alpha-tested ones of its technique set with back or no culling";
        }

        SECTION("no destination technique set")
        {
            stockZones = {iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()};
            expectedError = "its technique set could not be resolved";
        }

        AddIW4LitMaterial(*source, "mc/fence", AddCutoutImages(*source, "fence", ColorMapSpec(oat::D3DFMT_DXT5, DXT5_MASKED), AddIW4Image), techset, spec);

        Destination destination(GameId::IW3, "CutoutRefusedIW3");
        const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get(), rust.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
        const auto ported = porter.Port<IW4::AssetMaterial>("mc/fence");
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
    }

    struct DecodedBlend
    {
        unsigned m_op;
        unsigned m_src;
        unsigned m_dst;
        unsigned m_alpha_op;
        unsigned m_alpha_src;
        unsigned m_alpha_dst;
        bool m_depth_write;
        unsigned m_depth_test;

        bool operator==(const DecodedBlend& other) const = default;
    };

    constexpr unsigned OP_DISABLED = 0;
    constexpr unsigned OP_ADD = 1;
    constexpr unsigned ZERO = 1;
    constexpr unsigned ONE = 2;
    constexpr unsigned SRC_ALPHA = 5;
    constexpr unsigned INV_SRC_ALPHA = 6;
    constexpr unsigned INV_DEST_ALPHA = 8;
    constexpr unsigned DEPTH_LESS_EQUAL = 3;

    DecodedBlend Decode(const Bits& bits)
    {
        return {
            .m_op = (bits.first >> 8) & 7u,
            .m_src = bits.first & 0xfu,
            .m_dst = (bits.first >> 4) & 0xfu,
            .m_alpha_op = (bits.first >> 24) & 7u,
            .m_alpha_src = (bits.first >> 16) & 0xfu,
            .m_alpha_dst = (bits.first >> 20) & 0xfu,
            .m_depth_write = (bits.second & 1u) != 0,
            .m_depth_test = (bits.second >> 2) & 3u,
        };
    }

    DecodedBlend SlotBlend(const porting::iw3_iw4::StateTable& states, const unsigned slot)
    {
        REQUIRE(states.m_entries[slot] != 0xff);
        return Decode(states.m_bits[states.m_entries[slot]]);
    }

    TEST_CASE("The derived blended lit model state tables are the stock ones", "[porting][iw3][iw4][material][lit][blend]")
    {
        using porting::iw3_iw4::LitAlphaTest;
        using porting::iw3_iw4::LitBlend;
        using porting::iw3_iw4::LitCull;
        const auto iw3Back = porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_b0c0n0s0"), LitCull::BACK, LitAlphaTest::NONE);
        const auto iw3None = porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_b0c0n0s0"), LitCull::NONE, LitAlphaTest::NONE);
        const auto iw4Back = porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_b0c0n0s0"), LitCull::BACK, LitAlphaTest::NONE);
        const auto iw4None = porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_b0c0n0s0"), LitCull::NONE, LitAlphaTest::NONE);
        CHECK(iw3Back.m_entries == IW3_BLENDED_ENTRIES);
        CHECK(iw3Back.m_bits == IW3_BLENDED_BITS_CULL_BACK);
        CHECK(iw3None.m_entries == IW3_BLENDED_ENTRIES);
        CHECK(iw3None.m_bits == IW3_BLENDED_BITS_CULL_NONE);
        CHECK(iw4Back.m_entries == Iw4BlendedEntries());
        CHECK(iw4Back.m_bits == IW4_BLENDED_BITS_CULL_BACK);
        CHECK(iw4None.m_entries == Iw4BlendedEntries());
        CHECK(iw4None.m_bits == IW4_BLENDED_BITS_CULL_NONE);

        for (const auto* states : {&iw3Back, &iw3None})
        {
            for (const auto slot : {0u, 1u, 2u, 3u})
                CHECK(states->m_entries[slot] == 0xff);
            CHECK(SlotBlend(*states, IW3::TECHNIQUE_UNLIT)
                  == DecodedBlend{OP_ADD, SRC_ALPHA, INV_SRC_ALPHA, OP_ADD, INV_DEST_ALPHA, ONE, false, DEPTH_LESS_EQUAL});
            CHECK(SlotBlend(*states, IW3::TECHNIQUE_LIT) == DecodedBlend{OP_ADD, ONE, INV_SRC_ALPHA, OP_ADD, INV_DEST_ALPHA, ONE, false, DEPTH_LESS_EQUAL});
            CHECK(SlotBlend(*states, 21) == DecodedBlend{OP_ADD, INV_DEST_ALPHA, ONE, OP_DISABLED, ONE, ZERO, false, DEPTH_LESS_EQUAL});
        }

        for (const auto* states : {&iw4Back, &iw4None})
        {
            for (const auto slot : {0u, 1u, 2u, 3u})
                CHECK(states->m_entries[slot] == 0xff);
            CHECK(SlotBlend(*states, IW4::TECHNIQUE_UNLIT)
                  == DecodedBlend{OP_ADD, SRC_ALPHA, INV_SRC_ALPHA, OP_ADD, INV_DEST_ALPHA, ONE, false, DEPTH_LESS_EQUAL});
            CHECK(SlotBlend(*states, IW4::TECHNIQUE_LIT) == DecodedBlend{OP_ADD, ONE, INV_SRC_ALPHA, OP_DISABLED, ONE, ZERO, false, DEPTH_LESS_EQUAL});
            CHECK(SlotBlend(*states, 37) == DecodedBlend{OP_ADD, SRC_ALPHA, ONE, OP_DISABLED, ONE, ZERO, false, DEPTH_LESS_EQUAL});
        }

        const auto iw3Authored =
            porting::iw3_iw4::Iw3LitStates(*porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_b0c0n0s0"), LitCull::BACK, LitAlphaTest::GE128, true);
        const auto iw4Authored =
            porting::iw3_iw4::Iw4LitStates(*porting::iw3_iw4::FindIw4LitFamily("mc_l_sm_b0c0n0s0"), LitCull::BACK, LitAlphaTest::GE128, true);
        CHECK(iw3Authored.m_bits
              == std::vector<Bits>{
                  {0x1928b165u, 0x0000000cu},
                  {0x1928b162u, 0x0000000du},
                  {0x1812b128u, 0xe004004cu},
                  {0x88128812u, 0xe49e492cu}
        });
        CHECK(iw4Authored.m_bits
              == std::vector<Bits>{
                  {0x5928b165u, 0x0000000cu},
                  {0x5812b162u, 0x0000000du},
                  {0x5812b125u, 0xe004004cu},
                  {0x88128812u, 0xe49e492cu}
        });
        CHECK(SlotBlend(iw3Authored, IW3::TECHNIQUE_LIT).m_depth_write);
        CHECK(!SlotBlend(iw3Authored, IW3::TECHNIQUE_UNLIT).m_depth_write);
        CHECK(SlotBlend(iw4Authored, IW4::TECHNIQUE_LIT).m_depth_write);
        CHECK(!SlotBlend(iw4Authored, IW4::TECHNIQUE_UNLIT).m_depth_write);
    }

    std::vector<Bits> Authored(std::vector<Bits> bits, const bool alphaTestGe128, const bool depthWrite)
    {
        for (auto& [bits0, bits1] : bits)
        {
            if (alphaTestGe128 && (bits0 & 0x3800u) == 0x1000u)
                bits0 = (bits0 & ~0x3800u) | 0x3000u;
        }
        if (depthWrite)
            bits[1].second |= 1u;
        return bits;
    }

    LitSpec AuthoredSpec(LitSpec spec, const bool alphaTestGe128, const bool depthWrite)
    {
        spec.m_bits = Authored(spec.m_bits, alphaTestGe128, depthWrite);
        return spec;
    }

    std::vector<CutoutFormat> TranslucentFormats()
    {
        return {
            {"A8R8G8B8 with alpha 0, 127, 128 and 255", oat::D3DFMT_A8R8G8B8, A8R8G8B8_ALPHA_BOUNDARY},
            {"DXT3 with alpha 0, 7, 8 and 15",          oat::D3DFMT_DXT3,     DXT3_ALPHA_BOUNDARY    },
            {"DXT5 with an alpha mask",                 oat::D3DFMT_DXT5,     DXT5_MASKED            },
        };
    }

    LitSpec Iw3BlendSpec(LitSpec spec)
    {
        if (spec.m_sort_key == 0)
            spec.m_sort_key = 43;
        if (spec.m_game_flags == 0x50)
            spec.m_game_flags = 0x10;
        spec.m_entries = IW3_BLENDED_ENTRIES;
        spec.m_bits = spec.m_cull_back ? IW3_BLENDED_BITS_CULL_BACK : IW3_BLENDED_BITS_CULL_NONE;
        spec.m_state_flags = spec.m_cull_back ? STATE_FLAGS_BLENDED_CULL_BACK : STATE_FLAGS_BLENDED_CULL_NONE;
        spec.m_state_flags_set = true;
        return spec;
    }

    LitSpec Iw4BlendSpec(LitSpec spec)
    {
        if (spec.m_sort_key == 0)
            spec.m_sort_key = 29;
        if (spec.m_game_flags == 0x50)
            spec.m_game_flags = 0x10;
        spec.m_entries = Iw4BlendedEntries();
        spec.m_bits = spec.m_cull_back ? IW4_BLENDED_BITS_CULL_BACK : IW4_BLENDED_BITS_CULL_NONE;
        spec.m_state_flags = spec.m_cull_back ? STATE_FLAGS_BLENDED_CULL_BACK : STATE_FLAGS_BLENDED_CULL_NONE;
        spec.m_state_flags_set = true;
        return spec;
    }

    template<typename Material_t> void SetCameraRegion(Zone& zone, const std::string& name, const asset_type_t type, const unsigned char region)
    {
        static_cast<Material_t*>(zone.m_pools.GetAsset(type, name)->m_ptr)->cameraRegion = region;
    }

    TEST_CASE("IW3 blended lit model materials port to IW4 with the stock technique sets", "[porting][iw3][iw4][material][lit][blend][stockzones]")
    {
        const auto format = GENERATE(from_range(TranslucentFormats()));
        CAPTURE(format.m_name);

        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<const Zone*> stockZones{iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
        const auto colorMap = ColorMapSpec(format.m_format, format.m_unit);
        Destination destination(GameId::IW4, "GlassIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "GlassIW3Source");
            const auto glass = AddCutoutImages(*source, "glass", colorMap, AddIW3Image);
            const std::vector<std::tuple<const char*, const char*, LitSpec>> materials{
                {"mc/glass", "mc_l_sm_b0c0n0s0", Iw3BlendSpec({.m_color_tint = {0.5f, 0.75f, 1.0f, 1.0f}})},
                {"mc/glass_inside", "mc_l_sm_b0c0s0", Iw3BlendSpec({.m_sort_key = 38})},
                {"mc/glass_outside", "mc_l_sm_b0c0s0", Iw3BlendSpec({.m_cull_back = false, .m_sort_key = 39})},
                {"mc/rotor", "mc_l_sm_b0c0", Iw3BlendSpec({.m_specular = false, .m_cull_back = false, .m_game_flags = 0x14})},
                {"mc/visor", "mc_l_sm_b0c0n0", Iw3BlendSpec({.m_specular = false})},
                {"mc/window", "mc_l_sm_b0c0n0s0", AuthoredSpec(Iw3BlendSpec({}), false, true)},
                {"mc/lens", "mc_l_sm_b0c0s0", AuthoredSpec(Iw3BlendSpec({}), true, false)},
            };
            for (const auto& [name, techsetName, spec] : materials)
            {
                auto* techset = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, techsetName);
                REQUIRE(techset);
                AddIW3LitMaterial(*source, name, glass, techset, spec);
                SetCameraRegion<IW3::Material>(*source, name, IW3::ASSET_TYPE_MATERIAL, IW3::CAMERA_REGION_DECAL);
            }

            const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()});
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
            for (const auto& [name, techsetName, spec] : materials)
            {
                const auto material = porter.Port<IW3::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();

            CheckSharedStock(*destination.m_zone, {"mc_l_sm_b0c0n0s0", "mc_l_sm_b0c0s0", "mc_l_sm_b0c0", "mc_l_sm_b0c0n0"}, stockZones);
        }
        iw3Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw4Stock.reset();

        const auto lookup = material_test::ZoneLookup(*loadedZone);
        auto get = [&loadedZone](const char* name)
        {
            const auto* material = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>(name);
            REQUIRE(material);
            return material->Asset();
        };
        const auto* glass = get("mc/glass");
        const auto* inside = get("mc/glass_inside");
        const auto* outside = get("mc/glass_outside");
        const auto* rotor = get("mc/rotor");
        const auto* visor = get("mc/visor");

        const std::vector<std::string> all{"glass_spec", "glass_nml", "glass_col"};
        const std::vector<std::string> withoutSpecular{"glass_nml", "glass_col"};
        const std::array iw4EnvMapParms{0.2f, 0.5f, 2.5f, 2.0f};
        const std::array white{1.0f, 1.0f, 1.0f, 1.0f};
        const auto trans = static_cast<unsigned char>(IW4::CAMERA_REGION_LIT_TRANS);
        CheckLitMaterial(*glass,
                         all,
                         {
                             iw4EnvMapParms, {0.5f, 0.75f, 1.0f, 1.0f}
        },
                         IW4_BLENDED_BITS_CULL_BACK,
                         Iw4BlendedEntries(),
                         29,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         trans,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(*inside,
                         all,
                         {iw4EnvMapParms, white},
                         IW4_BLENDED_BITS_CULL_BACK,
                         Iw4BlendedEntries(),
                         24,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         trans,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(*outside,
                         all,
                         {iw4EnvMapParms, white},
                         IW4_BLENDED_BITS_CULL_NONE,
                         Iw4BlendedEntries(),
                         25,
                         STATE_FLAGS_BLENDED_CULL_NONE,
                         trans,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(
            *rotor, withoutSpecular, {white}, IW4_BLENDED_BITS_CULL_NONE, Iw4BlendedEntries(), 29, STATE_FLAGS_BLENDED_CULL_NONE, trans, std::nullopt, 0x14);
        CheckLitMaterial(
            *visor, withoutSpecular, {white}, IW4_BLENDED_BITS_CULL_BACK, Iw4BlendedEntries(), 29, STATE_FLAGS_BLENDED_CULL_BACK, trans, std::nullopt, 0x10);
        CheckLitMaterial(*get("mc/window"),
                         all,
                         {iw4EnvMapParms, white},
                         Authored(IW4_BLENDED_BITS_CULL_BACK, false, true),
                         Iw4BlendedEntries(),
                         29,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         trans,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(*get("mc/lens"),
                         all,
                         {iw4EnvMapParms, white},
                         Authored(IW4_BLENDED_BITS_CULL_BACK, true, false),
                         Iw4BlendedEntries(),
                         29,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         trans,
                         std::nullopt,
                         0x10);

        for (const auto* material : {glass, inside, outside, rotor, visor})
        {
            const auto& techset = *material->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw4LitFamily(techset.name), lookup));
        }
        CHECK(inside->techniqueSet == outside->techniqueSet);

        const auto* colorImage = loadedZone->m_pools.GetAsset<IW4::AssetImage>("glass_col");
        REQUIRE(colorImage);
        CheckIW4Image(*colorImage->Asset(), colorMap);
        for (const auto* material : {glass, inside, outside, rotor, visor})
            CHECK(material->textureTable[material->textureCount - 1].u.image == colorImage->Asset());
    }

    TEST_CASE("IW4 blended lit model materials port to IW3 with the stock technique sets", "[porting][iw4][iw3][material][lit][blend][stockzones]")
    {
        const auto format = GENERATE(from_range(TranslucentFormats()));
        CAPTURE(format.m_name);

        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::vector<const Zone*> stockZones{iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()};
        const auto colorMap = ColorMapSpec(format.m_format, format.m_unit);
        Destination destination(GameId::IW3, "GlassIW3");
        {
            auto source = CreateSourceZone(GameId::IW4, "GlassIW4Source");
            const auto glass = AddCutoutImages(*source, "glass", colorMap, AddIW4Image);
            const std::vector<std::tuple<const char*, const char*, LitSpec>> materials{
                {"mc/glass", "mc_l_sm_b0c0n0s0", Iw4BlendSpec({.m_color_tint = {0.5f, 0.75f, 1.0f, 1.0f}})},
                {"mc/glass_inside", "mc_l_sm_b0c0s0", Iw4BlendSpec({.m_sort_key = 24})},
                {"mc/glass_outside", "mc_l_sm_b0c0s0", Iw4BlendSpec({.m_cull_back = false, .m_sort_key = 25})},
                {"mc/rotor", "mc_l_sm_b0c0", Iw4BlendSpec({.m_specular = false, .m_cull_back = false, .m_game_flags = 0x14})},
                {"mc/visor", "mc_l_sm_b0c0n0", Iw4BlendSpec({.m_specular = false})},
                {"mc/window", "mc_l_sm_b0c0n0s0", AuthoredSpec(Iw4BlendSpec({}), false, true)},
                {"mc/lens", "mc_l_sm_b0c0s0", AuthoredSpec(Iw4BlendSpec({}), true, false)},
            };
            for (const auto& [name, techsetName, spec] : materials)
            {
                auto* techset = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, techsetName);
                REQUIRE(techset);
                AddIW4LitMaterial(*source, name, glass, techset, spec);
                SetCameraRegion<IW4::Material>(*source, name, IW4::ASSET_TYPE_MATERIAL, IW4::CAMERA_REGION_LIT_TRANS);
            }

            const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get()});
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
            for (const auto& [name, techsetName, spec] : materials)
            {
                const auto material = porter.Port<IW4::AssetMaterial>(name);
                if (!material)
                    FAIL(material.error());
            }
            porter.Complete();
        }
        iw4Stock.reset();

        const auto loadedZone = WriteAndLoad(destination);
        iw3Stock.reset();

        auto get = [&loadedZone](const char* name)
        {
            const auto* material = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>(name);
            REQUIRE(material);
            return material->Asset();
        };
        const auto* glass = get("mc/glass");
        const auto* inside = get("mc/glass_inside");
        const auto* outside = get("mc/glass_outside");
        const auto* rotor = get("mc/rotor");
        const auto* visor = get("mc/visor");

        const std::vector<std::string> all{"glass_spec", "glass_nml", "glass_col"};
        const std::vector<std::string> withoutSpecular{"glass_nml", "glass_col"};
        const std::array iw3EnvMapParms{0.8f, 2.0f, 2.5f, 0.625f};
        const std::array white{1.0f, 1.0f, 1.0f, 1.0f};
        const auto decal = static_cast<unsigned char>(IW3::CAMERA_REGION_DECAL);
        CheckLitMaterial(*glass,
                         all,
                         {
                             iw3EnvMapParms, {0.5f, 0.75f, 1.0f, 1.0f}
        },
                         IW3_BLENDED_BITS_CULL_BACK,
                         IW3_BLENDED_ENTRIES,
                         43,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         decal,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(*inside,
                         all,
                         {iw3EnvMapParms, white},
                         IW3_BLENDED_BITS_CULL_BACK,
                         IW3_BLENDED_ENTRIES,
                         38,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         decal,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(*outside,
                         all,
                         {iw3EnvMapParms, white},
                         IW3_BLENDED_BITS_CULL_NONE,
                         IW3_BLENDED_ENTRIES,
                         39,
                         STATE_FLAGS_BLENDED_CULL_NONE,
                         decal,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(
            *rotor, withoutSpecular, {white}, IW3_BLENDED_BITS_CULL_NONE, IW3_BLENDED_ENTRIES, 43, STATE_FLAGS_BLENDED_CULL_NONE, decal, std::nullopt, 0x14);
        CheckLitMaterial(
            *visor, withoutSpecular, {white}, IW3_BLENDED_BITS_CULL_BACK, IW3_BLENDED_ENTRIES, 43, STATE_FLAGS_BLENDED_CULL_BACK, decal, std::nullopt, 0x10);
        CheckLitMaterial(*get("mc/window"),
                         all,
                         {iw3EnvMapParms, white},
                         Authored(IW3_BLENDED_BITS_CULL_BACK, false, true),
                         IW3_BLENDED_ENTRIES,
                         43,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         decal,
                         std::nullopt,
                         0x10);
        CheckLitMaterial(*get("mc/lens"),
                         all,
                         {iw3EnvMapParms, white},
                         Authored(IW3_BLENDED_BITS_CULL_BACK, true, false),
                         IW3_BLENDED_ENTRIES,
                         43,
                         STATE_FLAGS_BLENDED_CULL_BACK,
                         decal,
                         std::nullopt,
                         0x10);

        for (const auto* material : {glass, inside, outside, rotor, visor})
        {
            const auto& techset = *material->techniqueSet;
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw3LitFamily(techset.name)));
        }

        const auto* colorImage = loadedZone->m_pools.GetAsset<IW3::AssetImage>("glass_col");
        REQUIRE(colorImage);
        CheckIW3Image(*colorImage->Asset(), colorMap);
    }

    TEST_CASE("IW3 blended lit model materials outside the established rules are refused", "[porting][iw3][iw4][material][lit][blend][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto source = CreateSourceZone(GameId::IW3, "GlassRefusedIW3Source");
        auto* techset = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_b0c0n0s0");
        REQUIRE(techset);

        auto spec = Iw3BlendSpec({});
        std::vector<const Zone*> stockZones{iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
        std::unique_ptr<Zone> incompatible;
        std::string expectedError;

        SECTION("additive blend")
        {
            spec.m_bits[0].first = (spec.m_bits[0].first & ~0xffu) | 0x22u;
            expectedError = "its render states are not the blended ones of its technique set with back or no culling";
        }

        SECTION("blend reading the destination alpha")
        {
            spec.m_bits[0].first = (spec.m_bits[0].first & ~0xffu) | 0x87u;
            expectedError = "its render states are not the blended ones of its technique set with back or no culling";
        }

        SECTION("depth write in the unlit pass")
        {
            spec.m_bits[0].second |= 1u;
            expectedError = "its render states are not the blended ones of its technique set with back or no culling";
        }

        SECTION("polygon offset")
        {
            for (auto& bits : spec.m_bits)
            {
                if (bits.second != 0xe49e492cu)
                    bits.second |= 0x10u;
            }
            expectedError = "it has a polygon offset but its sort key 43 is not a decal one";
        }

        SECTION("opaque render states on a blended technique set")
        {
            spec.m_entries = IW3_ENTRIES_CULL_BACK;
            spec.m_bits = IW3_BITS_CULL_BACK;
            expectedError = "its render states are not the blended ones of its technique set with back or no culling";
        }

        SECTION("unestablished sort key")
        {
            spec.m_sort_key = 16;
            expectedError = "its sort key 16 is not one of the translucent ones, blend / additive (43), window inside (38), window outside (39) and viewmodel "
                            "effect (59), nor a decal one";
        }

        SECTION("banner sort key")
        {
            spec.m_sort_key = 33;
            expectedError = "its sort key 33 is not one of the translucent ones";
        }

        SECTION("opaque sort key")
        {
            spec.m_sort_key = 4;
            expectedError = "its sort key 4 is not one of the translucent ones";
        }

        SECTION("shadow caster")
        {
            spec.m_game_flags = 0x50;
            expectedError = "its game flags 0x50 are not 0x10, with or without the no-marks flag 0x4";
        }

        SECTION("missing specular map")
        {
            spec.m_specular = false;
            expectedError = "it has 2 textures where its technique set takes 3";
        }

        SECTION("no destination technique set")
        {
            stockZones = {iw4Stock->m_code_post_gfx_mp.get()};
            expectedError = "its technique set could not be resolved";
        }

        SECTION("destination technique set whose lit passes draw opaque")
        {
            const auto* blended = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_b0c0n0s0");
            const auto* opaque = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_r0c0n0s0");
            REQUIRE(blended);
            REQUIRE(opaque);
            incompatible = CreateSourceZone(GameId::IW4, "GlassIncompatibleIW4");
            auto* mixed = incompatible->Memory().Alloc<IW4::MaterialTechniqueSet>();
            *mixed = *static_cast<const IW4::MaterialTechniqueSet*>(blended->m_ptr);
            const auto& opaqueTechset = *static_cast<const IW4::MaterialTechniqueSet*>(opaque->m_ptr);
            for (auto slot = 9u; slot <= 36u; slot++)
                mixed->techniques[slot] = opaqueTechset.techniques[slot];
            auto dependencies = blended->m_dependencies;
            for (auto* dependency : opaque->m_dependencies)
                dependencies.emplace_back(dependency);
            incompatible->m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_b0c0n0s0", mixed, std::move(dependencies), {}, {});
            stockZones = {incompatible.get(), iw4Stock->m_code_post_gfx_mp.get(), iw4Stock->m_common_mp.get()};
            expectedError = "in slot 9 blends by the source alpha, but its pixel shader's alpha doesn't come from the color map";
        }

        AddIW3LitMaterial(*source, "mc/glass", AddCutoutImages(*source, "glass", ColorMapSpec(oat::D3DFMT_DXT5, DXT5_MASKED), AddIW3Image), techset, spec);
        SetCameraRegion<IW3::Material>(
            *source, "mc/glass", IW3::ASSET_TYPE_MATERIAL, spec.m_sort_key >= 24 ? IW3::CAMERA_REGION_DECAL : IW3::CAMERA_REGION_LIT);

        Destination destination(GameId::IW4, "GlassRefusedIW4");
        const porting::SourceScope scope(*source, {iw3Stock->m_common_mp.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
        const auto ported = porter.Port<IW3::AssetMaterial>("mc/glass");
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
    }

    TEST_CASE("IW4 blended lit model materials outside the established rules are refused", "[porting][iw4][iw3][material][lit][blend][stockzones]")
    {
        auto iw3Stock = LoadStock("OAT_IW3_PATH");
        auto iw4Stock = LoadStock("OAT_IW4_PATH");
        if (!iw3Stock || !iw4Stock)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto source = CreateSourceZone(GameId::IW4, "GlassRefusedIW4Source");
        auto* techset = StockTechset<IW4::AssetTechniqueSet>(*iw4Stock, "mc_l_sm_b0c0n0s0");
        REQUIRE(techset);

        auto spec = Iw4BlendSpec({});
        std::vector<const Zone*> stockZones{iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()};
        std::unique_ptr<Zone> incompatible;
        std::string expectedError;

        SECTION("unestablished game flag")
        {
            spec.m_game_flags = 0x30;
            expectedError = "its game flags 0x30 are not 0x10, with or without the no-marks flags 0x1 and 0x4";
        }

        SECTION("unestablished sort key")
        {
            spec.m_sort_key = 26;
            expectedError = "its sort key 26 is not one of the translucent ones, blend / additive (29), window inside (24), window outside (25) and viewmodel "
                            "effect (33), nor a decal one";
        }

        SECTION("separate alpha blend in the lit passes")
        {
            spec.m_bits[1].first = (spec.m_bits[1].first & ~0x07ff0000u) | 0x01280000u;
            expectedError = "its render states are not the blended ones of its technique set with back or no culling";
        }

        SECTION("no destination technique set")
        {
            stockZones = {iw3Stock->m_code_post_gfx_mp.get()};
            expectedError = "its technique set could not be resolved";
        }

        SECTION("destination technique set whose lit passes draw opaque")
        {
            const auto* blended = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_b0c0n0s0");
            const auto* opaque = StockTechset<IW3::AssetTechniqueSet>(*iw3Stock, "mc_l_sm_r0c0n0s0");
            REQUIRE(blended);
            REQUIRE(opaque);
            incompatible = CreateSourceZone(GameId::IW3, "GlassIncompatibleIW3");
            auto* mixed = incompatible->Memory().Alloc<IW3::MaterialTechniqueSet>();
            *mixed = *static_cast<const IW3::MaterialTechniqueSet*>(blended->m_ptr);
            const auto& opaqueTechset = *static_cast<const IW3::MaterialTechniqueSet*>(opaque->m_ptr);
            for (auto slot = 7u; slot <= 20u; slot++)
                mixed->techniques[slot] = opaqueTechset.techniques[slot];
            auto dependencies = blended->m_dependencies;
            for (auto* dependency : opaque->m_dependencies)
                dependencies.emplace_back(dependency);
            incompatible->m_pools.AddAsset(IW3::ASSET_TYPE_TECHNIQUE_SET, "mc_l_sm_b0c0n0s0", mixed, std::move(dependencies), {}, {});
            stockZones = {incompatible.get(), iw3Stock->m_common_mp.get(), iw3Stock->m_code_post_gfx_mp.get()};
            expectedError = "in slot 7 blends by the source alpha, but its pixel shader's alpha doesn't come from the color map";
        }

        AddIW4LitMaterial(*source, "mc/glass", AddCutoutImages(*source, "glass", ColorMapSpec(oat::D3DFMT_DXT5, DXT5_MASKED), AddIW4Image), techset, spec);
        SetCameraRegion<IW4::Material>(*source, "mc/glass", IW4::ASSET_TYPE_MATERIAL, IW4::CAMERA_REGION_LIT_TRANS);

        Destination destination(GameId::IW3, "GlassRefusedIW3");
        const porting::SourceScope scope(*source, {iw4Stock->m_common_mp.get(), iw4Stock->m_code_post_gfx_mp.get()});
        porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock(stockZones));
        const auto ported = porter.Port<IW4::AssetMaterial>("mc/glass");
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
    }
} // namespace
