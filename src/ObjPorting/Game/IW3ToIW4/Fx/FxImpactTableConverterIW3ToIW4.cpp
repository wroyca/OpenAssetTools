#include "FxImpactTableConverterIW3ToIW4.h"

#include "Game/IW3IW4/ImpactTableTransfer.h"

namespace porting::iw3_to_iw4
{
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
