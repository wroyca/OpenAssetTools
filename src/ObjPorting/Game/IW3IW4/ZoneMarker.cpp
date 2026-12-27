#include "ZoneMarker.h"

#include <format>

namespace porting::iw3_iw4
{
    std::expected<ZoneMarkerPayload, std::string> ReadZoneMarkerPayload(const std::string_view contents)
    {
        ZoneMarkerPayload payload{contents.size(), 0u};
        for (std::size_t i = 0u; i < contents.size(); i++)
        {
            const auto c = static_cast<unsigned char>(contents[i]);
            if (c == '\n')
                payload.m_lines++;
            else if (c != '\r' && c != '\t' && (c < 0x20u || c > 0x7Eu))
                return std::unexpected(std::format("its {} bytes are not the zone builder's text log: byte {} is 0x{:02x}", contents.size(), i, c));
        }
        if (!contents.empty() && contents.back() != '\n')
            payload.m_lines++;
        return payload;
    }

    std::string ZoneMarkerPayloadDetail(const ZoneMarkerPayload& payload)
    {
        if (payload.m_size == 0u)
            return "the zone's empty marker rawfile, named after the destination zone";
        return std::format("the zone's empty marker rawfile, named after the destination zone; the source marker's {}-byte zone builder log ({} lines), "
                           "which no runtime reads, is kept in the conversion result's source metadata",
                           payload.m_size,
                           payload.m_lines);
    }
} // namespace porting::iw3_iw4
