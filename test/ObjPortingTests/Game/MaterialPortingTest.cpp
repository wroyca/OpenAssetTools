#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/MockSearchPath.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstring>
#include <format>
#include <string>

using namespace porting_test;
using namespace image_test;
using namespace material_test;

namespace
{
    ImageSpec EmbeddedSpec(const unsigned seed)
    {
        ImageSpec spec;
        spec.m_seed = seed;
        return spec;
    }

    template<typename Material_t> void CheckColorMap(const Material_t& material, const void* image, const unsigned char semantic)
    {
        REQUIRE(material.textureCount == 1);
        REQUIRE(material.textureTable);
        const auto& texture = material.textureTable[0];
        CHECK(texture.nameHash == porting::iw3_iw4::COLOR_MAP_HASH);
        CHECK(texture.nameStart == 'c');
        CHECK(texture.nameEnd == 'p');
        unsigned char samplerState;
        std::memcpy(&samplerState, &texture.samplerState, 1);
        CHECK(samplerState == 0xe2);
        CHECK(texture.semantic == semantic);
        CHECK(texture.u.image == image);
    }

    void CheckIW4Material(
        const Zone& zone, const IW4::Material& material, const unsigned char sortKey, const std::uint32_t stateBits0, const unsigned char stateFlags)
    {
        CHECK(material.info.sortKey == sortKey);
        CHECK(material.info.gameFlags == 0);
        CHECK(material.info.textureAtlasRowCount == 1);
        CHECK(material.info.textureAtlasColumnCount == 1);
        CHECK(material.info.drawSurf.packed == 0);
        CHECK(material.info.surfaceTypeBits == 0);
        CHECK(material.info.hashIndex == 0);
        for (auto i = 0u; i < IW4::TECHNIQUE_COUNT; i++)
            CHECK(material.stateBitsEntry[i] == (i == IW4::TECHNIQUE_UNLIT ? 0 : -1));
        CHECK(material.constantCount == 0);
        CHECK(material.stateFlags == stateFlags);
        CHECK(material.cameraRegion == IW4::CAMERA_REGION_NONE);
        REQUIRE(material.stateBitsCount == 1);
        CHECK(material.stateBitsTable[0].loadBits.raw[0] == stateBits0);
        CHECK(material.stateBitsTable[0].loadBits.raw[1] == porting::iw3_iw4::STATE_BITS_1_2D);
        REQUIRE(material.techniqueSet);
        CHECK(!porting::iw3_iw4::Check2dTechset(*material.techniqueSet, ZoneLookup(zone)));
    }

    void CheckIW3Material(const IW3::Material& material, const unsigned char sortKey, const std::uint32_t stateBits0)
    {
        CHECK(material.info.sortKey == sortKey);
        CHECK(material.info.gameFlags == 0);
        CHECK(material.info.textureAtlasRowCount == 1);
        CHECK(material.info.textureAtlasColumnCount == 1);
        CHECK(material.info.drawSurf.packed == 0);
        CHECK(material.info.surfaceTypeBits == 0);
        CHECK(material.info.hashIndex == 0);
        for (auto i = 0u; i < IW3::TECHNIQUE_COUNT; i++)
            CHECK(material.stateBitsEntry[i] == (i == IW3::TECHNIQUE_UNLIT ? 0 : -1));
        CHECK(material.constantCount == 0);
        CHECK(material.stateFlags == 0);
        CHECK(material.cameraRegion == IW3::CAMERA_REGION_NONE);
        REQUIRE(material.stateBitsCount == 1);
        CHECK(material.stateBitsTable[0].loadBits.raw[0] == stateBits0);
        CHECK(material.stateBitsTable[0].loadBits.raw[1] == porting::iw3_iw4::STATE_BITS_1_2D);
        REQUIRE(material.techniqueSet);
        CHECK(!porting::iw3_iw4::Check2dTechset(*material.techniqueSet));
    }

