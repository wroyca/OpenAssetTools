#include "RawFileText.h"

#include <zlib.h>

namespace porting::iw3_iw4
{
    std::optional<std::string> Iw4RawFileText(const IW4::RawFile& raw)
    {
        if (raw.compressedLen <= 0)
        {
            if (!raw.data.buffer || raw.len < 0)
                return std::nullopt;
            return std::string(raw.data.buffer, static_cast<std::size_t>(raw.len));
        }
        if (!raw.data.compressedBuffer || raw.len < 0)
            return std::nullopt;
        std::string text(static_cast<std::size_t>(raw.len), '\0');
        auto length = static_cast<uLongf>(text.size());
        if (uncompress(reinterpret_cast<Bytef*>(text.data()),
                       &length,
                       reinterpret_cast<const Bytef*>(raw.data.compressedBuffer),
                       static_cast<uLong>(raw.compressedLen))
                != Z_OK
            || length != text.size())
            return std::nullopt;
        return text;
    }
} // namespace porting::iw3_iw4
