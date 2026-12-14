#include "FxEffectDefConverterIW4ToIW3.h"

#include "Game/IW3IW4/FxEffectTransfer.h"

namespace porting::iw4_to_iw3
{
    std::vector<std::pair<asset_type_t, std::string>> FxEffectDefConverterIW4ToIW3::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        for (auto& name : iw3_iw4::FxEffectTransfer<iw3_iw4::FxIw4ToIw3>::ChildEffectNames(*static_cast<const IW4::FxEffectDef*>(sourceAsset.m_ptr)))
            dependencies.emplace_back(IW4::ASSET_TYPE_FX, std::move(name));
        return dependencies;
    }

    bool FxEffectDefConverterIW4ToIW3::ComparesWithStock() const
    {
        return true;
    }

    std::optional<std::string> FxEffectDefConverterIW4ToIW3::CompareWithStock(const XAssetInfoGeneric& converted,
                                                                              const AssetLookup& convertedLookup,
                                                                              const XAssetInfoGeneric& stock,
                                                                              const AssetLookup& stockLookup) const
    {
        return iw3_iw4::CompareFxWithStock<iw3_iw4::FxIw4ToIw3>(converted, convertedLookup, stock, stockLookup);
    }

    std::expected<XAssetInfo<IW3::FxEffectDef>*, std::string> FxEffectDefConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::FxEffectDef>& sourceAsset,
                                                                                                         ConversionContext& conversion) const
    {
        AssetRegistration<IW3::AssetFx> registration(conversion.GetDestinationName());
        iw3_iw4::FxEffectTransfer<iw3_iw4::FxIw4ToIw3> transfer(conversion, registration);
        auto effect = transfer.Convert(*sourceAsset.Asset(), sourceAsset.m_name);
        if (!effect)
            return std::unexpected(std::move(effect).error());

        registration.SetAsset(*effect);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