    TEST_CASE("IW3 2d materials sharing an image port to IW4 with the stock 2d technique set", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        Destination destination(GameId::IW4, "Material2dIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "Material2dIW3Source");
            auto* techset = AddIW3Techset2d(*source);
            auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(3));
            AddIW3Material2d(*source, "hud_blend", image, techset);
            AddIW3Material2d(*source, "hud_replace", image, techset, {.m_sort_key = 4, .m_state_bits_0 = REPLACE_STATE_BITS_IW3});

            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            REQUIRE(porter.Port<IW3::AssetMaterial>("hud_blend"));
            REQUIRE(porter.Port<IW3::AssetMaterial>("hud_replace"));
            porter.Complete();

            CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 7u);
            const auto* addedTechset = destination.m_zone->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d");
            REQUIRE(addedTechset);
            CHECK(addedTechset->m_zone == stock.get());
            CHECK(addedTechset->Asset() == stock->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d")->Asset());
            CHECK(addedTechset->m_dependencies.size() == 3u);
            for (const auto* dependency : addedTechset->m_dependencies)
                CHECK(dependency->m_zone == stock.get());
        }

        const auto loadedZone = WriteAndLoad(destination);
        stock.reset();

        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW4::AssetImage>("hud_icon");
        const auto* loadedTechset = loadedZone->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d");
        const auto* blend = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("hud_blend");
        const auto* replace = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("hud_replace");
        REQUIRE(loadedImage);
        REQUIRE(loadedTechset);
        REQUIRE(blend);
        REQUIRE(replace);

