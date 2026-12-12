#pragma once
#include "Writing/OutputStreamProcessor.h"

#include <cstddef>
#include <cstdint>

class OutputProcessorDeflate final : public OutputStreamProcessor
{
    class Impl;
    Impl* m_impl;

public:
    static constexpr size_t DEFAULT_BUFFER_SIZE = 0x40000;

    OutputProcessorDeflate();
    explicit OutputProcessorDeflate(size_t bufferSize);

    OutputProcessorDeflate(size_t bufferSize, int level);
    ~OutputProcessorDeflate() override;
    OutputProcessorDeflate(const OutputProcessorDeflate& other) = delete;
    OutputProcessorDeflate(OutputProcessorDeflate&& other) noexcept = default;
    OutputProcessorDeflate& operator=(const OutputProcessorDeflate& other) = delete;
    OutputProcessorDeflate& operator=(OutputProcessorDeflate&& other) noexcept = default;

    void Write(const void* buffer, size_t length) override;
    void Flush() override;
    int64_t Pos() override;
};
