#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class FxImpactTableConverterIW4ToIW3 final : public AssetConverter<IW4::AssetImpactFx, IW3::AssetImpactFx>
    {
    public:
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;
        [[nodiscard]] bool ComparesWithStock() const override;
        [[nodiscard]] std::optional<std::string> CompareWithStock(const XAssetInfoGeneric& converted,
                                                                  const AssetLookup& convertedLookup,
                                                                  const XAssetInfoGeneric& stock,
                                                                  const AssetLookup& stockLookup) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::FxImpactTable>*, std::string> ConvertAsset(const XAssetInfo<IW4::FxImpactTable>& sourceAsset,
                                                                                               ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
