#include "LoadedSoundTransfer.h"

#include <cstring>
#include <format>
#include <optional>

namespace porting::iw3_iw4
{
    namespace
    {
        std::optional<std::string> CheckPcm(const std::uint32_t format,
                                            const std::uint32_t bits,
                                            const std::uint32_t channels,
                                            const std::uint32_t sampleRate,
                                            const std::uint32_t dataSize,
                                            const char* data)
        {
            if (format != WAVE_FORMAT_PCM)
                return std::format("its audio format {:#x} is not PCM, the only loaded sound representation both engines play", format);
            if (bits != PCM_BITS_PER_SAMPLE)
                return std::format("its audio has {} bits per sample, but IW4 plays loaded sounds as 16-bit samples", bits);
            if (channels != 1u && channels != 2u)
                return std::format("its audio has {} channels, while only mono and stereo loaded sounds are established in both engines", channels);
            if (sampleRate < PCM_MIN_SAMPLE_RATE || sampleRate > PCM_MAX_SAMPLE_RATE)
                return std::format("its sample rate {} Hz is outside the {} to {} Hz XAudio2 accepts", sampleRate, PCM_MIN_SAMPLE_RATE, PCM_MAX_SAMPLE_RATE);
            if (dataSize == 0u)
                return "its audio is empty, which the IW3 linker refuses";
            if (!data)
                return std::format("its audio has {} bytes but no data", dataSize);
            if (dataSize > PCM_MAX_DATA_BYTES)
                return std::format("its audio has {} bytes, more than the {} bytes XAudio2 accepts in one buffer", dataSize, PCM_MAX_DATA_BYTES);

            const auto blockAlign = channels * PCM_BYTES_PER_SAMPLE;
            if (dataSize % blockAlign != 0u)
                return std::format("its audio has {} bytes, which is not a whole number of {}-byte frames", dataSize, blockAlign);

            return std::nullopt;
        }
    } // namespace

    std::uint16_t PcmBlockAlign(const PcmSound& sound)
    {
        return static_cast<std::uint16_t>(sound.m_channels * PCM_BYTES_PER_SAMPLE);
    }

    std::uint32_t PcmFrameCount(const PcmSound& sound)
    {
        return sound.m_data_size / PcmBlockAlign(sound);
    }

    std::expected<PcmSound, std::string> RecoverPcmSound(const IW3::MssSound& sound)
    {
        const auto& info = sound.info;
        if (info.bits < 0 || info.channels < 0 || info.format < 0)
            return std::unexpected(
                std::format("its audio format {}, {} bits and {} channels are not a valid description", info.format, info.bits, info.channels));
        if (auto error = CheckPcm(static_cast<std::uint32_t>(info.format),
                                  static_cast<std::uint32_t>(info.bits),
                                  static_cast<std::uint32_t>(info.channels),
                                  info.rate,
                                  info.data_len,
                                  sound.data))
            return std::unexpected(std::move(*error));

        const auto blockAlign = static_cast<std::uint32_t>(info.channels) * PCM_BYTES_PER_SAMPLE;
        if (info.block_size != blockAlign)
            return std::unexpected(
                std::format("its block size {} is not the {} bytes of a {}-channel 16-bit frame", info.block_size, blockAlign, info.channels));
        const auto samples = info.data_len / PCM_BYTES_PER_SAMPLE;
        if (info.samples != samples)
            return std::unexpected(std::format("its sample count {} is not the {} individual samples its {} bytes hold", info.samples, samples, info.data_len));

        return PcmSound{
            .m_channels = static_cast<std::uint16_t>(info.channels),
            .m_sample_rate = info.rate,
            .m_data_size = info.data_len,
            .m_data = sound.data,
        };
    }

    std::expected<PcmSound, std::string> RecoverPcmSound(const IW4::MssSound& sound)
    {
        if (auto error = CheckPcm(sound.wFormatTag, sound.wBitsPerSample, sound.nChannels, sound.nSamplesPerSec, sound.data_len, sound.data))
            return std::unexpected(std::move(*error));

        const auto blockAlign = static_cast<std::uint32_t>(sound.nChannels) * PCM_BYTES_PER_SAMPLE;
        if (sound.nBlockAlign != blockAlign)
            return std::unexpected(
                std::format("its block alignment {} is not the {} bytes of a {}-channel 16-bit frame", sound.nBlockAlign, blockAlign, sound.nChannels));
        const auto averageBytes = static_cast<std::uint64_t>(sound.nSamplesPerSec) * blockAlign;
        if (sound.nAvgBytesPerSec != averageBytes)
            return std::unexpected(
                std::format("its average byte rate {} is not its sample rate times its block alignment, {}", sound.nAvgBytesPerSec, averageBytes));

        return PcmSound{
            .m_channels = sound.nChannels,
            .m_sample_rate = sound.nSamplesPerSec,
            .m_data_size = sound.data_len,
            .m_data = sound.data,
        };
    }

    void BuildPcmSound(MemoryManager& memory, const PcmSound& sound, IW3::MssSound& destination)
    {
        auto* data = memory.Alloc<char>(sound.m_data_size);
        std::memcpy(data, sound.m_data, sound.m_data_size);

        destination = {};
        destination.info.format = WAVE_FORMAT_PCM;
        destination.info.data_ptr = 0u;
        destination.info.data_len = sound.m_data_size;
        destination.info.rate = sound.m_sample_rate;
        destination.info.bits = PCM_BITS_PER_SAMPLE;
        destination.info.channels = sound.m_channels;
        destination.info.samples = sound.m_data_size / PCM_BYTES_PER_SAMPLE;
        destination.info.block_size = PcmBlockAlign(sound);
        destination.info.initial_ptr = 0u;
        destination.data = data;
    }

    void BuildPcmSound(MemoryManager& memory, const PcmSound& sound, IW4::MssSound& destination)
    {
        auto* data = memory.Alloc<char>(sound.m_data_size);
        std::memcpy(data, sound.m_data, sound.m_data_size);

        destination = {};
        destination.wFormatTag = WAVE_FORMAT_PCM;
        destination.nChannels = sound.m_channels;
        destination.nSamplesPerSec = sound.m_sample_rate;
        destination.nBlockAlign = PcmBlockAlign(sound);
        destination.nAvgBytesPerSec = sound.m_sample_rate * destination.nBlockAlign;
        destination.wBitsPerSample = PCM_BITS_PER_SAMPLE;
        destination.cbSize = 0u;
        destination.data_len = sound.m_data_size;
        destination.playBegin = 0u;
        destination.playLength = 0u;
        destination.loopBegin = 0u;
        destination.loopLength = 0u;
        destination.loopCount = 0u;
        destination.data = data;
    }
} // namespace porting::iw3_iw4
