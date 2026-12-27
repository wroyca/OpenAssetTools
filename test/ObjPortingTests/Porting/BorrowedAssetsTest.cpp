#include "Porting/BorrowedAssets.h"

#include "Game/IW4/IW4.h"
#include "PortingTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace porting_test;

namespace
{
    template<typename Asset_t> XAssetInfoGeneric* Add(Zone& zone, const asset_type_t type, const std::string& name, std::vector<XAssetInfoGeneric*> dependencies = {})
    {
        auto* asset = zone.Memory().Alloc<Asset_t>();
        return zone.m_pools.AddAsset(type, name, asset, std::move(dependencies), {}, {});
    }

    XAssetInfoGeneric* Reference(Zone& zone, const asset_type_t type, const std::string& name)
    {
        return zone.m_pools.AddAsset(type, "," + name, nullptr, {}, {}, {});
    }

    struct Lending
    {
        std::unique_ptr<Zone> m_stock = CreateSourceZone(GameId::IW4, "lend_stock");
        std::unique_ptr<Zone> m_lender = CreateSourceZone(GameId::IW4, "lender");
        std::unique_ptr<Zone> m_second = CreateSourceZone(GameId::IW4, "second_lender");
    };

    Lending CreateLending(const bool stockTechset)
    {
        Lending lending;
        if (stockTechset)
            Add<IW4::MaterialTechniqueSet>(*lending.m_stock, IW4::ASSET_TYPE_TECHNIQUE_SET, "lend_techset");
        Add<IW4::GfxImage>(*lending.m_stock, IW4::ASSET_TYPE_IMAGE, "stock_image");

        auto* techset = Reference(*lending.m_lender, IW4::ASSET_TYPE_TECHNIQUE_SET, "lend_techset");
        auto* stockImage = Reference(*lending.m_lender, IW4::ASSET_TYPE_IMAGE, "stock_image");
        auto* image = Add<IW4::GfxImage>(*lending.m_lender, IW4::ASSET_TYPE_IMAGE, "lent_image");
        auto* material = Add<IW4::Material>(*lending.m_lender, IW4::ASSET_TYPE_MATERIAL, "lent_material", {techset, stockImage, image});
        auto* secondMaterial = Reference(*lending.m_lender, IW4::ASSET_TYPE_MATERIAL, "second_material");
        Add<IW4::FxEffectDef>(*lending.m_lender, IW4::ASSET_TYPE_FX, "lent/effect", {material, secondMaterial});
        Add<IW4::Material>(*lending.m_second, IW4::ASSET_TYPE_MATERIAL, "second_material");
        return lending;
    }

    std::expected<std::unique_ptr<Zone>, std::string> Borrow(const Lending& lending, const std::vector<porting::BorrowRequest>& requests)
    {
        const std::vector<const Zone*> lenders{lending.m_lender.get(), lending.m_second.get()};
        const std::vector<asset_type_t> stockOnly{IW4::ASSET_TYPE_TECHNIQUE_SET};
        return porting::CreateBorrowedZone(porting::DestinationStock({lending.m_stock.get()}), lenders, requests, stockOnly);
    }

    TEST_CASE("A borrowed asset brings the parts of its closure the destination stock lacks, and nothing the stock holds", "[porting][borrow]")
    {
        const auto lending = CreateLending(true);
        const auto zone = Borrow(lending, {{IW4::ASSET_TYPE_FX, "lent/effect", "lender"}});
        if (!zone)
            FAIL(zone.error());
        CHECK((*zone)->m_name == porting::BORROWED_ASSET_ZONE);
        CHECK((*zone)->m_pools.GetAsset(IW4::ASSET_TYPE_FX, "lent/effect"));
        CHECK((*zone)->m_pools.GetAsset(IW4::ASSET_TYPE_MATERIAL, "lent_material"));
        CHECK((*zone)->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "lent_image"));
        CHECK((*zone)->m_pools.GetAsset(IW4::ASSET_TYPE_MATERIAL, "second_material"));
        CHECK(!(*zone)->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "stock_image"));
        CHECK(!(*zone)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "lend_techset"));
        CHECK(lending.m_lender->m_pools.GetAsset(IW4::ASSET_TYPE_FX, "lent/effect"));
    }

    TEST_CASE("A borrowed asset that needs a stock-only asset the destination stock lacks is refused", "[porting][borrow]")
    {
        const auto lending = CreateLending(false);
        const auto zone = Borrow(lending, {{IW4::ASSET_TYPE_FX, "lent/effect", "lender"}});
        REQUIRE(!zone);
        CHECK(zone.error().contains(R"("lend_techset", which no zone of the destination stock contains, and assets of that type aren't borrowed)"));
    }

    TEST_CASE("Borrow requests that name an unloaded zone, an asset the stock holds or one the zone lacks are refused", "[porting][borrow]")
    {
        const auto lending = CreateLending(true);
        const auto unloaded = Borrow(lending, {{IW4::ASSET_TYPE_FX, "lent/effect", "elsewhere"}});
        REQUIRE(!unloaded);
        CHECK(unloaded.error().contains(R"(names zone "elsewhere", which isn't loaded)"));

        const auto held = Borrow(lending, {{IW4::ASSET_TYPE_IMAGE, "stock_image", "lender"}});
        REQUIRE(!held);
        CHECK(held.error().contains("is already in the destination stock"));

        const auto lacking = Borrow(lending, {{IW4::ASSET_TYPE_FX, "lent/other", "lender"}});
        REQUIRE(!lacking);
        CHECK(lacking.error().contains(R"(zone "lender" holds no)"));
    }
} // namespace
