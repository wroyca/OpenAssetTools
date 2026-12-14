#pragma once

#include "Pool/XAssetInfo.h"

#include <functional>
#include <string>

namespace porting
{
    using AssetLookup = std::function<const XAssetInfoGeneric*(asset_type_t assetType, const std::string& assetName)>;
} // namespace porting
