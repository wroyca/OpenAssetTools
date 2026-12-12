#include "LoaderLoadedSoundIW3.h"

#include "Sound/WavReader.h"
#include "Utils/Logging/Log.h"

#include <cstring>
#include <format>

using namespace IW3;

namespace
{
    class LoaderLoadedSound final : public AssetCreator<AssetLoadedSound>
    {
    public:
        LoaderLoadedSound(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto fileName = std::format("sound/{}", assetName);
            const auto file = m_search_path.Open(fileName);
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            const auto wav = wav::ReadPcm(*file.m_stream, fileName);
            if (!wav)
                return AssetCreationResult::Failure();

            const auto& format = wav->m_format;
            if (format.nChannels != 1 && format.nChannels != 2)
            {
                con::error("Sound has {} channels; only 1 or 2 channels are supported: \"{}\"", format.nChannels, fileName);
                return AssetCreationResult::Failure();
            }

            if (format.wBitsPerSample != 8 && format.wBitsPerSample != 16)
            {
                con::error("Sound uses {} bits per channel; only 8 or 16 bit channels are supported: \"{}\"", format.wBitsPerSample, fileName);
                return AssetCreationResult::Failure();
            }

            auto* loadedSound = m_memory.Alloc<LoadedSound>();
            loadedSound->name = m_memory.Dup(assetName.c_str());

            auto& info = loadedSound->sound.info;
            info.format = static_cast<int>(format.wFormatTag);
            info.data_ptr = 0u;
            info.data_len = static_cast<unsigned>(wav->m_data.size());
            info.rate = format.nSamplesPerSec;
            info.bits = format.wBitsPerSample;
            info.channels = format.nChannels;
            info.samples = info.data_len / (format.wBitsPerSample / 8u);
            info.block_size = format.nChannels * (format.wBitsPerSample / 8u);
            info.initial_ptr = 0u;

            if (const auto zoneChunk = wav->m_other_chunks.find(WAV_CHUNK_ID_ZONE);
                zoneChunk != wav->m_other_chunks.end() && zoneChunk->second.size() >= sizeof(info.data_ptr) + sizeof(info.initial_ptr))
            {
                std::memcpy(&info.data_ptr, zoneChunk->second.data(), sizeof(info.data_ptr));
                std::memcpy(&info.initial_ptr, zoneChunk->second.data() + sizeof(info.data_ptr), sizeof(info.initial_ptr));
            }

            loadedSound->sound.data = m_memory.Alloc<char>(wav->m_data.size());
            std::memcpy(loadedSound->sound.data, wav->m_data.data(), wav->m_data.size());

            return AssetCreationResult::Success(context.AddAsset<AssetLoadedSound>(assetName, loadedSound));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace sound
{
    std::unique_ptr<AssetCreator<AssetLoadedSound>> CreateLoadedSoundLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<LoaderLoadedSound>(memory, searchPath);
    }
} // namespace sound
