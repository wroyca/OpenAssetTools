#pragma once

#include "Zone/ZoneTypes.h"

#include <string>

namespace porting
{
    class IAssetConverter;

    struct AssetRole
    {
        std::string m_name;
        asset_type_t m_source_type;
        const IAssetConverter* m_converter;
    };
} // namespace porting
