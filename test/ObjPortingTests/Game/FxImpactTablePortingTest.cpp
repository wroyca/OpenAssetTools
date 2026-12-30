#include "FxTestUtils.h"
#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Game/IW3IW4/ImpactTableTransfer.h"
#include "Game/IW4/FX/FxConstantsIW4.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/MaterialConstantsIW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockTestUtils.h"
#include "ZoneWriting.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace porting_test;
using namespace fx_test;

namespace
{
    template<typename Effect_t> struct ImpactGame;

    template<> struct ImpactGame<IW3::FxEffectDef>
    {
        using Table = IW3::FxImpactTable;
        using Entry = IW3::FxImpactEntry;
        using Asset = IW3::AssetImpactFx;
        static constexpr auto GAME = GameId::IW3;
        static constexpr asset_type_t IMPACT = IW3::ASSET_TYPE_IMPACT_FX;
        static constexpr std::size_t ROWS = 12u;
        static constexpr std::size_t SURFACES = 29u;

        static std::string RowName(const std::size_t row)
        {
            return IW3::fx_constants::IMPACT_TYPE_NAMES[row];
        }

        static std::string SurfaceName(const std::size_t surface)
        {
            return IW3::surfaceTypeNames[surface];
        }
    };

    template<> struct ImpactGame<IW4::FxEffectDef>
    {
        using Table = IW4::FxImpactTable;
        using Entry = IW4::FxImpactEntry;
        using Asset = IW4::AssetImpactFx;
        static constexpr auto GAME = GameId::IW4;
        static constexpr asset_type_t IMPACT = IW4::ASSET_TYPE_IMPACT_FX;
        static constexpr std::size_t ROWS = 15u;
        static constexpr std::size_t SURFACES = 31u;

        static std::string RowName(const std::size_t row)
        {
            return IW4::fx_constants::IMPACT_TYPE_NAMES[row];
        }

        static std::string SurfaceName(const std::size_t surface)
        {
            return IW4::surfaceTypeNames[surface];
        }
    };

    constexpr std::size_t FLESH_TYPES = 4u;

    template<typename Effect_t> std::string ColumnName(const std::size_t column)
    {
        using Game = ImpactGame<Effect_t>;
        if (column < Game::SURFACES)
            return Game::SurfaceName(column);
        return IW3::fx_constants::FLESH_TYPE_NAMES[column - Game::SURFACES];
    }

    template<typename Effect_t> auto& Cell(typename ImpactGame<Effect_t>::Entry& entry, const std::size_t column)
    {
        return column < ImpactGame<Effect_t>::SURFACES ? entry.nonflesh[column] : entry.flesh[column - ImpactGame<Effect_t>::SURFACES];
    }

    template<typename Effect_t> const Effect_t* Cell(const typename ImpactGame<Effect_t>::Entry& entry, const std::size_t column)
    {
        return column < ImpactGame<Effect_t>::SURFACES ? entry.nonflesh[column] : entry.flesh[column - ImpactGame<Effect_t>::SURFACES];
    }

    template<typename Effect_t> std::string CellEffectName(const std::size_t row, const std::size_t column)
    {
        return std::format("fx/{}/{}", ImpactGame<Effect_t>::RowName(row), ColumnName<Effect_t>(column));
    }

    template<typename Effect_t> class ImpactSource
    {
    public:
        explicit ImpactSource(Zone& zone, const int firstSeed = 1)
            : m_zone(zone),
              m_seed(firstSeed)
        {
        }

        XAssetInfoGeneric* Effect(const std::string& name, const std::vector<std::string>& children = {}, const int type = FxGame<Effect_t>::OMNI)
        {
            if (auto* existing = m_zone.m_pools.GetAsset(FxGame<Effect_t>::FX, name))
                return existing;
            auto elem = MakeElem<Effect_t>(m_zone, type, m_seed++);
            if (!children.empty())
                SetReference<Effect_t>(m_zone, elem.effectOnDeath, children[0]);
            AddEffect<Effect_t>(m_zone, name, {}, {elem});
            return m_zone.m_pools.GetAsset(FxGame<Effect_t>::FX, name);
        }

        XAssetInfoGeneric* Table(const std::string& name, const std::function<XAssetInfoGeneric*(std::size_t row, std::size_t column)>& effectOf)
        {
            using Game = ImpactGame<Effect_t>;
            auto& memory = m_zone.Memory();
            auto* table = memory.Alloc<typename Game::Table>();
            table->name = memory.Dup(name.c_str());
            table->table = memory.Alloc<typename Game::Entry>(Game::ROWS);
            std::vector<XAssetInfoGeneric*> dependencies;
            for (auto row = 0uz; row < Game::ROWS; row++)
            {
                for (auto column = 0uz; column < Game::SURFACES + FLESH_TYPES; column++)
                {
                    auto* effect = effectOf(row, column);
                    if (!effect)
                        continue;
                    Cell<Effect_t>(table->table[row], column) = static_cast<Effect_t*>(effect->m_ptr);
                    if (std::ranges::find(dependencies, effect) == dependencies.end())
                        dependencies.emplace_back(effect);
                }
            }
            return m_zone.m_pools.AddAsset(Game::IMPACT, name, table, std::move(dependencies), {}, {});
        }

    private:
        Zone& m_zone;
        int m_seed;
    };