        CheckIW4Material(*loadedZone, *blend->Asset(), 47, BLEND_STATE_BITS_IW4, IW4::STATE_FLAG_AMBIENT);
        CheckIW4Material(*loadedZone, *replace->Asset(), 34, REPLACE_STATE_BITS_IW4, IW4::STATE_FLAG_AMBIENT | IW4::STATE_FLAG_CULL_BACK);
        CheckColorMap(*blend->Asset(), loadedImage->Asset(), 2);
        CheckColorMap(*replace->Asset(), loadedImage->Asset(), 2);
        CHECK(blend->Asset()->techniqueSet == loadedTechset->Asset());
        CHECK(replace->Asset()->techniqueSet == loadedTechset->Asset());
    }

    TEST_CASE("IW4 2d materials with an external image port to IW3 with the stock 2d technique set", "[porting][iw4][iw3][material][iwi]")
    {
        const auto imageSpec = ExternalSpec(MAP_2D, oat::D3DFMT_A8R8G8B8, 8, 8, 1, true);

        auto stock = CreateSourceZone(GameId::IW3, "StockIW3");
        AddIW3Techset2d(*stock);

        Destination destination(GameId::IW3, "Material2dIW3", true);
        {
            auto source = CreateSourceZone(GameId::IW4, "Material2dIW4Source");
            auto* techset = AddIW4Techset2d(*source);
            auto* image = AddIW4Image(*source, "hud_icon", imageSpec);
            AddIW4Material2d(*source, "hud_blend", image, techset, {.m_semantic = 0});
            AddIW4Material2d(*source, "hud_replace", image, techset, {.m_sort_key = 34, .m_state_bits_0 = REPLACE_STATE_BITS_IW4, .m_semantic = 0});
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/hud_icon.iwi", AsString(MakeIwi(imageSpec, 8)));

            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources.get()), destination.m_context, porting::DestinationStock({stock.get()}));
            REQUIRE(porter.Port<IW4::AssetMaterial>("hud_blend"));
            REQUIRE(porter.Port<IW4::AssetMaterial>("hud_replace"));
            porter.Complete();
            resources.reset();
            source.reset();

            CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 4u);
        }

        const auto loadedZone = WriteAndLoad(destination);
        stock.reset();

        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW3::AssetImage>("hud_icon");
        const auto* loadedTechset = loadedZone->m_pools.GetAsset<IW3::AssetTechniqueSet>("2d");
        const auto* blend = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("hud_blend");
        const auto* replace = loadedZone->m_pools.GetAsset<IW3::AssetMaterial>("hud_replace");
        REQUIRE(loadedImage);
        REQUIRE(loadedTechset);
        REQUIRE(blend);
        REQUIRE(replace);

        CheckIW3Material(*blend->Asset(), 43, BLEND_STATE_BITS_IW3);
        CheckIW3Material(*replace->Asset(), 4, REPLACE_STATE_BITS_IW3);
        CheckColorMap(*blend->Asset(), loadedImage->Asset(), 0);
        CheckColorMap(*replace->Asset(), loadedImage->Asset(), 0);
        CHECK(blend->Asset()->techniqueSet == loadedTechset->Asset());
        CHECK(replace->Asset()->techniqueSet == loadedTechset->Asset());
        CheckIwiHoldsTexture(ReadAll(*LoadWrittenIwd(destination), "images/hud_icon.iwi"), 6, imageSpec);
    }

    TEST_CASE("IW4 2d state bits are rebuilt by the IW3 2d state map", "[porting][iw4][iw3][material]")
    {
        const auto [iw4Bits, iw3Bits] = GENERATE(std::pair{0x18125165u, 0x19285165u},
                                                 std::pair{0x18129165u, 0x19289165u},
                                                 std::pair{0x18128812u, 0x18128812u},
                                                 std::pair{0x08128922u, 0x19288922u},
                                                 std::pair{0x19228962u, 0x19288962u},
                                                 std::pair{0x18124925u, 0x19285125u});
        CAPTURE(iw4Bits, iw3Bits);

        CHECK(porting::iw3_iw4::Iw3Default2dStateBits0(iw4Bits) == iw3Bits);
        CHECK(porting::iw3_iw4::Iw3Default2dStateBits0(iw3Bits) == iw3Bits);
    }

    TEST_CASE("Materials of other technique sets are refused as not implemented", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "OtherFamilySource");
        auto* techset = AddIW3Techset2d(*source);
        static_cast<IW3::MaterialTechniqueSet*>(techset->m_ptr)->name = "mc_l_sm_a0c0";
        auto* image = AddIW3Image(*source, "wall", EmbeddedSpec(1));
        AddIW3Material2d(*source, "wall", image, techset);

        Destination destination(GameId::IW4, "OtherFamilyIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto material = porter.Port<IW3::AssetMaterial>("wall");
        REQUIRE(!material);
        CHECK(destination.m_zone->InvalidationReason()
              == R"(Could not port IW3 material "wall" of zone "OtherFamilySource": its technique set "mc_l_sm_a0c0" has no IW4 counterpart yet)");
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }

    TEST_CASE("A destination 2d technique set that differs from the stock one is refused", "[porting][iw3][iw4][material]")
    {
        const auto [variant, error] = GENERATE(
            std::pair{TechsetVariant::OTHER_PIXEL_SHADER, "it is not the stock implementation (digest "},
            std::pair{TechsetVariant::EXTRA_TECHNIQUE, "it has a technique in slot 5 besides the unlit one"},
            std::pair{TechsetVariant::NO_COLOR_MAP_ARGUMENT, "its pass does not take exactly the world matrix, the view projection matrix and the color map"});
        CAPTURE(error);

        auto stock = CreateSourceZone(GameId::IW4, "OddStockIW4");
        AddIW4Techset2d(*stock, variant);

        auto source = CreateSourceZone(GameId::IW3, "OddStockSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud_blend", image, techset);

        Destination destination(GameId::IW4, "OddStockIW4Destination");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetMaterial>("hud_blend"));
        CHECK(destination.m_zone->InvalidationReason().starts_with(std::format(
            R"(Could not port IW3 material "hud_blend" of zone "OddStockSource": its technique set could not be resolved: IW4 techniqueset "2d" of zone "OddStockIW4" can't be used: {})",
            error)));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d"));
    }

    TEST_CASE("A source 2d technique set that differs from the stock one is refused", "[porting][iw4][iw3][material]")
    {
        auto stock = CreateSourceZone(GameId::IW3, "StockIW3");
        AddIW3Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW4, "OddSource");
        auto* techset = AddIW4Techset2d(*source, TechsetVariant::OTHER_PIXEL_SHADER);
        auto* image = AddIW4Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW4Material2d(*source, "hud_blend", image, techset);

        Destination destination(GameId::IW3, "OddSourceIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW4::AssetMaterial>("hud_blend"));
        CHECK(destination.m_zone->InvalidationReason().starts_with(
            R"(Could not port IW4 material "hud_blend" of zone "OddSource": its technique set "2d" is not the stock one: it is not the stock implementation (digest )"));
    }

    TEST_CASE("A 2d material without a destination stock technique set fails and invalidates the zone", "[porting][iw3][iw4][material]")
    {
        const auto withStockZone = GENERATE(false, true);
        CAPTURE(withStockZone);

        auto emptyStock = CreateSourceZone(GameId::IW4, "EmptyStockIW4");
        auto source = CreateSourceZone(GameId::IW3, "NoStockSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud_blend", image, techset);

        Destination destination(GameId::IW4, "NoStockIW4");
        porting::AssetPorter porter(
            porting::SourceScope(*source), destination.m_context, withStockZone ? porting::DestinationStock({emptyStock.get()}) : porting::DestinationStock());
        REQUIRE(!porter.Port<IW3::AssetMaterial>("hud_blend"));
        CHECK(
            destination.m_zone->InvalidationReason()
            == R"(Could not port IW3 material "hud_blend" of zone "NoStockSource": its technique set could not be resolved: no zone of the destination stock contains IW4 techniqueset "2d")");

        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(destination.m_out.GetMockedFileList().empty());
    }

    TEST_CASE("A destination zone that holds another 2d technique set refuses the stock one", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "OccupiedSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud_blend", image, techset);

        Destination destination(GameId::IW4, "OccupiedIW4");
        AddIW4Techset2d(*destination.m_zone);

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetMaterial>("hud_blend"));
        CHECK(destination.m_zone->InvalidationReason().ends_with(
            R"(its technique set could not be resolved: zone "OccupiedIW4" already contains another asset in place of IW4 techniqueset "2d" of zone "StockIW4")"));
    }

    TEST_CASE("A destination shader of another zone with the stock contents is shared", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "SharedShaderSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud_blend", image, techset);

        Destination destination(GameId::IW4, "SharedShaderIW4");
        auto* shader =
            MakeShader<IW4::MaterialVertexShader>(*destination.m_zone, "trivial_vertcol_simple.hlsl", porting::iw3_iw4::IW4_TRIVIAL_VERTCOL_SIMPLE_VS, false);
        auto* existing = destination.m_zone->m_pools.AddAsset(IW4::ASSET_TYPE_VERTEXSHADER, shader->name, shader, {}, {}, {});

        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            REQUIRE(porter.Port<IW3::AssetMaterial>("hud_blend"));
            porter.Complete();
        }

        CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetVertexShader>("trivial_vertcol_simple.hlsl") == existing);
        const auto* addedTechset = destination.m_zone->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d");
        REQUIRE(addedTechset);
        CHECK(std::ranges::find(addedTechset->m_dependencies, existing) != addedTechset->m_dependencies.end());

        const auto loadedZone = WriteAndLoad(destination);
        stock.reset();
        const auto* loadedTechset = loadedZone->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d");
        REQUIRE(loadedTechset);
        CHECK(!porting::iw3_iw4::Check2dTechset(*loadedTechset->Asset(), ZoneLookup(*loadedZone)));
    }

    TEST_CASE("A destination shader of the same name with other contents refuses the stock one", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "ConflictingShaderSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud_blend", image, techset);

        Destination destination(GameId::IW4, "ConflictingShaderIW4");
        auto* shader =
            MakeShader<IW4::MaterialPixelShader>(*destination.m_zone, "trivial_vertcol_simple.hlsl", porting::iw3_iw4::IW4_TRIVIAL_VERTCOL_SIMPLE_PS, true);
        destination.m_zone->m_pools.AddAsset(IW4::ASSET_TYPE_PIXELSHADER, shader->name, shader, {}, {}, {});

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetMaterial>("hud_blend"));
        CHECK(destination.m_zone->InvalidationReason().ends_with(
            R"(zone "ConflictingShaderIW4" already contains another asset in place of IW4 pixelshader "trivial_vertcol_simple.hlsl" of zone "StockIW4")"));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetTechniqueSet>("2d"));
    }

    TEST_CASE("2d materials that the derivation rules don't cover are refused", "[porting][iw3][iw4][material]")
    {
        const auto [spec, error] = GENERATE(
            std::pair{Material2dSpec{.m_with_color_map = false}, "it has no color map"},
            std::pair{Material2dSpec{.m_sort_key = 59}, "its sort key 59 has no known IW4 counterpart for the 2d technique set"},
            std::pair{Material2dSpec{.m_game_flags = 2}, "its game flags 0x2 are not one of 0, 0x4 and 0x8"},
            std::pair{Material2dSpec{.m_atlas_rows = 2}, "it has a texture atlas"},
            std::pair{Material2dSpec{.m_state_bits_0 = 0x19285178u}, "its blend function reads the destination alpha, which each game writes in its own way"},
            std::pair{Material2dSpec{.m_state_bits_0 = 0x19285125u},
                      "its blend function is custom, so the separate alpha blend of the IW4 material is unknown"},
            std::pair{Material2dSpec{.m_state_bits_0 = 0x18125165u}, "its first state bits word 0x18125165 is not one the 2d state map produces"});
        CAPTURE(error);

        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "UncoveredSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud", image, techset, spec);

        Destination destination(GameId::IW4, "UncoveredIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetMaterial>("hud"));
        CHECK(destination.m_zone->InvalidationReason() == std::format(R"(Could not port IW3 material "hud" of zone "UncoveredSource": {})", error));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }

    TEST_CASE("IW4 2d materials that IW3 can't draw the same way are refused", "[porting][iw4][iw3][material]")
    {
        const auto [spec, error] = GENERATE(
            std::pair{Material2dSpec{.m_sort_key = 53}, "its sort key 53 has no known IW3 counterpart for the 2d technique set"},
            std::pair{Material2dSpec{.m_state_bits_0 = 0x58125165u}, "it writes gamma, which IW3 can't"},
            std::pair{Material2dSpec{.m_state_bits_0 = 0x98125165u}, "it draws wireframe, which the IW3 2d state map turns off"},
            std::pair{Material2dSpec{.m_state_bits_0 = 0x18125187u}, "its blend function reads the destination alpha, which each game writes in its own way"});
        CAPTURE(error);

        auto stock = CreateSourceZone(GameId::IW3, "StockIW3");
        AddIW3Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW4, "UncoveredIW4Source");
        auto* techset = AddIW4Techset2d(*source);
        auto* image = AddIW4Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW4Material2d(*source, "hud", image, techset, spec);

        Destination destination(GameId::IW3, "UncoveredIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW4::AssetMaterial>("hud"));
        CHECK(destination.m_zone->InvalidationReason() == std::format(R"(Could not port IW4 material "hud" of zone "UncoveredIW4Source": {})", error));
    }

    TEST_CASE("2d material names with a technique set prefix are refused", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);

        auto source = CreateSourceZone(GameId::IW3, "PrefixSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "mc/hud", image, techset);

        Destination destination(GameId::IW4, "PrefixIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(!porter.Port<IW3::AssetMaterial>("mc/hud"));
        CHECK(destination.m_zone->InvalidationReason().ends_with("its name carries a technique set prefix, which no material of the 2d technique set has"));
    }

    TEST_CASE("A porter of a zone keeps its destination stock", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "StockIW4");
        AddIW4Techset2d(*stock);
        auto otherStock = CreateSourceZone(GameId::IW4, "OtherStockIW4");

        auto source = CreateSourceZone(GameId::IW3, "StockScopeSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "hud_icon", EmbeddedSpec(1));
        AddIW3Material2d(*source, "hud_a", image, techset);
        AddIW3Material2d(*source, "hud_b", image, techset);

        Destination destination(GameId::IW4, "StockScopeIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(porter.Port<IW3::AssetMaterial>("hud_a"));

        porting::AssetPorter otherPorter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({otherStock.get()}));
        REQUIRE(!otherPorter.Port<IW3::AssetMaterial>("hud_b"));
        CHECK(destination.m_zone->InvalidationReason() == R"(Zone "StockScopeIW4" is already ported from another source scope)");
    }

    TEST_CASE("An IW3 material ports to IW4 under the name it is asked for when the destination loads its own name", "[porting][iw3][iw4][material]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "MaterialRenameStock");
        auto* stockTechset = AddIW4Techset2d(*stock);
        auto* stockImage = AddIW4Image(*stock, "faction_icon_stock", EmbeddedSpec(3));
        AddIW4Material2d(*stock, "faction_icon", stockImage, stockTechset);
        AddIW4Material2d(*stock, "faction_icon_taken", stockImage, stockTechset);

        Destination destination(GameId::IW4, "MaterialRenameIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "MaterialRenameSource");
            auto* techset = AddIW3Techset2d(*source);
            auto* image = AddIW3Image(*source, "faction_icon_silver", EmbeddedSpec(3));
            AddIW3Material2d(*source, "faction_icon", image, techset);

            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto renamed = porter.PortAs<IW3::AssetMaterial>("faction_icon", "faction_icon_silver");
            if (!renamed)
                FAIL(renamed.error());
            CHECK((*renamed)->m_name == "faction_icon_silver");
            const auto again = porter.PortAs<IW3::AssetMaterial>("faction_icon", "faction_icon_silver");
            REQUIRE(again);
            CHECK(*again == *renamed);
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* material = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("faction_icon_silver");
        const auto* image = loadedZone->m_pools.GetAsset<IW4::AssetImage>("faction_icon_silver");
        REQUIRE(material);
        REQUIRE(image);
        CHECK(std::string(material->Asset()->info.name) == "faction_icon_silver");
        CheckColorMap(*material->Asset(), image->Asset(), 2);
        CHECK(!loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("faction_icon"));

        const auto refused = [&stock](const std::string& destinationName, const std::string& expected)
        {
            Destination refusedDestination(GameId::IW4, "MaterialRenameRefusedIW4");
            auto source = CreateSourceZone(GameId::IW3, "MaterialRenameRefusedSource");
            auto* techset = AddIW3Techset2d(*source);
            AddIW3Material2d(*source, "faction_icon", AddIW3Image(*source, "faction_icon_silver", EmbeddedSpec(3)), techset);
            porting::AssetPorter porter(porting::SourceScope(*source), refusedDestination.m_context, porting::DestinationStock({stock.get()}));
            const auto result = porter.PortAs<IW3::AssetMaterial>("faction_icon", destinationName);
            REQUIRE(!result);
            INFO(result.error());
            CHECK(result.error().contains(expected));
            CHECK(!refusedDestination.m_zone->IsValid());
        };
        refused("faction_icon", R"(it would replace IW4 material "faction_icon" of zone "MaterialRenameStock")");
        refused("faction_icon_taken", R"(it would replace IW4 material "faction_icon_taken" of zone "MaterialRenameStock")");
        refused("", "as an empty name");
    }
} // namespace
