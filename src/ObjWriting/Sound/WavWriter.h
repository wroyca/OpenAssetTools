#pragma once
#include "Sound/WavTypes.h"

#include <cstdint>
#include <ostream>
#include <utility>
#include <vector>

class WavWriter
{
public:
    explicit WavWriter(std::ostream& stream);

    void WritePcmHeader(const WavMetaData& metaData, size_t dataLen, const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& extraChunks = {}) const;
    void WritePcmData(const void* data, size_t dataLen) const;

private:
    std::ostream& m_stream;
};
