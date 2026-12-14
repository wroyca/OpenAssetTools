#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class WeaponConverterIW3ToIW4 final : public AssetConverter<IW3::AssetWeapon, IW4::AssetWeapon>
    {
    public:
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;
        [[nodiscard]] std::string PrivateNameSuffix() const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::WeaponCompleteDef>*, std::string> ConvertAsset(const XAssetInfo<IW3::WeaponDef>& source,
                                                                                                   ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
