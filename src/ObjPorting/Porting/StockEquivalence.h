#pragma once

#include "Pool/XAssetInfo.h"
#include "Zone/Zone.h"

namespace porting
{
    [[nodiscard]] bool HaveSameStockContents(GameId game, const XAssetInfoGeneric& first, const XAssetInfoGeneric& second);
} // namespace porting
