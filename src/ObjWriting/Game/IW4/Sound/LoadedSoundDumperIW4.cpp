#include "LoadedSoundDumperIW4.h"

#include "Sound/LoadedSoundCommon.h"
#include "Sound/WavTypes.h"
#include "Utils/Logging/Log.h"

#include <cstdint>
#include <cstring>
#include <format>
#include <vector>

using namespace IW4;

namespace
{
    void WriteChunk(std::ostream& stream, const uint32_t chunkId, const void* data, const uint32_t size)
    {
        const WavChunkHeader header{.chunkID = chunkId, .chunkSize = size};
        stream.write(reinterpret_cast<const char*>(&header), sizeof(header));
        if (size > 0u)
            stream.write(static_cast<const char*>(data), size);
        if (size % 2u != 0u)
            stream.put('\0');
    }

    void DumpWavPcm(const LoadedSound* asset, std::ostream& stream)
    {
        const auto& sound = asset->sound;

        uint32_t dataOffset;
        std::memcpy(&dataOffset, &sound.unknown_18[2], sizeof(dataOffset));
        const auto loopStart = sound.playBegin;
        const auto loopEnd = sound.playLength;

        std::vector<uint8_t> format(sound.cbSize == 0u ? 18u : 16u);
        std::memcpy(format.data(), &sound.wFormatTag, 16u);

        constexpr uint32_t riffHeaderSize = 12u;
        constexpr uint32_t chunkHeaderSize = 8u;
        const auto formatEnd = riffHeaderSize + chunkHeaderSize + static_cast<uint32_t>(format.size());

        std::vector<uint8_t> padding;
        uint32_t paddingId = 0u;
        if (dataOffset > formatEnd + chunkHeaderSize)
        {
            padding.resize(dataOffset - formatEnd - 2u * chunkHeaderSize);
            if (sound.cbSize == 0u)
                paddingId = utils::MakeMagic32('P', 'A', 'D', ' ');
            else
                paddingId = static_cast<uint32_t>(sound.cbSize) | utils::MakeMagic32('\0', '\0', ' ', ' ');
        }

        std::vector<uint8_t> sampler;
        if (loopEnd > loopStart)
        {
            sampler.resize(60u);
            const uint32_t samplePeriod = sound.nSamplesPerSec > 0u ? 1000000000u / sound.nSamplesPerSec : 0u;
            const uint32_t unityNote = 60u;
            const uint32_t loopCount = 1u;
            const uint32_t lastSample = loopEnd - 1u;
            std::memcpy(&sampler[8], &samplePeriod, sizeof(samplePeriod));
            std::memcpy(&sampler[12], &unityNote, sizeof(unityNote));
            std::memcpy(&sampler[28], &loopCount, sizeof(loopCount));
            std::memcpy(&sampler[44], &loopStart, sizeof(loopStart));
            std::memcpy(&sampler[48], &lastSample, sizeof(lastSample));
        }

        const auto chunkSize = [](const size_t size)
        {
            return static_cast<uint32_t>(8u + size + size % 2u);
        };

        uint32_t riffSize = 4u + chunkSize(format.size()) + chunkSize(sound.data_len);
        if (paddingId != 0u)
            riffSize += chunkSize(padding.size());
        if (!sampler.empty())
            riffSize += chunkSize(sampler.size());

        const uint32_t riffId = WAV_CHUNK_ID_RIFF;
        const uint32_t waveId = WAV_WAVE_ID;
        stream.write(reinterpret_cast<const char*>(&riffId), sizeof(riffId));
        stream.write(reinterpret_cast<const char*>(&riffSize), sizeof(riffSize));
        stream.write(reinterpret_cast<const char*>(&waveId), sizeof(waveId));

        WriteChunk(stream, WAV_CHUNK_ID_FMT, format.data(), static_cast<uint32_t>(format.size()));
        if (paddingId != 0u)
            WriteChunk(stream, paddingId, padding.data(), static_cast<uint32_t>(padding.size()));
        WriteChunk(stream, WAV_CHUNK_ID_DATA, sound.data, sound.data_len);
        if (!sampler.empty())
            WriteChunk(stream, utils::MakeMagic32('s', 'm', 'p', 'l'), sampler.data(), static_cast<uint32_t>(sampler.size()));
    }
} // namespace

namespace sound
{
    void LoadedSoundDumperIW4::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetLoadedSound::Type>& asset)
    {
        const auto* loadedSound = asset.Asset();
        const auto assetFile = context.OpenAssetFile(sound::GetLoadedSoundFileNameForAssetName(asset.m_name));

        if (!assetFile)
            return;

        auto& stream = *assetFile;
        switch (static_cast<WavFormat>(loadedSound->sound.wFormatTag))
        {
        case WavFormat::PCM:
            DumpWavPcm(loadedSound, stream);
            break;

        default:
            con::error("Unknown format {} for loaded sound: {}", loadedSound->sound.wFormatTag, loadedSound->name);
            break;
        }
    }
} // namespace sound
