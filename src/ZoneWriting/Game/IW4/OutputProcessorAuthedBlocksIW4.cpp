#include "OutputProcessorAuthedBlocksIW4.h"

#include "Cryptography.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/ZoneConstantsIW4.h"

#include <algorithm>
#include <cstring>
#include <type_traits>

using namespace IW4;

namespace
{
    class LinkerFiller
    {
    public:
        LinkerFiller()
            : m_state(0x23A70FB4u)
        {
        }

        void Fill(void* buffer, const size_t size)
        {
            auto* bytes = static_cast<std::uint8_t*>(buffer);
            for (auto i = 0uz; i < size; i++)
            {
                m_state = m_state * 214013u + 2531011u;
                bytes[i] = static_cast<std::uint8_t>(((m_state >> 16u) & 0x7FFFu) >> 8u);
            }
        }

    private:
        std::uint32_t m_state;
    };

    void Sha256(const void* data, const size_t size, void* hash)
    {
        const auto sha256 = cryptography::CreateSha256();
        sha256->Init();
        sha256->Process(data, size);
        sha256->Finish(hash);
    }
} // namespace

OutputProcessorAuthedBlocks::OutputProcessorAuthedBlocks(std::string zoneName, std::vector<std::uint8_t> signature)
    : m_zone_name(std::move(zoneName)),
      m_signature(std::move(signature)),
      m_flushed(false)
{
}

void OutputProcessorAuthedBlocks::Write(const void* buffer, const size_t length)
{
    const auto* bytes = static_cast<const std::uint8_t*>(buffer);
    m_data.insert(m_data.end(), bytes, bytes + length);
}

void OutputProcessorAuthedBlocks::Flush()
{
    if (m_flushed || m_data.empty())
        return;

    m_flushed = true;
    WriteAuthedBlocks();
    m_base_stream->Flush();
}

int64_t OutputProcessorAuthedBlocks::Pos()
{
    return m_base_stream->Pos() + static_cast<int64_t>(m_data.size());
}

void OutputProcessorAuthedBlocks::WriteAuthedBlocks()
{
    constexpr auto chunkSize = ZoneConstants::AUTHED_CHUNK_SIZE;
    constexpr auto chunksPerGroup = static_cast<size_t>(ZoneConstants::AUTHED_CHUNK_COUNT_PER_GROUP);
    constexpr auto hashSize = sizeof(DB_AuthHash::bytes);
    constexpr auto masterHashCount = std::extent_v<decltype(DB_AuthSubHeader::masterBlockHashes)>;

    LinkerFiller filler;

    const auto chunkCount = std::max((m_data.size() + chunkSize - 1u) / chunkSize, 1uz);
    const auto groupCount = (chunkCount + chunksPerGroup - 1u) / chunksPerGroup;

    const auto dataSize = m_data.size();
    m_data.resize(chunkCount * chunkSize);
    filler.Fill(m_data.data() + dataSize, m_data.size() - dataSize);

    std::vector<std::uint8_t> hashChunks(groupCount * chunkSize);
    for (auto group = 0uz; group < groupCount; group++)
    {
        auto* hashChunk = &hashChunks[group * chunkSize];
        const auto firstChunk = group * chunksPerGroup;
        const auto groupChunks = std::min(chunksPerGroup, chunkCount - firstChunk);
        for (auto chunk = 0uz; chunk < groupChunks; chunk++)
            Sha256(&m_data[(firstChunk + chunk) * chunkSize], chunkSize, &hashChunk[chunk * hashSize]);

        filler.Fill(&hashChunk[groupChunks * hashSize], chunkSize - groupChunks * hashSize);
    }

    DB_AuthHeader header{};
    std::memcpy(header.magic, ZoneConstants::MAGIC_AUTH_HEADER, sizeof(header.magic));
    std::strncpy(header.subheader.fastfileName, m_zone_name.c_str(), sizeof(header.subheader.fastfileName));
    for (auto group = 0uz; group < groupCount; group++)
        Sha256(&hashChunks[group * chunkSize], chunkSize, header.subheader.masterBlockHashes[group].bytes);
    filler.Fill(header.subheader.masterBlockHashes[groupCount].bytes, (masterHashCount - groupCount) * hashSize);

    Sha256(&header.subheader, sizeof(header.subheader), header.subheaderHash.bytes);
    std::memcpy(header.signedSubheaderHash.bytes, m_signature.data(), std::min(m_signature.size(), sizeof(header.signedSubheaderHash.bytes)));

    std::vector<std::uint8_t> authChunk(chunkSize);
    std::memcpy(authChunk.data(), &header, sizeof(header));
    filler.Fill(&authChunk[sizeof(header)], chunkSize - sizeof(header));
    m_base_stream->Write(authChunk.data(), authChunk.size());

    for (auto group = 0uz; group < groupCount; group++)
    {
        m_base_stream->Write(&hashChunks[group * chunkSize], chunkSize);

        const auto firstChunk = group * chunksPerGroup;
        const auto groupChunks = std::min(chunksPerGroup, chunkCount - firstChunk);
        m_base_stream->Write(&m_data[firstChunk * chunkSize], groupChunks * chunkSize);
    }
}
