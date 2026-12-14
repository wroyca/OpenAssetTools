#pragma once

#include "Porting/AssetConverter.h"

namespace porting::iw4_to_iw3
{
    [[nodiscard]] const IAssetConverter* FindAssetConverter(asset_type_t sourceAssetType);
} // namespace porting::iw4_to_iw3
