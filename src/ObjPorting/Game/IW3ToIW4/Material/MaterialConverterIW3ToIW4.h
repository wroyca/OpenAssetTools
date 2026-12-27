#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class MaterialConverterIW3ToIW4 final : public AssetConverter<IW3::AssetMaterial, IW4::AssetMaterial>
    {
    public:
        [[nodiscard]] std::vector<DependencyIdentity>
            IdentitiesOf(const XAssetInfoGeneric& sourceAsset, asset_type_t dependencyType, const std::string& dependencyName, const IdentityQuery& query) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::Material>*, std::string> ConvertAsset(const XAssetInfo<IW3::Material>& sourceAsset,
                                                                                          ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
