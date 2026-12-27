#include "BorrowedAssets.h"

#include "Game/IGame.h"

#include <algorithm>
#include <format>

namespace porting
{
    namespace
    {
        class Borrowing
        {
        public:
            Borrowing(const DestinationStock& stock, const std::span<const Zone* const> lenders, const std::span<const asset_type_t> stockOnlyTypes, Zone& zone)
                : m_stock(stock),
                  m_lenders(lenders),
                  m_stock_only_types(stockOnlyTypes),
                  m_zone(zone),
                  m_game(*IGame::GetGameById(zone.m_game_id))
            {
            }

            std::expected<void, std::string> Borrow(const XAssetInfoGeneric& asset)
            {
                if (m_zone.m_pools.GetAsset(asset.m_type, asset.m_name))
                    return {};
                if (!asset.m_used_script_strings.empty() || !asset.m_indirect_asset_references.empty())
                    return std::unexpected(std::format("{} uses script strings or indirect asset references, which borrowed assets can't bring along", Describe(asset)));

                for (const auto* dependency : asset.m_dependencies)
                {
                    const auto name = dependency->IsReference() ? dependency->m_name.substr(1) : dependency->m_name;
                    if (m_stock.Find(dependency->m_type, name))
                        continue;
                    if (std::ranges::find(m_stock_only_types, dependency->m_type) != m_stock_only_types.end())
                    {
                        return std::unexpected(std::format(R"({} depends on {} "{}", which no zone of the destination stock contains, and assets of that type aren't borrowed)",
                                                           Describe(asset),
                                                           TypeName(dependency->m_type),
                                                           name));
                    }
                    const auto* lent = FindLent(dependency->m_type, name, asset.m_zone);
                    if (!lent)
                        return std::unexpected(std::format(R"({} depends on {} "{}", which neither the destination stock nor the lending zones contain)",
                                                           Describe(asset),
                                                           TypeName(dependency->m_type),
                                                           name));
                    if (auto borrowed = Borrow(*lent); !borrowed)
                        return borrowed;
                }

                m_zone.m_pools.AddAsset(asset.m_type, asset.m_name, asset.m_ptr, asset.m_dependencies, {}, {});
                return {};
            }

            [[nodiscard]] std::string TypeName(const asset_type_t type) const
            {
                return m_game.GetAssetTypeName(type).value_or("unknown");
            }

            [[nodiscard]] std::string Describe(const XAssetInfoGeneric& asset) const
            {
                return std::format(R"({} "{}" of zone "{}")", TypeName(asset.m_type), asset.m_name, asset.m_zone ? asset.m_zone->m_name : "");
            }

        private:
            [[nodiscard]] const XAssetInfoGeneric* FindLent(const asset_type_t type, const std::string& name, const Zone* preferred) const
            {
                if (preferred)
                {
                    const auto* asset = preferred->m_pools.GetAsset(type, name);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                for (const auto* lender : m_lenders)
                {
                    const auto* asset = lender->m_pools.GetAsset(type, name);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                return nullptr;
            }

            const DestinationStock& m_stock;
            std::span<const Zone* const> m_lenders;
            std::span<const asset_type_t> m_stock_only_types;
            Zone& m_zone;
            const IGame& m_game;
        };
    } // namespace

    std::expected<std::unique_ptr<Zone>, std::string> CreateBorrowedZone(const DestinationStock& stock,
                                                                         const std::span<const Zone* const> lenders,
                                                                         const std::span<const BorrowRequest> requests,
                                                                         const std::span<const asset_type_t> stockOnlyTypes)
    {
        if (lenders.empty())
            return std::unexpected("no zone lends the borrowed assets");
        auto zone = std::make_unique<Zone>(BORROWED_ASSET_ZONE, 0, lenders.front()->m_game_id, lenders.front()->m_platform);
        Borrowing borrowing(stock, lenders, stockOnlyTypes, *zone);
        for (const auto& request : requests)
        {
            const auto lender = std::ranges::find_if(lenders,
                                                     [&request](const Zone* candidate)
                                                     {
                                                         return candidate->m_name == request.m_zone;
                                                     });
            if (lender == lenders.end())
                return std::unexpected(std::format(R"(the borrowed {} "{}" names zone "{}", which isn't loaded)", borrowing.TypeName(request.m_type), request.m_name, request.m_zone));
            if (const auto* existing = stock.Find(request.m_type, request.m_name))
                return std::unexpected(std::format("the borrowed {} is already in the destination stock as {}", borrowing.TypeName(request.m_type), borrowing.Describe(*existing)));
            const auto* asset = (*lender)->m_pools.GetAsset(request.m_type, request.m_name);
            if (!asset || asset->IsReference())
                return std::unexpected(std::format(R"(zone "{}" holds no {} "{}" to borrow)", request.m_zone, borrowing.TypeName(request.m_type), request.m_name));
            if (auto borrowed = borrowing.Borrow(*asset); !borrowed)
                return std::unexpected(std::format(R"(the borrowed {} "{}" can't be taken from zone "{}": {})",
                                                   borrowing.TypeName(request.m_type),
                                                   request.m_name,
                                                   request.m_zone,
                                                   borrowed.error()));
        }
        return zone;
    }
} // namespace porting
