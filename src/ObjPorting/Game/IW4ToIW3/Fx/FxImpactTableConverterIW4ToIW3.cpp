#include "FxImpactTableConverterIW4ToIW3.h"

#include "Game/IW3IW4/ImpactTableTransfer.h"

namespace porting::iw4_to_iw3
{
    std::vector<std::pair<asset_type_t, std::string>> FxImpactTableConverterIW4ToIW3::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        return iw3_iw4::ImpactTableTransfer<iw3_iw4::ImpactIw4ToIw3>::EffectDependencies(sourceAsset);
    }

    bool FxImpactTableConverterIW4ToIW3::ComparesWithStock() const
    {
        return true;
    }

    std::optional<std::string> FxImpactTableConverterIW4ToIW3::CompareWithStock(const XAssetInfoGeneric& converted,
                                                                                const AssetLookup& convertedLookup,
                                                                                const XAssetInfoGeneric& stock,
                                                                                const AssetLookup& stockLookup) const
    {
        return iw3_iw4::CompareImpactWithStock<iw3_iw4::ImpactIw4ToIw3>(converted, convertedLookup, stock, stockLookup);
    }

    std::expected<XAssetInfo<IW3::FxImpactTable>*, std::string> FxImpactTableConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::FxImpactTable>& sourceAsset,
                                                                                                             ConversionContext& conversion) const
    {
        AssetRegistration<IW3::AssetImpactFx> registration(conversion.GetDestinationName());
        iw3_iw4::ImpactTableTransfer<iw3_iw4::ImpactIw4ToIw3> transfer(conversion, registration);
        auto table = transfer.Convert(*sourceAsset.Asset());
        if (!table)
            return std::unexpected(std::move(table).error());

        registration.SetAsset(*table);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
