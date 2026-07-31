#pragma once

#include "Writing/OutputStreamProcessor.h"

#include <cstdint>
#include <string>
#include <vector>

namespace IW4
{
    class OutputProcessorAuthedBlocks final : public OutputStreamProcessor
    {
    public:
        OutputProcessorAuthedBlocks(std::string zoneName, std::vector<std::uint8_t> signature);

        void Write(const void* buffer, size_t length) override;
        void Flush() override;
        int64_t Pos() override;

    private:
        void WriteAuthedBlocks();

        std::string m_zone_name;
        std::vector<std::uint8_t> m_signature;
        std::vector<std::uint8_t> m_data;
        bool m_flushed;
    };
} // namespace IW4