    template<typename Effect_t> XAssetInfoGeneric* FullTable(Zone& zone, const std::string& name = "")
    {
        ImpactSource<Effect_t> source(zone);
        return source.Table(name,
                            [&source](const std::size_t row, const std::size_t column)
                            {
                                return source.Effect(CellEffectName<Effect_t>(row, column));
                            });
    }

    template<typename Effect_t> std::optional<std::pair<std::size_t, std::size_t>> SourceCell(const std::size_t row, const std::size_t column)
    {
        using Source = ImpactGame<Effect_t>;
        using Destination = ImpactGame<Other<Effect_t>>;
        std::optional<std::size_t> sourceRow;
        for (auto candidate = 0uz; candidate < Source::ROWS; candidate++)
        {
            if (Source::RowName(candidate) == Destination::RowName(row))
                sourceRow = candidate;
        }
        std::optional<std::size_t> sourceColumn;
        for (auto candidate = 0uz; candidate < Source::SURFACES + FLESH_TYPES; candidate++)
        {
            if (ColumnName<Effect_t>(candidate) == ColumnName<Other<Effect_t>>(column))
                sourceColumn = candidate;
        }
        if (!sourceRow || !sourceColumn)
            return std::nullopt;
        return std::make_pair(*sourceRow, *sourceColumn);
    }

    template<typename Effect_t> bool SourceCellInDestination(const std::size_t row, const std::size_t column)
    {
        for (auto destinationRow = 0uz; destinationRow < ImpactGame<Other<Effect_t>>::ROWS; destinationRow++)
        {
            for (auto destinationColumn = 0uz; destinationColumn < ImpactGame<Other<Effect_t>>::SURFACES + FLESH_TYPES; destinationColumn++)
            {
                if (SourceCell<Effect_t>(destinationRow, destinationColumn) == std::make_pair(row, column))
                    return true;
            }
        }
        return false;
    }

    template<typename Effect_t> const typename ImpactGame<Other<Effect_t>>::Table& LoadedTable(const Zone& zone, const std::string& name)
    {
        const auto* info = zone.m_pools.GetAssetOrAssetReference(ImpactGame<Other<Effect_t>>::IMPACT, name);
        REQUIRE(info);
        REQUIRE(!info->IsReference());
        return *static_cast<const typename ImpactGame<Other<Effect_t>>::Table*>(info->m_ptr);
    }

    template<typename Effect_t> const Other<Effect_t>* Registered(const Zone& zone, const std::string& name)
    {
        const auto* info = zone.m_pools.GetAssetOrAssetReference(FxGame<Other<Effect_t>>::FX, name);
        return info ? static_cast<const Other<Effect_t>*>(info->m_ptr) : nullptr;
    }

    template<typename Effect_t> std::string PortTableError(Zone& source, const std::string& name, porting::DestinationStock stock = ComparisonStock({}))
    {
        Destination destination(ImpactGame<Other<Effect_t>>::GAME, "ImpactRefused");
        porting::AssetPorter porter(porting::SourceScope(source), destination.m_context, std::move(stock));
        const auto ported = porter.Port(ImpactGame<Effect_t>::IMPACT, name);
        REQUIRE(!ported);
        CHECK(!destination.m_zone->IsValid());
        CHECK(ported.error().contains(destination.m_zone->InvalidationReason()));
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
        return ported.error();
    }

