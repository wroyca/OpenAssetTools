#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"

#include <optional>
#include <string>

namespace porting::iw3_to_iw4
{
    class VehicleDefConverterIW3ToIW4 final : public AssetConverter<IW3::AssetRawFile, IW4::AssetVehicle>
    {
    public:
        [[nodiscard]] std::vector<std::pair<asset_type_t, std::string>> NamedDependencies(const XAssetInfoGeneric& sourceAsset) const override;
        [[nodiscard]] std::string PublicDestinationName(const std::string& sourceName) const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::VehicleDef>*, std::string> ConvertAsset(const XAssetInfo<IW3::RawFile>& sourceAsset,
                                                                                            ConversionContext& conversion) const override;
    };

    [[nodiscard]] bool IsVehicleFile(const XAssetInfoGeneric& sourceAsset);
    [[nodiscard]] std::optional<std::string> VehicleFileRefusal(const XAssetInfoGeneric& sourceAsset);
} // namespace porting::iw3_to_iw4
