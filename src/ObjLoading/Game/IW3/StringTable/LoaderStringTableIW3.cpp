#include "LoaderStringTableIW3.h"

#include "Game/IW3/IW3.h"
#include "StringTable/StringTableLoader.h"
#include "Utils/Logging/Log.h"

using namespace IW3;

namespace
{
    class StringTableLoader final : public AssetCreator<AssetStringTable>
    {
    public:
        StringTableLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto file = m_search_path.Open(assetName);
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            string_table::StringTableLoaderV1<StringTable> loader;
            auto* stringTable = loader.LoadFromStream(assetName, m_memory, *file.m_stream);
            if (!stringTable)
                return AssetCreationResult::Failure();

            if (!stringTable->values)
                stringTable->values = m_memory.Alloc<const char*>();

            const auto cellCount = static_cast<size_t>(stringTable->rowCount) * static_cast<size_t>(stringTable->columnCount);
            for (auto cellIndex = 0uz; cellIndex < cellCount; cellIndex++)
            {
                if (cellIndex % static_cast<size_t>(stringTable->columnCount) == 0uz)
                    continue;

                auto& cell = stringTable->values[cellIndex];
                const auto* value = cell;
                if (value[0] == '\\')
                    value++;

                if (value[0] == '@')
                {
                    auto* localize = context.LoadDependency<AssetLocalize>(value + 1);
                    if (localize && localize->IsReference())
                        localize = context.ForceLoadDependency<AssetLocalize>(value + 1);
                    if (!localize || !localize->Asset()->value)
                    {
                        con::error(R"(Could not find localized string "{}" of string table "{}")", value + 1, assetName);
                        return AssetCreationResult::Failure();
                    }

                    value = localize->Asset()->value;
                }

                cell = value;
            }

            return AssetCreationResult::Success(context.AddAsset<AssetStringTable>(assetName, stringTable));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace string_table
{
    std::unique_ptr<AssetCreator<AssetStringTable>> CreateLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<StringTableLoader>(memory, searchPath);
    }
} // namespace string_table
