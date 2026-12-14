#include "MapEntsCommon.h"

#include <format>
#include <string_view>

namespace map_ents
{
    std::string GetEntsFileNameForAssetName(const std::string& assetName)
    {
        return std::format("{}.ents", assetName);
    }
} // namespace map_ents

namespace addon_map_ents
{
    std::string GetBspFileNameForAssetName(const std::string& assetName)
    {
        constexpr std::string_view extension = ".mapents";
        if (assetName.ends_with(extension))
            return std::format("{}.d3dbsp", std::string_view(assetName).substr(0, assetName.size() - extension.size()));

        return std::format("{}.d3dbsp", assetName);
    }
} // namespace addon_map_ents
