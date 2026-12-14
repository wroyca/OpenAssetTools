#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    class SoundAliasConverterIW4ToIW3 final : public AssetConverter<IW4::AssetSound, IW3::AssetSound>
    {
    public:
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW3::snd_alias_list_t>*, std::string> ConvertAsset(const XAssetInfo<IW4::snd_alias_list_t>& source,
                                                                                                  ConversionContext& conversion) const override;
    };
} // namespace porting::iw4_to_iw3
