#pragma once

#include "Porting/AssetConverter.h"

namespace porting::iw3_to_iw4
{
    [[nodiscard]] const IAssetConverter* FindAssetConverter(asset_type_t sourceAssetType);
} // namespace porting::iw3_to_iw4
