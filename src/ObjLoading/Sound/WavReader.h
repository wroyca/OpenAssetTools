#pragma once

#include "Sound/WavTypes.h"

#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace wav
{
    class PcmSound
    {
    public:
        WavFormatChunkPcm m_format;
        std::vector<uint8_t> m_data;
        std::unordered_map<uint32_t, std::vector<uint8_t>> m_other_chunks;
    };

    std::optional<PcmSound> ReadPcm(std::istream& stream, const std::string& fileName);
} // namespace wav
