#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"
#include "Porting/ConversionPlan.h"
#include "Porting/DestinationStock.h"
#include "Porting/SourceScope.h"

#include <string>
#include <utility>
#include <vector>

namespace porting::iw3_to_iw4
{
    class ScriptConverterIW3ToIW4 final : public AssetConverter<IW3::AssetRawFile, IW4::AssetRawFile>
    {
    public:
        [[nodiscard]] bool IsMapOwned() const override;

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::RawFile>*, std::string> ConvertAsset(const XAssetInfo<IW3::RawFile>& sourceAsset,
                                                                                         ConversionContext& conversion) const override;
    };

    [[nodiscard]] std::vector<NamedReference>
        PlannedScriptReferences(const XAssetInfoGeneric& levelScript, const SourceScope& sourceScope, const DestinationStock& destinationStock);
} // namespace porting::iw3_to_iw4
