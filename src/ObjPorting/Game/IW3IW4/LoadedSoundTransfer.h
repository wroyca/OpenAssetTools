#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Utils/MemoryManager.h"

#include <cstdint>
#include <expected>
#include <string>

namespace porting::iw3_iw4
{
    constexpr std::uint16_t WAVE_FORMAT_PCM = 1u;
    constexpr std::uint16_t PCM_BITS_PER_SAMPLE = 16u;
    constexpr std::uint16_t PCM_BYTES_PER_SAMPLE = PCM_BITS_PER_SAMPLE / 8u;
    constexpr std::uint32_t PCM_MIN_SAMPLE_RATE = 1000u;
    constexpr std::uint32_t PCM_MAX_SAMPLE_RATE = 200000u;
    constexpr std::uint32_t PCM_MAX_DATA_BYTES = 0x80000000u;

    struct PcmSound
    {
        std::uint16_t m_channels;
        std::uint32_t m_sample_rate;
        std::uint32_t m_data_size;
        const char* m_data;
    };

    [[nodiscard]] std::uint16_t PcmBlockAlign(const PcmSound& sound);
    [[nodiscard]] std::uint32_t PcmFrameCount(const PcmSound& sound);

    [[nodiscard]] std::expected<PcmSound, std::string> RecoverPcmSound(const IW3::MssSound& sound);
    [[nodiscard]] std::expected<PcmSound, std::string> RecoverPcmSound(const IW4::MssSound& sound);

    void BuildPcmSound(MemoryManager& memory, const PcmSound& sound, IW3::MssSound& destination);
    void BuildPcmSound(MemoryManager& memory, const PcmSound& sound, IW4::MssSound& destination);
} // namespace porting::iw3_iw4
