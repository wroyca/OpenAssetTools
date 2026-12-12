#include "LoadedSoundDumperIW3.h"

#include "Sound/WavTypes.h"
#include "Sound/WavWriter.h"
#include "Utils/Logging/Log.h"

#include <cstring>
#include <format>
#include <utility>
#include <vector>

using namespace IW3;

namespace
{
    void DumpWavPcm(const LoadedSound* asset, std::ostream& stream)
    {
        const WavWriter writer(stream);

        const WavMetaData metaData{.channelCount = static_cast<unsigned>(asset->sound.info.channels),
                                   .samplesPerSec = static_cast<unsigned>(asset->sound.info.rate),
                                   .bitsPerSample = static_cast<unsigned>(asset->sound.info.bits)};

        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> extraChunks;
        const auto& info = asset->sound.info;
        if (info.data_ptr || info.initial_ptr)
        {
            std::vector<uint8_t> zoneData(sizeof(info.data_ptr) + sizeof(info.initial_ptr));
            std::memcpy(zoneData.data(), &info.data_ptr, sizeof(info.data_ptr));
            std::memcpy(zoneData.data() + sizeof(info.data_ptr), &info.initial_ptr, sizeof(info.initial_ptr));
            extraChunks.emplace_back(WAV_CHUNK_ID_ZONE, std::move(zoneData));
        }

        writer.WritePcmHeader(metaData, asset->sound.info.data_len, extraChunks);
        writer.WritePcmData(asset->sound.data, asset->sound.info.data_len);
    }
} // namespace

namespace sound
{
    void LoadedSoundDumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<LoadedSound>& asset)
    {
        const auto* loadedSound = asset.Asset();
        const auto assetFile = context.OpenAssetFile(std::format("sound/{}", asset.m_name));

        if (!assetFile)
            return;

        auto& stream = *assetFile;
        switch (static_cast<WavFormat>(loadedSound->sound.info.format))
        {
        case WavFormat::PCM:
            DumpWavPcm(loadedSound, stream);
            break;

        default:
            con::error("Unknown format {} for loaded sound: {}", loadedSound->sound.info.format, loadedSound->name);
            break;
        }
    }
} // namespace sound
