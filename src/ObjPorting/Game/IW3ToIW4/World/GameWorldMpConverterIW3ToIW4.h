#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    class GameWorldMpConverterIW3ToIW4 final : public AssetConverter<IW3::AssetGameWorldMp, IW4::AssetGameWorldMp>
    {
    public:
        [[nodiscard]] bool IsMapOwned() const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::GameWorldMp>*, std::string> ConvertAsset(const XAssetInfo<IW3::GameWorldMp>& sourceAsset,
                                                                                             ConversionContext& conversion) const override;
    };
} // namespace porting::iw3_to_iw4
