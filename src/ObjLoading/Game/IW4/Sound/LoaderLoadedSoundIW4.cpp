#include "LoaderLoadedSoundIW4.h"

#include "Sound/LoadedSoundCommon.h"
#include "Sound/WavTypes.h"
#include "Utils/Logging/Log.h"

#include <cstdint>
#include <cstring>
#include <vector>

using namespace IW4;

namespace
{
    class LoadedSoundLoader final : public AssetCreator<AssetLoadedSound>
    {
    public:
        LoadedSoundLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto fileName = sound::GetLoadedSoundFileNameForAssetName(assetName);
            const auto file = m_search_path.Open(fileName);
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            std::vector<uint8_t> bytes(static_cast<size_t>(file.m_length));
            file.m_stream->read(reinterpret_cast<char*>(bytes.data()), file.m_length);
            if (file.m_stream->gcount() != file.m_length || bytes.size() < 12u)
            {
                con::error("Could not read sound file \"{}\"", fileName);
                return AssetCreationResult::Failure();
            }

            const auto read32 = [&bytes](const size_t offset)
            {
                uint32_t value;
                std::memcpy(&value, &bytes[offset], sizeof(value));
                return value;
            };

            if (read32(0u) != WAV_CHUNK_ID_RIFF || read32(8u) != WAV_WAVE_ID)
            {
                con::error("Sound file \"{}\" is not a wave file", fileName);
                return AssetCreationResult::Failure();
            }

            const uint8_t* format = nullptr;
            const uint8_t* data = nullptr;
            uint32_t dataLength = 0u;
            uint32_t dataOffset = 0u;
            uint32_t loopStart = 0u;
            uint32_t loopEnd = 0u;
            for (auto offset = 12uz; offset + 8u <= bytes.size();)
            {
                const auto chunkId = read32(offset);
                const auto chunkSize = read32(offset + 4u);
                const auto payload = offset + 8u;
                if (payload + chunkSize > bytes.size())
                    break;

                if (chunkId == WAV_CHUNK_ID_FMT && chunkSize >= 16u)
                    format = &bytes[payload];
                else if (chunkId == WAV_CHUNK_ID_DATA && !data)
                {
                    data = &bytes[payload];
                    dataLength = chunkSize;
                    dataOffset = static_cast<uint32_t>(payload);
                }
                else if (chunkId == utils::MakeMagic32('s', 'm', 'p', 'l') && chunkSize >= 60u && read32(payload + 28u) > 0u)
                {
                    loopStart = read32(payload + 44u);
                    loopEnd = read32(payload + 48u) + 1u;
                }

                offset = payload + chunkSize + chunkSize % 2u;
            }

            if (!format || !data)
            {
                con::error("Sound file \"{}\" has no format or data", fileName);
                return AssetCreationResult::Failure();
            }

            auto* loadedSound = m_memory.Alloc<LoadedSound>();
            loadedSound->name = m_memory.Dup(assetName.c_str());

            auto& sound = loadedSound->sound;
            std::memcpy(&sound.wFormatTag, format, 16u);
            std::memcpy(&sound.cbSize, &bytes[36u], sizeof(sound.cbSize));
            std::memcpy(&sound.unknown_18[2], &dataOffset, sizeof(dataOffset));
            sound.playBegin = loopStart;
            sound.playLength = loopEnd;

            auto* soundData = m_memory.Alloc<char>(dataLength);
            std::memcpy(soundData, data, dataLength);
            sound.data_len = dataLength;
            sound.data = soundData;

            return AssetCreationResult::Success(context.AddAsset<AssetLoadedSound>(assetName, loadedSound));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace sound
{
    std::unique_ptr<AssetCreator<AssetLoadedSound>> CreateLoadedSoundLoaderIW4(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<LoadedSoundLoader>(memory, searchPath);
    }
} // namespace sound
