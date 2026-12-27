#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class PhysPresetConverterIW3ToIW4 final : public AssetConverter<IW3::AssetPhysPreset, IW4::AssetPhysPreset>
    {
    public:
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> ScopedNamedDependencies(const XAssetInfoGeneric& sourceAsset,
                                                                                                const IdentityQuery& query) const override;
        [[nodiscard]] std::vector<DependencyIdentity>
            IdentitiesOf(const XAssetInfoGeneric& sourceAsset, asset_type_t dependencyType, const std::string& dependencyName, const IdentityQuery& query) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::PhysPreset>*, std::string> ConvertAsset(const XAssetInfo<IW3::PhysPreset>& source,
                                                                                            ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
