#include "FxEffectDefConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/FxEffectTransfer.h"

namespace porting::iw3_to_iw4
{
    std::vector<std::pair<asset_type_t, std::string>> FxEffectDefConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        for (auto& name : iw3_iw4::FxEffectTransfer<iw3_iw4::FxIw3ToIw4>::ChildEffectNames(*static_cast<const IW3::FxEffectDef*>(sourceAsset.m_ptr)))
            dependencies.emplace_back(IW3::ASSET_TYPE_FX, std::move(name));
        return dependencies;
    }

    bool FxEffectDefConverterIW3ToIW4::ComparesWithStock() const
    {
        return true;
    }

    std::optional<std::string> FxEffectDefConverterIW3ToIW4::CompareWithStock(const XAssetInfoGeneric& converted,
                                                                              const AssetLookup& convertedLookup,
                                                                              const XAssetInfoGeneric& stock,
                                                                              const AssetLookup& stockLookup) const
    {
        return iw3_iw4::CompareFxWithStock<iw3_iw4::FxIw3ToIw4>(converted, convertedLookup, stock, stockLookup);
    }

    std::expected<XAssetInfo<IW4::FxEffectDef>*, std::string> FxEffectDefConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::FxEffectDef>& sourceAsset,
                                                                                                         ConversionContext& conversion) const
    {
        AssetRegistration<IW4::AssetFx> registration(conversion.GetDestinationName());
        iw3_iw4::FxEffectTransfer<iw3_iw4::FxIw3ToIw4> transfer(conversion, registration);
        auto effect = transfer.Convert(*sourceAsset.Asset(), sourceAsset.m_name);
        if (!effect)
            return std::unexpected(std::move(effect).error());

        registration.SetAsset(*effect);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> FxEffectDefConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_MATERIAL)
            return {Isolated(iw3_iw4::MaterialNaming())};
        if (dependencyType == IW3::ASSET_TYPE_XMODEL)
            return {Isolated(iw3_iw4::ModelNaming())};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
