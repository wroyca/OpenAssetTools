#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class FxImpactTableConverterIW3ToIW4 final : public AssetConverter<IW3::AssetImpactFx, IW4::AssetImpactFx>
    {
    public:
        [[nodiscard]] std::vector<DependencyIdentity>
            IdentitiesOf(const XAssetInfoGeneric& sourceAsset, asset_type_t dependencyType, const std::string& dependencyName, const IdentityQuery& query) const override;
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;
        [[nodiscard]] bool ComparesWithStock() const override;
        [[nodiscard]] std::optional<std::string> CompareWithStock(const XAssetInfoGeneric& converted,
                                                                  const AssetLookup& convertedLookup,
                                                                  const XAssetInfoGeneric& stock,
                                                                  const AssetLookup& stockLookup) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::FxImpactTable>*, std::string> ConvertAsset(const XAssetInfo<IW3::FxImpactTable>& sourceAsset,
                                                                                               ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