    template<typename Effect_t> void CheckEveryCellKept()
    {
        using Destination_t = ImpactGame<Other<Effect_t>>;
        Destination destination(Destination_t::GAME, "ImpactCells", true);
        std::set<std::string> sourceEffects;
        {
            auto source = CreateSourceZone(ImpactGame<Effect_t>::GAME, "ImpactSource");
            FullTable<Effect_t>(*source);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ComparisonStock({}));
            const auto ported = porter.Port(ImpactGame<Effect_t>::IMPACT, "");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
            for (const auto* asset : source->m_pools)
            {
                if (asset->m_type == FxGame<Effect_t>::FX)
                    sourceEffects.emplace(asset->m_name);
            }
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& table = LoadedTable<Effect_t>(*loaded, "");
        std::set<std::string> used;
        for (auto row = 0uz; row < Destination_t::ROWS; row++)
        {
            for (auto column = 0uz; column < Destination_t::SURFACES + FLESH_TYPES; column++)
            {
                CAPTURE(Destination_t::RowName(row), ColumnName<Other<Effect_t>>(column));
                const auto* effect = Cell<Other<Effect_t>>(table.table[row], column);
                const auto sourceCell = SourceCell<Effect_t>(row, column);
                if (!sourceCell)
                {
                    CHECK(effect == nullptr);
                    continue;
                }
                const auto expected = CellEffectName<Effect_t>(sourceCell->first, sourceCell->second);
                REQUIRE(effect);
                CHECK(std::string(effect->name) == expected);
                CHECK(effect == Registered<Effect_t>(*loaded, expected));
                used.emplace(expected);
            }
        }

        for (const auto& name : sourceEffects)
        {
            CAPTURE(name);
            CHECK((Registered<Effect_t>(*loaded, name) != nullptr) == used.contains(name));
        }
    }

    TEST_CASE("IW3 impact tables keep every category and surface in IW4", "[porting][iw3][iw4][impactfx]")
    {
        CheckEveryCellKept<IW3::FxEffectDef>();
    }

    TEST_CASE("IW4 impact tables keep every category and surface IW3 can select", "[porting][iw4][iw3][impactfx]")
    {
        CheckEveryCellKept<IW4::FxEffectDef>();
    }

