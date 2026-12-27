#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace porting::iw3_iw4
{
    struct ZoneMarkerPayload
    {
        std::size_t m_size;
        std::size_t m_lines;
    };

    [[nodiscard]] std::expected<ZoneMarkerPayload, std::string> ReadZoneMarkerPayload(std::string_view contents);
    [[nodiscard]] std::string ZoneMarkerPayloadDetail(const ZoneMarkerPayload& payload);
} // namespace porting::iw3_iw4
