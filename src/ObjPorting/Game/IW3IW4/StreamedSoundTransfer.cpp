#include "StreamedSoundTransfer.h"

#include "Algorithms/AlgorithmSha256.h"
#include "Game/IGame.h"
#include "Utils/StringUtils.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <string_view>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::uint16_t WAVE_FORMAT_PCM = 1u;
        constexpr std::size_t IW3_STREAMED_LOCATION_BUFFER = 128u;
        constexpr std::size_t IW4_STREAMED_LOCATION_BUFFER = 64u;
        constexpr std::size_t RELOCATED_DIGEST_BYTES = 16u;
        constexpr std::size_t ID3_HEADER_SIZE = 10u;

        std::uint32_t ReadLittle32(const std::span<const std::uint8_t> data, const std::size_t offset)
        {
            return static_cast<std::uint32_t>(data[offset]) | static_cast<std::uint32_t>(data[offset + 1u]) << 8u
                   | static_cast<std::uint32_t>(data[offset + 2u]) << 16u | static_cast<std::uint32_t>(data[offset + 3u]) << 24u;
        }

        std::uint16_t ReadLittle16(const std::span<const std::uint8_t> data, const std::size_t offset)
        {
            return static_cast<std::uint16_t>(data[offset] | data[offset + 1u] << 8u);
        }

        bool HasTag(const std::span<const std::uint8_t> data, const std::size_t offset, const std::string_view tag)
        {
            if (offset + tag.size() > data.size())
                return false;

            for (auto i = 0uz; i < tag.size(); i++)
            {
                if (data[offset + i] != static_cast<std::uint8_t>(tag[i]))
                    return false;
            }

            return true;
        }

        std::expected<StreamedAudio, std::string> IdentifyWave(const std::span<const std::uint8_t> data)
        {
            if (data.size() < 12u || !HasTag(data, 8u, "WAVE"))
                return std::unexpected("it is a RIFF file but not a WAVE file");

            const auto riffSize = ReadLittle32(data, 4u);
            if (riffSize < 4u || riffSize > data.size() - 8u)
                return std::unexpected(std::format("its RIFF size {} doesn't fit its {} bytes", riffSize, data.size()));

            const auto end = 8uz + riffSize;
            std::optional<StreamedAudio> format;
            std::uint16_t blockAlign = 0u;
            std::optional<std::uint32_t> dataSize;
            auto offset = 12uz;
            while (offset + 8u <= end)
            {
                const auto chunkSize = ReadLittle32(data, offset + 4u);
                if (chunkSize > end - offset - 8u)
                    return std::unexpected(std::format("its chunk at {} has size {}, past the end of the RIFF data", offset, chunkSize));

                if (HasTag(data, offset, "fmt "))
                {
                    if (format)
                        return std::unexpected("it has two format chunks");
                    if (chunkSize < 16u)
                        return std::unexpected(std::format("its format chunk has {} bytes, fewer than the 16 of a PCM format", chunkSize));

                    const auto tag = ReadLittle16(data, offset + 8u);
                    if (tag != WAVE_FORMAT_PCM)
                        return std::unexpected(std::format("its WAVE format tag is {}, while both engines are only established to stream PCM (1)", tag));

                    format = StreamedAudio{
                        .m_format = StreamedAudioFormat::PCM_WAVE,
                        .m_channels = ReadLittle16(data, offset + 10u),
                        .m_sample_rate = ReadLittle32(data, offset + 12u),
                        .m_bits_per_sample = ReadLittle16(data, offset + 22u),
                    };
                    blockAlign = ReadLittle16(data, offset + 20u);
                }
                else if (HasTag(data, offset, "data"))
                {
                    if (dataSize)
                        return std::unexpected("it has two data chunks");
                    dataSize = chunkSize;
                }

                offset += 8u + chunkSize + (chunkSize & 1u);
            }

            if (!format)
                return std::unexpected("it has no format chunk");
            if (!dataSize)
                return std::unexpected("it has no data chunk");
            if (format->m_bits_per_sample != 16u)
                return std::unexpected(std::format("it has {} bits per sample, while IW4 streams only 16-bit PCM", format->m_bits_per_sample));
            if (format->m_channels != 1u && format->m_channels != 2u)
                return std::unexpected(std::format("it has {} channels, while speaker maps route only mono and stereo", format->m_channels));
            if (format->m_sample_rate == 0u)
                return std::unexpected("its sample rate is 0");
            if (blockAlign != format->m_channels * 2u)
                return std::unexpected(std::format("its block alignment {} isn't {} channels of 16 bits", blockAlign, format->m_channels));
            if (*dataSize % blockAlign != 0u)
                return std::unexpected(std::format("its {} bytes of samples aren't whole frames of {} bytes", *dataSize, blockAlign));

            return *format;
        }

        struct MpegFrame
        {
            unsigned m_sample_rate;
            unsigned m_channels;
            std::size_t m_length;
        };

        std::optional<MpegFrame> ReadMpegLayer3Frame(const std::span<const std::uint8_t> data, const std::size_t offset)
        {
            static constexpr std::array<std::array<unsigned, 3>, 4> SAMPLE_RATES{
                {{11025u, 12000u, 8000u}, {0u, 0u, 0u}, {22050u, 24000u, 16000u}, {44100u, 48000u, 32000u}}
            };
            static constexpr std::array<unsigned, 15> MPEG1_BIT_RATES{0u, 32u, 40u, 48u, 56u, 64u, 80u, 96u, 112u, 128u, 160u, 192u, 224u, 256u, 320u};
            static constexpr std::array<unsigned, 15> MPEG2_BIT_RATES{0u, 8u, 16u, 24u, 32u, 40u, 48u, 56u, 64u, 80u, 96u, 112u, 128u, 144u, 160u};

            if (offset + 4u > data.size())
                return std::nullopt;

            const auto header = static_cast<std::uint32_t>(data[offset]) << 24u | static_cast<std::uint32_t>(data[offset + 1u]) << 16u
                                | static_cast<std::uint32_t>(data[offset + 2u]) << 8u | data[offset + 3u];
            const auto version = header >> 19u & 3u;
            const auto layer = header >> 17u & 3u;
            const auto bitRateIndex = header >> 12u & 15u;
            const auto sampleRateIndex = header >> 10u & 3u;
            if ((header >> 21u) != 0x7FFu || version == 1u || layer != 1u || bitRateIndex == 0u || bitRateIndex == 15u || sampleRateIndex == 3u)
                return std::nullopt;

            const auto mpeg1 = version == 3u;
            const auto sampleRate = SAMPLE_RATES[version][sampleRateIndex];
            const auto bitRate = (mpeg1 ? MPEG1_BIT_RATES : MPEG2_BIT_RATES)[bitRateIndex] * 1000u;
            const auto length = (mpeg1 ? 144u : 72u) * bitRate / sampleRate + (header >> 9u & 1u);

            return MpegFrame{
                .m_sample_rate = sampleRate,
                .m_channels = (header >> 6u & 3u) == 3u ? 1u : 2u,
                .m_length = length,
            };
        }

        std::expected<StreamedAudio, std::string> IdentifyMpeg(const std::span<const std::uint8_t> data)
        {
            auto offset = 0uz;
            if (HasTag(data, 0u, "ID3"))
            {
                if (data.size() < ID3_HEADER_SIZE)
                    return std::unexpected("its ID3 tag is cut short");
                if ((data[6] | data[7] | data[8] | data[9]) & 0x80u)
                    return std::unexpected("its ID3 tag size is malformed");

                offset =
                    ID3_HEADER_SIZE
                    + (static_cast<std::size_t>(data[6]) << 21u | static_cast<std::size_t>(data[7]) << 14u | static_cast<std::size_t>(data[8]) << 7u | data[9]);
            }

            const auto first = ReadMpegLayer3Frame(data, offset);
            if (!first)
                return std::unexpected(std::format("it has no MPEG audio layer III frame at {}, where the IW4 streamer reads the first one", offset));

            const auto next = offset + first->m_length;
            if (next < data.size())
            {
                const auto second = ReadMpegLayer3Frame(data, next);
                if (!second || second->m_sample_rate != first->m_sample_rate || second->m_channels != first->m_channels)
                    return std::unexpected(std::format("its first MPEG frame at {} isn't followed by a matching frame", offset));
            }

            return StreamedAudio{
                .m_format = StreamedAudioFormat::MPEG_LAYER3,
                .m_channels = first->m_channels,
                .m_sample_rate = first->m_sample_rate,
                .m_bits_per_sample = 16u,
            };
        }

        std::optional<std::string> CheckPathPart(const std::string_view part, const std::string_view what, const bool allowSeparators)
        {
            if (part.empty())
                return std::format("its {} is empty", what);
            if (part.front() == '/' || part.front() == '\\')
                return std::format(R"(its {} "{}" starts with a separator)", what, part);

            auto start = 0uz;
            while (start <= part.size())
            {
                auto end = part.find_first_of("/\\", start);
                if (end == std::string_view::npos)
                    end = part.size();
                const auto component = part.substr(start, end - start);
                if (end != part.size() && !allowSeparators)
                    return std::format(R"(its {} "{}" contains a separator)", what, part);
                if (component.empty() || component == "." || component == "..")
                    return std::format(R"(its {} "{}" leaves the sound directory or has an empty component)", what, part);
                start = end + 1u;
            }

            for (const auto c : part)
            {
                if (c == ':' || static_cast<unsigned char>(c) < 0x20u)
                    return std::format(R"(its {} "{}" contains a character no game path may hold)", what, part);
            }

            return std::nullopt;
        }
    } // namespace

    std::expected<std::string, std::string> StreamedSoundPath(const char* directory, const char* name)
    {
        if (!directory || !name)
            return std::unexpected("its streamed file has no directory or name");
        if (auto error = CheckPathPart(directory, "streamed directory", true))
            return std::unexpected(*error);
        if (auto error = CheckPathPart(name, "streamed file name", false))
            return std::unexpected(*error);

        auto path = std::format("sound/{}/{}", directory, name);
        std::ranges::replace(path, '\\', '/');
        return path;
    }

    std::expected<StreamedAudio, std::string> IdentifyStreamedAudio(const std::span<const std::uint8_t> data)
    {
        if (data.empty())
            return std::unexpected("it is empty");
        if (HasTag(data, 0u, "RIFF"))
            return IdentifyWave(data);
        if (HasTag(data, 0u, "ID3") || (data.size() >= 2u && data[0] == 0xFFu && (data[1] & 0xE0u) == 0xE0u))
            return IdentifyMpeg(data);

        return std::unexpected("it is neither a WAVE file nor MPEG audio");
    }

    std::size_t MaxStreamedLocation(const GameId game)
    {
        return (game == GameId::IW4 ? IW4_STREAMED_LOCATION_BUFFER : IW3_STREAMED_LOCATION_BUFFER) - 1u;
    }

    StreamedLocation RelocatedStreamedSound(const GameId sourceGame, const std::string& name, const std::span<const std::uint8_t> data)
    {
        const auto hash = cryptography::CreateSha256();
        hash->Init();
        hash->Process(data.data(), data.size());
        std::vector<std::uint8_t> digest(hash->GetHashSize());
        hash->Finish(digest.data());

        std::string relocatedName;
        for (auto i = 0uz; i < RELOCATED_DIGEST_BYTES; i++)
            relocatedName += std::format("{:02x}", digest[i]);

        auto extension = std::filesystem::path(name).extension().string();
        utils::MakeStringLowerCase(extension);
        relocatedName += extension;

        std::string game = IGame::GetGameById(sourceGame)->GetShortName();
        utils::MakeStringLowerCase(game);
        return StreamedLocation{.m_directory = std::format("porting_{}", game), .m_name = std::move(relocatedName)};
    }

    std::expected<StreamedLocation, std::string> TransferStreamedSound(const ConversionContext& conversion, const char* directory, const char* name)
    {
        const auto path = StreamedSoundPath(directory, name);
        if (!path)
            return std::unexpected(path.error());

        auto data = conversion.ReadSourceResource(*path);
        if (!data)
            return std::unexpected(std::format("its streamed file can't be read: {}", data.error()));

        if (const auto audio = IdentifyStreamedAudio(*data); !audio)
            return std::unexpected(std::format(R"(its streamed file "{}" can't be streamed by both engines: {})", *path, audio.error()));

        const auto destinationGame = conversion.GetDestinationZone().m_game_id;
        const auto maxLocation = MaxStreamedLocation(destinationGame);
        const auto holdsOther = [&conversion](const std::string& candidate, const std::vector<std::uint8_t>& contents) -> std::optional<std::string>
        {
            if (const auto stock = conversion.ReadDestinationStockResource(candidate); stock && *stock != contents)
                return "the destination stock resource holds other data";
            if (const auto* generated = conversion.FindDestinationResource(candidate); generated && *generated != contents)
                return "another generated resource holds other data there";
            return std::nullopt;
        };

        StreamedLocation location{.m_directory = directory, .m_name = name};
        auto destinationPath = *path;
        const auto originalFits = location.m_directory.size() + 1u + location.m_name.size() <= maxLocation;
        const auto conflict = holdsOther(*path, *data);
        if (conflict || !originalFits)
        {
            location = RelocatedStreamedSound(conversion.SourceZones().front()->m_game_id, name, *data);
            destinationPath = std::format("sound/{}/{}", location.m_directory, location.m_name);
            const auto why =
                conflict
                    ? *conflict
                    : std::format("{} keeps only {} characters of its directory and name", GameId_Names[static_cast<unsigned>(destinationGame)], maxLocation);
            if (location.m_directory.size() + 1u + location.m_name.size() > maxLocation)
                return std::unexpected(
                    std::format(R"(its streamed file "{}" can't keep its path ({}) and its relocated path "{}" is too long too)", *path, why, destinationPath));
            if (const auto relocatedConflict = holdsOther(destinationPath, *data))
            {
                return std::unexpected(std::format(
                    R"(its streamed file "{}" can't keep its path ({}) and can't be relocated to "{}": {})", *path, why, destinationPath, *relocatedConflict));
            }
        }

        if (auto error = conversion.AddDestinationResource(destinationPath, std::move(*data)))
            return std::unexpected(std::format(R"(its streamed file "{}" can't be added to the destination: {})", destinationPath, *error));

        return location;
    }
} // namespace porting::iw3_iw4
