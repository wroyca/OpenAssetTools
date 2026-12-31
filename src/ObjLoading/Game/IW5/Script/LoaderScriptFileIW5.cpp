#include "LoaderScriptFileIW5.h"

#include "Game/IW5/IW5.h"
#include "Pool/GlobalAssetPool.h"
#include "ScriptCompilerIW5.h"
#include "ScriptDrawsIW5.h"
#include "Utils/Logging/Log.h"
#include "xsk/gsc/common/assembly.hpp"
#include "xsk/stdinc.hpp"

#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <sstream>
#include <zlib.h>

using namespace IW5;

namespace
{
    class ScriptLoader final : public AssetCreator<AssetScript>
    {
    public:
        ScriptLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            // See https://github.com/xensik/gsc-tool#file-format for an in-depth explanation about the .gscbin format
            const auto file = m_search_path.Open(std::format("{}.gscbin", assetName));
            if (!file.IsOpen())
            {
                if (const auto source = m_search_path.Open(std::format("{}.gsc", assetName)); source.IsOpen())
                    return CompileAsset(assetName, *source.m_stream, context);

                return AssetCreationResult::NoAction();
            }

            const auto fileBuffer = std::make_unique<char[]>(static_cast<size_t>(file.m_length));
            file.m_stream->read(fileBuffer.get(), file.m_length);
            if (file.m_stream->gcount() != file.m_length)
                return AssetCreationResult::Failure();

            auto* scriptFile = m_memory.Alloc<ScriptFile>();
            scriptFile->name = m_memory.Dup(assetName.c_str());

            // Retrieve data from the buffer
            size_t offset = 0;

            // Read past the name pointer, we will use the one from assetName
            offset += strlen(fileBuffer.get()) + 1;

            std::memcpy(&scriptFile->compressedLen, fileBuffer.get() + offset, sizeof(scriptFile->compressedLen));
            offset += sizeof(scriptFile->compressedLen);

            std::memcpy(&scriptFile->len, fileBuffer.get() + offset, sizeof(scriptFile->len));
            offset += sizeof(scriptFile->len);

            std::memcpy(&scriptFile->bytecodeLen, fileBuffer.get() + offset, sizeof(scriptFile->bytecodeLen));
            offset += sizeof(scriptFile->bytecodeLen);

            if (scriptFile->compressedLen < 0 || scriptFile->bytecodeLen < 0)
            {
                con::error("Invalid length of the buffers in {} specified", assetName);
                return AssetCreationResult::Failure();
            }

            if (offset + static_cast<size_t>(scriptFile->compressedLen + scriptFile->bytecodeLen) > static_cast<size_t>(file.m_length))
            {
                con::error("Specified length in {} GSC BIN structure exceeds the actual file size", assetName);
                return AssetCreationResult::Failure();
            }

            if (scriptFile->compressedLen > 0)
            {
                scriptFile->buffer = m_memory.Alloc<char>(scriptFile->compressedLen);
                std::memcpy(const_cast<char*>(scriptFile->buffer), fileBuffer.get() + offset, scriptFile->compressedLen);
                offset += scriptFile->compressedLen;
            }
            else
                scriptFile->buffer = nullptr;

            if (scriptFile->bytecodeLen > 0)
            {
                scriptFile->bytecode = m_memory.Alloc<unsigned char>(scriptFile->bytecodeLen);
                std::memcpy(scriptFile->bytecode, fileBuffer.get() + offset, scriptFile->bytecodeLen);
            }
            else
                scriptFile->bytecode = nullptr;

            return AssetCreationResult::Success(context.AddAsset<AssetScript>(assetName, scriptFile));
        }

    private:
        AssetCreationResult CompileAsset(const std::string& assetName, std::istream& stream, AssetCreationContext& context)
        {
            std::ostringstream text;
            text << stream.rdbuf();

            if (!m_compiler)
                m_compiler = std::make_unique<script::CompilerIW5>();

            std::string error;
            const auto assembly = m_compiler->Compile(text.str(), false, error);
            if (!assembly)
            {
                con::error("Could not compile script {}: {}", assetName, error);
                return AssetCreationResult::Failure();
            }

            std::vector<std::uint8_t> bytecode;
            std::vector<std::uint8_t> stack;
            m_compiler->Assemble(*assembly, bytecode, stack);

            script::DrawPlacement placement;
            const auto& scriptDraws = context.GetZone().m_script_draws;
            if (const auto entry = scriptDraws.find(assetName); entry != scriptDraws.end())
            {
                const auto parsed = script::PlacementFromString(entry->second);
                if (!parsed)
                {
                    con::error("Invalid script draws for {}: \"{}\"", assetName, entry->second);
                    return AssetCreationResult::Failure();
                }

                placement = *parsed;
            }

            script::FillOperands(bytecode, script::DrawsOfAssembly(*assembly), placement);

            auto compressedSize = compressBound(static_cast<uLong>(stack.size()));
            std::vector<Bytef> compressed(compressedSize);
            if (compress2(compressed.data(), &compressedSize, stack.data(), static_cast<uLong>(stack.size()), Z_BEST_COMPRESSION) != Z_OK)
            {
                con::error("Could not compress the strings of script {}", assetName);
                return AssetCreationResult::Failure();
            }

            auto* scriptFile = m_memory.Alloc<ScriptFile>();
            scriptFile->name = m_memory.Dup(assetName.c_str());
            scriptFile->compressedLen = static_cast<int>(compressedSize);
            scriptFile->len = static_cast<int>(stack.size());
            scriptFile->bytecodeLen = static_cast<int>(bytecode.size());

            auto* buffer = m_memory.Alloc<char>(compressedSize);
            std::memcpy(buffer, compressed.data(), compressedSize);
            scriptFile->buffer = buffer;

            if (!bytecode.empty())
            {
                scriptFile->bytecode = m_memory.Alloc<unsigned char>(bytecode.size());
                std::memcpy(scriptFile->bytecode, bytecode.data(), bytecode.size());
            }
            else
                scriptFile->bytecode = nullptr;

            return AssetCreationResult::Success(context.AddAsset<AssetScript>(assetName, scriptFile));
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
        std::unique_ptr<script::CompilerIW5> m_compiler;
    };
} // namespace

namespace script
{
    std::unique_ptr<AssetCreator<AssetScript>> CreateLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<ScriptLoader>(memory, searchPath);
    }
} // namespace script
