#pragma once

#include <cstdint>
#include <string>

namespace porting
{
    struct SourceOutcome
    {
        enum class Kind : std::uint8_t
        {
            CONVERTED,
            FAILED,
            STOCK,
            USED
        };

        Kind m_kind;
        std::string m_destination_name;
        std::string m_detail;
    };
} // namespace porting
