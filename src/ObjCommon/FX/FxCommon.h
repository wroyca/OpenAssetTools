#pragma once

#include <string>

namespace fx
{
    inline constexpr auto IMPACT_TABLE_FILE_NAME = "fx/iw_impacts.csv";

    std::string GetEfxFileNameForAssetName(const std::string& assetName);
} // namespace fx
