#include "FxImpactTableConverterIW3ToIW4.h"

#include "Game/IW3IW4/ImpactTableTransfer.h"
#include "StockImpactCellsIW3ToIW4.h"

#include <format>

namespace porting::iw3_to_iw4
{
    namespace
    {
        std::optional<std::string> FillStockCells(IW4::FxImpactTable& table, ConversionContext& conversion, AssetRegistration<IW4::AssetImpactFx>& registration)
        {
            for (const auto& cell : STOCK_IMPACT_CELLS)
            {
                auto stock = conversion.UseDestinationStock<IW4::AssetFx>(
                    cell.m_effect,
                    [](const IW4::FxEffectDef&, const AssetLookup&)
                    {
                        return std::optional<std::string>();
                    },
                    registration,
                    StockUse::REFER);
                if (!stock)
                    return std::format("its {} entry for {} needs IW4's stock effect: {}",
                                       IW4::fx_constants::IMPACT_TYPE_NAMES[cell.m_row],
                                       iw3_iw4::ImpactColumnName(cell.m_column),
                                       stock.error());
                iw3_iw4::ImpactCell(table.table[cell.m_row], cell.m_column) = *stock;
            }
            return std::nullopt;
        }
    } // namespace

    std::vector<std::pair<asset_type_t, std::string>> FxImpactTableConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        return iw3_iw4::ImpactTableTransfer<iw3_iw4::ImpactIw3ToIw4>::EffectDependencies(sourceAsset);
    }

    bool FxImpactTableConverterIW3ToIW4::ComparesWithStock() const
    {
        return true;
    }

    std::optional<std::string> FxImpactTableConverterIW3ToIW4::CompareWithStock(const XAssetInfoGeneric& converted,
                                                                                const AssetLookup& convertedLookup,
                                                                                const XAssetInfoGeneric& stock,
                                                                                const AssetLookup& stockLookup) const
    {
        return iw3_iw4::CompareImpactWithStock<iw3_iw4::ImpactIw3ToIw4>(converted, convertedLookup, stock, stockLookup);
    }

    std::expected<XAssetInfo<IW4::FxImpactTable>*, std::string> FxImpactTableConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::FxImpactTable>& sourceAsset,
                                                                                                             ConversionContext& conversion) const
    {
        AssetRegistration<IW4::AssetImpactFx> registration(conversion.GetDestinationName());
        iw3_iw4::ImpactTableTransfer<iw3_iw4::ImpactIw3ToIw4> transfer(conversion, registration);
        auto table = transfer.Convert(*sourceAsset.Asset());
        if (!table)
            return std::unexpected(std::move(table).error());

        if (conversion.IsMapOwnedSingleton(IW4::ASSET_TYPE_IMPACT_FX))
        {
            if (auto error = FillStockCells(**table, conversion, registration))
                return std::unexpected(std::move(*error));
        }

        registration.SetAsset(*table);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> FxImpactTableConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_FX)
            return {PrivateGraph()};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
