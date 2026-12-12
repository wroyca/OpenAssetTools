#pragma once

#include "Sound/WavTypes.h"

#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <vector>

namespace wav
{
    class PcmSound
    {
    public:
        WavFormatChunkPcm m_format;
        std::vector<uint8_t> m_data;
    };

    // Reads a RIFF wave file containing PCM data. Chunks other than "fmt "
    // and "data" are skipped. Errors are reported with the specified file
    // name.
    std::optional<PcmSound> ReadPcm(std::istream& stream, const std::string& fileName);
} // namespace wav
