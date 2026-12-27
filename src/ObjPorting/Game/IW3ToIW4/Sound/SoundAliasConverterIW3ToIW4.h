#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class SoundAliasConverterIW3ToIW4 final : public AssetConverter<IW3::AssetSound, IW4::AssetSound>
    {
    public:
        [[nodiscard]] std::vector<DependencyIdentity>
            IdentitiesOf(const XAssetInfoGeneric& sourceAsset, asset_type_t dependencyType, const std::string& dependencyName, const IdentityQuery& query) const override;
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;
        [[nodiscard]] std::vector<std::string> ResourceDependencies(const XAssetInfoGeneric& sourceAsset) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::snd_alias_list_t>*, std::string> ConvertAsset(const XAssetInfo<IW3::snd_alias_list_t>& source,
                                                                                                  ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
