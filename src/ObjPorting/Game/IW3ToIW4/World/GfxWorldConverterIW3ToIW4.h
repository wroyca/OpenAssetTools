#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class GfxWorldConverterIW3ToIW4 final : public AssetConverter<IW3::AssetGfxWorld, IW4::AssetGfxWorld>
    {
    public:
        [[nodiscard]] bool IsMapOwned() const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::GfxWorld>*, std::string> ConvertAsset(const XAssetInfo<IW3::GfxWorld>& sourceAsset,
                                                                                          ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
