#include "WavReader.h"

#include "Utils/Logging/Log.h"

#include <algorithm>
#include <cstring>

namespace
{
    template<typename T> bool ReadValue(std::istream& stream, T& out)
    {
        stream.read(reinterpret_cast<char*>(&out), sizeof(T));
        return stream.gcount() == sizeof(T);
    }
} // namespace

namespace wav
{
    std::optional<PcmSound> ReadPcm(std::istream& stream, const std::string& fileName)
    {
        uint32_t riffId;
        uint32_t riffSize;
        uint32_t waveId;

        if (!ReadValue(stream, riffId) || !ReadValue(stream, riffSize) || !ReadValue(stream, waveId) || riffId != WAV_CHUNK_ID_RIFF || waveId != WAV_WAVE_ID)
        {
            con::error("Sound file \"{}\" is not a RIFF wave file", fileName);
            return std::nullopt;
        }

        PcmSound sound{};
        auto hasFormat = false;
        auto hasData = false;

        WavChunkHeader chunk;
        while (!hasData && ReadValue(stream, chunk))
        {
            if (chunk.chunkID == WAV_CHUNK_ID_FMT)
            {
                if (chunk.chunkSize < sizeof(WavFormatChunkPcm))
                {
                    con::error("Sound file \"{}\" has a format chunk that is too small", fileName);
                    return std::nullopt;
                }

                if (!ReadValue(stream, sound.m_format))
                    break;

                stream.ignore(chunk.chunkSize - sizeof(WavFormatChunkPcm) + (chunk.chunkSize & 1u));
                hasFormat = true;
            }
            else if (chunk.chunkID == WAV_CHUNK_ID_DATA)
            {
                sound.m_data.resize(chunk.chunkSize);
                stream.read(reinterpret_cast<char*>(sound.m_data.data()), chunk.chunkSize);
                if (static_cast<uint32_t>(stream.gcount()) != chunk.chunkSize)
                {
                    con::error("Sound file \"{}\" has a truncated data chunk", fileName);
                    return std::nullopt;
                }

                hasData = true;
            }
            else
            {
                auto& data = sound.m_other_chunks[chunk.chunkID];
                data.resize(chunk.chunkSize);
                stream.read(reinterpret_cast<char*>(data.data()), chunk.chunkSize);

                stream.ignore(chunk.chunkSize & 1u);
            }
        }

        if (!hasFormat || !hasData)
        {
            con::error("Sound file \"{}\" is missing its format and/or data chunk", fileName);
            return std::nullopt;
        }

        if (sound.m_format.wFormatTag != WavFormat::PCM)
        {
            con::error("Sound file \"{}\" has unsupported format {}; only PCM is supported", fileName, static_cast<int>(sound.m_format.wFormatTag));
            return std::nullopt;
        }

        return sound;
    }
} // namespace wav