    template<typename Effect_t> void CheckSharedAndNull()
    {
        using Source_t = ImpactGame<Effect_t>;
        Destination destination(ImpactGame<Other<Effect_t>>::GAME, "ImpactShared", true);
        {
            auto zone = CreateSourceZone(Source_t::GAME, "ImpactSharedSource");
            ImpactSource<Effect_t> source(*zone);
            source.Effect("fx/shared_child");
            source.Effect("fx/shared", {"fx/shared_child"});
            source.Effect("fx/other");
            source.Table("",
                         [&source](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
                         {
                             if ((row + column) % 3u == 0u)
                                 return nullptr;
                             return source.Effect(row == 0u && column == 5u ? "fx/other" : "fx/shared");
                         });
            porting::AssetPorter porter(porting::SourceScope(*zone), destination.m_context, ComparisonStock({}));
            if (const auto ported = porter.Port(Source_t::IMPACT, ""); !ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& table = LoadedTable<Effect_t>(*loaded, "");
        const auto* shared = Registered<Effect_t>(*loaded, "fx/shared");
        REQUIRE(shared);
        CHECK(std::string(shared->elemDefs[0].effectOnDeath.name) == "fx/shared_child");
        CHECK(Registered<Effect_t>(*loaded, "fx/shared_child"));
        for (auto row = 0uz; row < Source_t::ROWS; row++)
        {
            const auto destinationRow = [row]
            {
                for (auto candidate = 0uz; candidate < ImpactGame<Other<Effect_t>>::ROWS; candidate++)
                {
                    if (ImpactGame<Other<Effect_t>>::RowName(candidate) == Source_t::RowName(row))
                        return std::optional<std::size_t>(candidate);
                }
                return std::optional<std::size_t>();
            }();
            if (!destinationRow)
                continue;
            for (auto column = 0uz; column < 29u + FLESH_TYPES; column++)
            {
                const auto sourceColumn = column < 29u ? column : Source_t::SURFACES + column - 29u;
                const auto destinationColumn = column < 29u ? column : ImpactGame<Other<Effect_t>>::SURFACES + column - 29u;
                CAPTURE(row, column);
                const auto* effect = Cell<Other<Effect_t>>(table.table[*destinationRow], destinationColumn);
                if ((row + sourceColumn) % 3u == 0u)
                    CHECK(effect == nullptr);
                else if (row == 0u && sourceColumn == 5u)
                    CHECK(effect == Registered<Effect_t>(*loaded, "fx/other"));
                else
                    CHECK(effect == shared);
            }
        }
    }

    TEST_CASE("IW3 impact entries sharing an effect share its IW4 port, and null entries stay null", "[porting][iw3][iw4][impactfx]")
    {
        CheckSharedAndNull<IW3::FxEffectDef>();
    }

    TEST_CASE("IW4 impact entries sharing an effect share its IW3 port, and null entries stay null", "[porting][iw4][iw3][impactfx]")
    {
        CheckSharedAndNull<IW4::FxEffectDef>();
    }

    struct PrivateImpactZones
    {
        std::unique_ptr<Zone> m_source = CreateSourceZone(GameId::IW3, "ImpactPrivateSource");
        std::unique_ptr<Zone> m_stock = CreateSourceZone(GameId::IW4, "ImpactPrivateStock");

        PrivateImpactZones()
        {
            ImpactSource<IW3::FxEffectDef> source(*m_source, 1);
            source.Effect("fx/leaf");
            source.Effect("fx/hit", {"fx/leaf"});
            source.Effect("fx/free");
            const auto effectOf = [&source](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
            {
                if (column == 0u)
                    return source.Effect("fx/hit");
                if (column == 1u && row < 2u)
                    return source.Effect("fx/free");
                return nullptr;
            };
            source.Table("", effectOf);
            source.Table("default", effectOf);

            ImpactSource<IW4::FxEffectDef> stock(*m_stock, 50);
            stock.Effect("fx/leaf");
            stock.Effect("fx/hit");
            stock.Table("",
                        [&stock](std::size_t, std::size_t) -> XAssetInfoGeneric*
                        {
                            return stock.Effect("fx/hit");
                        });
            stock.Table("default",
                        [](std::size_t, std::size_t) -> XAssetInfoGeneric*
                        {
                            return nullptr;
                        });
        }

        porting::DestinationStock Stock() const
        {
            return porting::DestinationStock({m_stock.get()});
        }
    };

    TEST_CASE("Ordinary impact table requests refuse the public table name stock loads", "[porting][iw3][iw4][impactfx][private]")
    {
        PrivateImpactZones zones;
        const auto error = PortTableError<IW3::FxEffectDef>(*zones.m_source, "", zones.Stock());
        CHECK(error.contains("which the destination namespace loads under that name"));
        CHECK(error.contains("can't be used:"));
    }

    TEST_CASE("Impact tables sharing an effect graph share private effect identities", "[porting][iw3][iw4][impactfx][private]")
    {
        Destination destination(GameId::IW4, "ImpactPrivate", true);
        std::map<std::string, std::string> together;
        std::map<std::string, std::string> separately;
        {
            PrivateImpactZones zones;
            {
                porting::AssetPorter porter(porting::SourceScope(*zones.m_source), destination.m_context, zones.Stock());
                const auto mapping = porter.PortPrivate<IW3::AssetImpactFx>({""});
                if (!mapping)
                    FAIL(mapping.error());
                together.insert(mapping->begin(), mapping->end());
            }
            {
                porting::AssetPorter porter(porting::SourceScope(*zones.m_source), destination.m_context, zones.Stock());
                const auto mapping = porter.PortPrivate<IW3::AssetImpactFx>({"default"});
                if (!mapping)
                    FAIL(mapping.error());
                separately.insert(mapping->begin(), mapping->end());
                CHECK(porter.DestinationNameOf(IW3::ASSET_TYPE_FX, "fx/hit") == together.at("fx/hit"));
                porter.Complete();
            }
            CHECK(zones.m_stock->m_pools.GetAsset<IW4::AssetImpactFx>("")->Asset()->table[0].nonflesh[0]
                  == zones.m_stock->m_pools.GetAsset<IW4::AssetFx>("fx/hit")->Asset());
        }

        CHECK(together.at("").starts_with("porting_iw3_"));
        CHECK(separately.at("default").starts_with("porting_iw3_"));
        CHECK(together.at("fx/hit").starts_with("porting_iw3_"));
        CHECK(together.at("fx/leaf").starts_with("porting_iw3_"));
        CHECK(together.at("fx/free") == "fx/free");
        CHECK(separately.at("fx/hit") == together.at("fx/hit"));
        CHECK(separately.at("fx/leaf") == together.at("fx/leaf"));

        const auto loaded = WriteAndLoad(destination);
        const auto& first = LoadedTable<IW3::FxEffectDef>(*loaded, together.at(""));
        const auto& second = LoadedTable<IW3::FxEffectDef>(*loaded, separately.at("default"));
        const auto* hit = Registered<IW3::FxEffectDef>(*loaded, together.at("fx/hit"));
        REQUIRE(hit);
        CHECK(std::string(hit->elemDefs[0].effectOnDeath.name) == together.at("fx/leaf"));
        CHECK(Registered<IW3::FxEffectDef>(*loaded, together.at("fx/leaf")));
        for (const auto* table : {&first, &second})
        {
            CHECK(table->table[0].nonflesh[0] == hit);
            CHECK(table->table[14].nonflesh[0] == hit);
            CHECK(table->table[4].nonflesh[0] == nullptr);
            CHECK(table->table[7].nonflesh[0] == nullptr);
            CHECK(table->table[11].nonflesh[0] == nullptr);
            CHECK(table->table[0].nonflesh[1] == Registered<IW3::FxEffectDef>(*loaded, "fx/free"));
        }
        CHECK(loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_IMPACT_FX, "") == nullptr);
        CHECK(loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, "fx/hit") == nullptr);
    }

    TEST_CASE("Impact tables refuse an entry whose effect can't be ported, naming the entry", "[porting][iw3][iw4][impactfx]")
    {
        {
            auto zone = CreateSourceZone(GameId::IW3, "ImpactMissing");
            ImpactSource<IW3::FxEffectDef> source(*zone);
            auto* missing = zone->m_pools.AddAsset(IW3::ASSET_TYPE_FX, ",fx/missing", zone->Memory().Alloc<IW3::FxEffectDef>(), {}, {}, {});
            static_cast<IW3::FxEffectDef*>(missing->m_ptr)->name = zone->Memory().Dup(",fx/missing");
            source.Table("",
                         [missing](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
                         {
                             return row == 2u && column == 5u ? missing : nullptr;
                         });
            const auto error = PortTableError<IW3::FxEffectDef>(*zone, "");
            CHECK(error.starts_with(R"(Could not port IW3 impactfx "" of zone "ImpactMissing": its bullet_large_normal entry for surface concrete: )"));
            CHECK(error.contains("fx/missing"));
        }
        {
            auto zone = CreateSourceZone(GameId::IW4, "ImpactUnsupported");
            ImpactSource<IW4::FxEffectDef> source(*zone);
            source.Effect("fx/cloud", {}, FxGame<IW4::FxEffectDef>::SPARK_CLOUD);
            source.Effect("fx/outer", {"fx/cloud"});
            source.Table("",
                         [&source](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
                         {
                             return row == 0u && column == 33u ? source.Effect("fx/outer") : nullptr;
                         });
            const auto error = PortTableError<IW4::FxEffectDef>(*zone, "");
            CHECK(error.contains("it is a spark cloud element, which IW3 has no element type for"));
            CHECK(error.contains(R"(ImpactUnsupported": its bullet_small_normal entry for flesh type flesh_head_nonfatal: )"));
        }
    }

    TEST_CASE("IW4 impact entries IW3 can never select are dropped without porting their effects", "[porting][iw4][iw3][impactfx]")
    {
        auto zone = CreateSourceZone(GameId::IW4, "ImpactKnife");
        ImpactSource<IW4::FxEffectDef> source(*zone);
        source.Effect("fx/cloud", {}, FxGame<IW4::FxEffectDef>::CLOUD);
        source.Table("",
                     [&source](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
                     {
                         return row == 11u || column == 29u ? source.Effect("fx/cloud") : nullptr;
                     });
        Destination destination(GameId::IW3, "ImpactKnife", true);
        {
            porting::AssetPorter porter(porting::SourceScope(*zone), destination.m_context, ComparisonStock({}));
            if (const auto ported = porter.Port(IW4::ASSET_TYPE_IMPACT_FX, ""); !ported)
                FAIL(ported.error());
            porter.Complete();
        }
        CHECK(destination.m_zone->m_pools.GetAssetOrAssetReference(IW3::ASSET_TYPE_FX, "fx/cloud") == nullptr);
    }

    TEST_CASE("Impact tables without entries are refused", "[porting][iw3][iw4][impactfx]")
    {
        auto zone = CreateSourceZone(GameId::IW3, "ImpactEmpty");
        auto* table = zone->Memory().Alloc<IW3::FxImpactTable>();
        table->name = zone->Memory().Dup("");
        zone->m_pools.AddAsset(IW3::ASSET_TYPE_IMPACT_FX, "", table, {}, {}, {});
        CHECK(PortTableError<IW3::FxEffectDef>(*zone, "").ends_with("it has no impact entries"));
    }

    TEST_CASE("A map's own IW3 impact table takes IW4's stock effects for the entries only IW4 has", "[porting][iw3][iw4][impactfx][map]")
    {
        auto source = CreateSourceZone(GameId::IW3, "ImpactMapSource");
        auto stock = CreateSourceZone(GameId::IW4, "ImpactMapStock");
        FullTable<IW3::FxEffectDef>(*source);
        std::map<std::pair<std::size_t, std::size_t>, std::string> expected;
        AddStockImpactEffects(*stock);
        for (const auto& cell : porting::iw3_to_iw4::STOCK_IMPACT_CELLS)
            expected.emplace(std::make_pair(cell.m_row, cell.m_column), cell.m_effect);

        Destination destination(GameId::IW4, "ImpactMap", true);
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ComparisonStock({stock.get()}));
            porter.PermitMapOwnedSingleton(IW4::ASSET_TYPE_IMPACT_FX, "");
            if (const auto ported = porter.Port(IW3::ASSET_TYPE_IMPACT_FX, ""); !ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& table = LoadedTable<IW3::FxEffectDef>(*loaded, "");
        for (auto row = 0uz; row < ImpactGame<IW4::FxEffectDef>::ROWS; row++)
        {
            for (auto column = 0uz; column < porting::iw3_iw4::ENTRY_COLUMNS<IW4::FxImpactEntry>; column++)
            {
                CAPTURE(row, column);
                const auto* effect = porting::iw3_iw4::ImpactCell(table.table[row], column);
                const auto onlyIw4 = row == 4u || row == 7u || row == 11u || column >= porting::iw3_iw4::IMPACT_COLUMNS;
                if (const auto stockCell = expected.find(std::make_pair(row, column)); stockCell != expected.end())
                {
                    REQUIRE(effect);
                    CHECK(std::string(effect->name) == "," + stockCell->second);
                    const auto* info = loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, stockCell->second);
                    REQUIRE(info);
                    CHECK(info->IsReference());
                }
                else if (onlyIw4)
                    CHECK(effect == nullptr);
                else
                    CHECK(effect != nullptr);
            }
        }
    }

    TEST_CASE("A map's own IW3 impact table is refused without IW4's stock effects, naming the entry", "[porting][iw3][iw4][impactfx][map]")
    {
        auto source = CreateSourceZone(GameId::IW3, "ImpactMapRefused");
        FullTable<IW3::FxEffectDef>(*source);
        Destination destination(GameId::IW4, "ImpactMapRefused");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ComparisonStock({}));
        porter.PermitMapOwnedSingleton(IW4::ASSET_TYPE_IMPACT_FX, "");
        const auto ported = porter.Port(IW3::ASSET_TYPE_IMPACT_FX, "");
        REQUIRE(!ported);
        CHECK(ported.error().contains("its bullet_small_normal entry for surface riotshield needs IW4's stock effect: "));
        CHECK(ported.error().contains("impacts/large_riotshield_hit"));
        CHECK(!destination.m_zone->IsValid());
    }

    template<typename Effect_t> void FillEquivalent(Zone& source, Zone& stock, const std::function<bool(std::size_t, std::size_t)>& stockOnly)
    {
        ImpactSource<Effect_t> sourceEffects(source, 1);
        ImpactSource<Other<Effect_t>> stockEffects(stock, 1);
        for (auto i = 0; i < 3; i++)
        {
            sourceEffects.Effect(std::format("fx/equal_{}", i));
            stockEffects.Effect(std::format("fx/equal_{}", i));
        }
        sourceEffects.Table("",
                            [&sourceEffects](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
                            {
                                return column < 3u ? sourceEffects.Effect(std::format("fx/equal_{}", (row + column) % 3u)) : nullptr;
                            });
        stockEffects.Table("",
                           [&stockEffects, &stockOnly](const std::size_t row, const std::size_t column) -> XAssetInfoGeneric*
                           {
                               if (stockOnly(row, column))
                                   return stockEffects.Effect("fx/equal_0");
                               if (column >= 3u)
                                   return nullptr;
                               const auto sourceCell = SourceCell<Effect_t>(row, column);
                               if (!sourceCell)
                                   return nullptr;
                               return stockEffects.Effect(std::format("fx/equal_{}", (sourceCell->first + sourceCell->second) % 3u));
                           });
    }

    TEST_CASE("An equivalent stock impact table is used in place of a copy", "[porting][iw3][iw4][impactfx][equivalence]")
    {
        {
            auto source = CreateSourceZone(GameId::IW4, "ImpactEquivalentSource");
            auto stock = CreateSourceZone(GameId::IW3, "ImpactEquivalentStock");
            FillEquivalent<IW4::FxEffectDef>(*source,
                                             *stock,
                                             [](std::size_t, std::size_t)
                                             {
                                                 return false;
                                             });
            Destination destination(GameId::IW3, "ImpactEquivalent");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto ported = porter.Port(IW4::ASSET_TYPE_IMPACT_FX, "");
            if (!ported)
                FAIL(ported.error());
            CHECK((*ported)->IsReference());
            porter.Complete();
            CHECK(destination.m_zone->m_pools.GetAssetOrAssetReference(IW3::ASSET_TYPE_FX, "fx/equal_0") == nullptr);
        }
        {
            auto source = CreateSourceZone(GameId::IW3, "ImpactEquivalentSource");
            auto stock = CreateSourceZone(GameId::IW4, "ImpactEquivalentStock");
            FillEquivalent<IW3::FxEffectDef>(*source,
                                             *stock,
                                             [](std::size_t, std::size_t)
                                             {
                                                 return false;
                                             });
            Destination destination(GameId::IW4, "ImpactEquivalent");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto ported = porter.Port(IW3::ASSET_TYPE_IMPACT_FX, "");
            if (!ported)
                FAIL(ported.error());
            CHECK((*ported)->IsReference());
            porter.Complete();
        }
    }

    TEST_CASE("Stock impact tables that select effects for IW4-only categories are not equivalent", "[porting][iw3][iw4][impactfx][equivalence]")
    {
        for (const auto& [row, column, label] : {
                 std::tuple{11uz, 0uz,  "knife_stick entry for surface default differs"           },
                 std::tuple{4uz,  1uz,  "bullet_explode entry for surface bark differs"           },
                 std::tuple{0uz,  29uz, "bullet_small_normal entry for surface riotshield differs"}
        })
        {
            CAPTURE(label);
            auto source = CreateSourceZone(GameId::IW3, "ImpactDifferentSource");
            auto stock = CreateSourceZone(GameId::IW4, "ImpactDifferentStock");
            FillEquivalent<IW3::FxEffectDef>(*source,
                                             *stock,
                                             [row, column](const std::size_t candidateRow, const std::size_t candidateColumn)
                                             {
                                                 return candidateRow == row && candidateColumn == column;
                                             });
            const auto error = PortTableError<IW3::FxEffectDef>(*source, "", porting::DestinationStock({stock.get()}));
            CHECK(error.contains(label));
            CHECK(error.contains("the converted table has no effect there"));
        }
    }

    template<typename Effect_t> const XAssetInfoGeneric* FindByPointer(const std::vector<const Zone*>& zones, const void* pointer)
    {
        for (const auto* zone : zones)
        {
            for (const auto* asset : zone->m_pools)
            {
                if (asset->m_type == FxGame<Effect_t>::FX && asset->m_ptr == pointer)
                    return asset;
            }
        }
        return nullptr;
    }

    template<typename Effect_t> void CheckStockTables(const std::string& mapName, const std::string& firstRefusal)
    {
        using Source_t = ImpactGame<Effect_t>;
        using Destination_t = ImpactGame<Other<Effect_t>>;
        const auto* sourceVariable = FxGame<Effect_t>::STOCK_VARIABLE;
        const auto* destinationVariable = FxGame<Other<Effect_t>>::STOCK_VARIABLE;
        if (!std::getenv(sourceVariable) || !std::getenv(destinationVariable))
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const auto destinationCode = stock_material_test::LoadZone(destinationVariable, "code_post_gfx_mp");
        const auto destinationCommon = stock_material_test::LoadZone(destinationVariable, "common_mp");
        const auto resources = stock_test::LoadResources(std::filesystem::path(std::getenv(sourceVariable)) / "main");
        const porting::DestinationStock stock({destinationCode.get(), destinationCommon.get()});

        {
            const auto code = stock_material_test::LoadZone(sourceVariable, "code_post_gfx_mp");
            Destination destination(Destination_t::GAME, "ImpactStockDefault");
            porting::AssetPorter porter(porting::SourceScope(*code), destination.m_context, stock);
            const auto ported = porter.Port(Source_t::IMPACT, "default");
            if (!ported)
                FAIL(ported.error());
            CHECK((*ported)->IsReference());
        }

        std::vector<std::unique_ptr<Zone>> zones;
        std::vector<const Zone*> dependencies;
        for (const auto& dependency : stock_test::DependencyZones(mapName))
            dependencies.emplace_back(zones.emplace_back(stock_material_test::LoadZone(sourceVariable, dependency)).get());
        const auto map = stock_material_test::LoadZone(sourceVariable, mapName);
        {
            Destination destination(Destination_t::GAME, "ImpactStockMap");
            porting::AssetPorter porter(porting::SourceScope(*map, dependencies, resources.get()),
                                        destination.m_context,
                                        ComparisonStock({destinationCode.get(), destinationCommon.get()}));
            const auto ported = porter.Port(Source_t::IMPACT, "");
            REQUIRE(!ported);
            CHECK(ported.error().contains(firstRefusal));
            CHECK(!destination.m_zone->IsValid());
        }

        auto scopeZones = dependencies;
        scopeZones.emplace_back(map.get());
        const auto& original = *map->m_pools.template GetAsset<typename Source_t::Asset>("")->Asset();
        auto subsetZone = CreateSourceZone(Source_t::GAME, "ImpactStockSubset");
        auto& memory = subsetZone->Memory();
        auto* subset = memory.template Alloc<typename Source_t::Table>();
        subset->name = memory.Dup("");
        subset->table = memory.template Alloc<typename Source_t::Entry>(Source_t::ROWS);
        std::vector<XAssetInfoGeneric*> effects;
        std::map<const void*, bool> converts;
        auto kept = 0u;
        auto cleared = 0u;
        for (auto row = 0uz; row < Source_t::ROWS; row++)
        {
            for (auto column = 0uz; column < Source_t::SURFACES + FLESH_TYPES; column++)
            {
                const auto* effect = Cell<Effect_t>(original.table[row], column);
                if (!effect || !SourceCellInDestination<Effect_t>(row, column))
                    continue;
                const auto* info = FindByPointer<Effect_t>(scopeZones, effect);
                REQUIRE(info);
                auto [known, inserted] = converts.try_emplace(effect, false);
                if (inserted)
                {
                    Destination single(Destination_t::GAME, "ImpactStockEffect");
                    porting::AssetPorter porter(porting::SourceScope(*map, dependencies, resources.get()),
                                                single.m_context,
                                                ComparisonStock({destinationCode.get(), destinationCommon.get()}));
                    known->second = porter.Port(*info).has_value();
                }
                if (!known->second)
                {
                    cleared++;
                    continue;
                }
                kept++;
                Cell<Effect_t>(subset->table[row], column) = const_cast<Effect_t*>(effect);
                if (std::ranges::find(effects, info) == effects.end())
                    effects.emplace_back(const_cast<XAssetInfoGeneric*>(info));
            }
        }
        subsetZone->m_pools.AddAsset(Source_t::IMPACT, "", subset, std::move(effects), {}, {});
        CHECK(kept > 0u);
        CHECK(cleared > 0u);

        Destination destination(Destination_t::GAME, "ImpactStockSubset", true);
        {
            porting::AssetPorter porter(porting::SourceScope(*subsetZone, scopeZones, resources.get()),
                                        destination.m_context,
                                        ComparisonStock({destinationCode.get(), destinationCommon.get()}));
            const auto ported = porter.Port(Source_t::IMPACT, "");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }
        const auto loaded = WriteAndLoad(destination);
        const auto& table = LoadedTable<Effect_t>(*loaded, "");
        auto checked = 0u;
        for (auto row = 0uz; row < Destination_t::ROWS; row++)
        {
            for (auto column = 0uz; column < Destination_t::SURFACES + FLESH_TYPES; column++)
            {
                const auto* effect = Cell<Other<Effect_t>>(table.table[row], column);
                const auto sourceCell = SourceCell<Effect_t>(row, column);
                const auto* expected = sourceCell ? Cell<Effect_t>(subset->table[sourceCell->first], sourceCell->second) : nullptr;
                CAPTURE(Destination_t::RowName(row), ColumnName<Other<Effect_t>>(column));
                if (!expected)
                {
                    CHECK(effect == nullptr);
                    continue;
                }
                REQUIRE(effect);
                const auto name = std::string(expected->name[0] == ',' ? expected->name + 1 : expected->name);
                CHECK(std::string(effect->name) == name);
                CHECK(effect == Registered<Effect_t>(*loaded, name));
                checked++;
            }
        }
        CHECK(checked == kept);
    }

    TEST_CASE("Stock IW3 impact tables port to IW4 where their effects do", "[porting][iw3][iw4][impactfx][stockzones]")
    {
        CheckStockTables<IW3::FxEffectDef>("mp_citystreets", "its bullet_small_normal entry for surface ice: ");
    }

    TEST_CASE("Stock IW4 impact tables port to IW3 where their effects do", "[porting][iw4][iw3][impactfx][stockzones]")
    {
        CheckStockTables<IW4::FxEffectDef>("mp_brecourt", "its bullet_small_normal entry for surface dirt: ");
    }
} // namespace
