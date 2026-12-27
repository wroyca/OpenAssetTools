#pragma once

#include "Porting/AssetPorter.h"
#include "Porting/FastfileConversion.h"
#include "Zone/Zone.h"

#include <string>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    struct FastfileRequest
    {
        ConversionMode m_mode = ConversionMode::FASTFILE;
        std::vector<std::pair<asset_type_t, std::string>> m_roots;
        std::string m_source_map;
        std::string m_destination_map;
        std::vector<std::pair<asset_type_t, std::string>> m_public_names;
    };

    [[nodiscard]] ConversionResult ConvertFastfile(AssetPorter& porter, Zone& destination, const FastfileRequest& request);
} // namespace porting::iw3_iw4
