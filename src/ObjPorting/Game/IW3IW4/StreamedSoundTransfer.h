#pragma once

#include "Porting/ConversionContext.h"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>

namespace porting::iw3_iw4
{
    enum class StreamedAudioFormat : std::uint8_t
    {
        PCM_WAVE,
        MPEG_LAYER3
    };

    struct StreamedAudio
    {
        StreamedAudioFormat m_format;
        unsigned m_channels;
        unsigned m_sample_rate;
        unsigned m_bits_per_sample;
    };

    struct StreamedLocation
    {
        std::string m_directory;
        std::string m_name;
    };

    [[nodiscard]] std::size_t MaxStreamedLocation(GameId game);
    [[nodiscard]] std::expected<std::string, std::string> StreamedSoundPath(const char* directory, const char* name);
    [[nodiscard]] std::expected<StreamedAudio, std::string> IdentifyStreamedAudio(std::span<const std::uint8_t> data);
    [[nodiscard]] StreamedLocation RelocatedStreamedSound(GameId sourceGame, const std::string& name, std::span<const std::uint8_t> data);
    [[nodiscard]] std::expected<StreamedLocation, std::string>
        TransferStreamedSound(const ConversionContext& conversion, const char* directory, const char* name);
} // namespace porting::iw3_iw4
