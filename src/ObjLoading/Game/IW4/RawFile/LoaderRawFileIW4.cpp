#include "LoaderRawFileIW4.h"

#include "Game/IW4/IW4.h"
#include "SearchPath/SearchPathSearchOptions.h"
#include "Utils/Logging/Log.h"

#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <string>
#include <zlib.h>

using namespace IW4;

namespace
{
    constexpr size_t COMPRESSED_BUFFER_SIZE_PADDING = 64u;

    class RawFileLoader final : public AssetCreator<AssetRawFile>
    {
    public:
        RawFileLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto file = m_search_path.Open(assetName);
            if (!file.IsOpen())
            {
                auto isDirectory = false;
                m_search_path.Find(SearchPathSearchOptions().IncludeSubdirectories(true).FilterPrefix(assetName + "/"),
                                   [&isDirectory](const std::string&)
                                   {
                                       isDirectory = true;
                                   });
                if (!isDirectory)
                    return AssetCreationResult::NoAction();

                auto* rawFile = m_memory.Alloc<RawFile>();
                rawFile->name = m_memory.Dup(assetName.c_str());
                rawFile->len = 0;
                rawFile->compressedLen = 0;
                rawFile->data.buffer = m_memory.Alloc<char>(1u);
                return AssetCreationResult::Success(context.AddAsset<AssetRawFile>(assetName, rawFile));
            }

            const auto uncompressedBuffer = std::make_unique<char[]>(static_cast<size_t>(file.m_length));
            file.m_stream->read(uncompressedBuffer.get(), file.m_length);
            if (file.m_stream->gcount() != file.m_length)
                return AssetCreationResult::Failure();

            const auto compressionBufferSize = static_cast<size_t>(file.m_length + COMPRESSED_BUFFER_SIZE_PADDING);
            auto* compressedBuffer = m_memory.Alloc<char>(compressionBufferSize);

            z_stream_s zs{};

            zs.zalloc = Z_NULL;
            zs.zfree = Z_NULL;
            zs.opaque = Z_NULL;
            zs.avail_in = static_cast<uInt>(file.m_length);
            zs.avail_out = static_cast<unsigned>(compressionBufferSize);
            zs.next_in = reinterpret_cast<const Bytef*>(uncompressedBuffer.get());
            zs.next_out = reinterpret_cast<Bytef*>(compressedBuffer);

            int ret = deflateInit(&zs, Z_BEST_COMPRESSION);

            if (ret != Z_OK)
            {
                throw std::runtime_error("Initializing deflate failed");
            }

            ret = deflate(&zs, Z_FINISH);

            if (ret != Z_STREAM_END)
            {
                con::error("Deflate failed for loading rawfile \"{}\"", assetName);
                deflateEnd(&zs);
                return AssetCreationResult::Failure();
            }

            const auto compressedSize = compressionBufferSize - zs.avail_out;

            deflateEnd(&zs);

            auto* rawFile = m_memory.Alloc<RawFile>();
            rawFile->name = m_memory.Dup(assetName.c_str());
            rawFile->len = static_cast<int>(file.m_length);

            if (compressedSize <= static_cast<size_t>(file.m_length))
            {
                rawFile->compressedLen = static_cast<int>(compressedSize);
                rawFile->data.compressedBuffer = static_cast<const char*>(compressedBuffer);
            }
            else
            {
                auto* buffer = m_memory.Alloc<char>(static_cast<size_t>(file.m_length) + 1u);
                std::memcpy(buffer, uncompressedBuffer.get(), static_cast<size_t>(file.m_length));
                buffer[file.m_length] = '\0';

                rawFile->compressedLen = 0;
                rawFile->data.buffer = buffer;
            }

            return AssetCreationResult::Success(context.AddAsset<AssetRawFile>(assetName, rawFile));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace raw_file
{
    std::unique_ptr<AssetCreator<AssetRawFile>> CreateLoaderIW4(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<RawFileLoader>(memory, searchPath);
    }
} // namespace raw_file
