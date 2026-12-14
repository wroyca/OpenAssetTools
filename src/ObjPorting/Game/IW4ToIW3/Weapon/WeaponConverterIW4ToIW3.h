#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class WeaponConverterIW4ToIW3 final : public AssetConverter<IW4::AssetWeapon, IW3::AssetWeapon>
    {
    public:
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::WeaponDef>*, std::string> ConvertAsset(const XAssetInfo<IW4::WeaponCompleteDef>& source,
                                                                                           ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
