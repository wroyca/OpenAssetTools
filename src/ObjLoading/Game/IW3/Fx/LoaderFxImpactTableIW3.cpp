#include "LoaderFxImpactTableIW3.h"

#include "FX/ImpactTableCsvLoader.h"
#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Utils/Logging/Log.h"
#include "Zone/Zone.h"

#include <format>
#include <optional>
#include <string>
#include <vector>

using namespace IW3;

namespace
{
    class LoaderFxImpactTable final : public AssetCreator<AssetImpactFx>
    {
    public:
        LoaderFxImpactTable(MemoryManager& memory, ISearchPath& searchPath, const Zone& zone)
            : m_memory(memory),
              m_search_path(searchPath),
              m_zone(zone)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto fileNames = fx::FindImpactTableFiles(m_search_path);
            if (fileNames.empty())
                return AssetCreationResult::NoAction();

            auto* table = m_memory.Alloc<FxImpactTable>();
            const std::string tableName = assetName == "default" ? assetName : "";
            table->name = m_memory.Dup(tableName.c_str());
            table->table = m_memory.Alloc<FxImpactEntry>(fx_constants::IMPACT_TYPE_COUNT);
            AssetRegistration<AssetImpactFx> registration(tableName, table);

            if (!fx::LoadImpactTableCsv<AssetFx>(m_search_path,
                                                 fileNames,
                                                 table->table,
                                                 fx_constants::IMPACT_TYPE_NAMES,
                                                 surfaceTypeNames,
                                                 fx_constants::FLESH_TYPE_NAMES,
                                                 SURF_TYPE_FLESH,
                                                 context,
                                                 registration))
                return AssetCreationResult::Failure();

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
        const Zone& m_zone;
    };
} // namespace

namespace fx
{
    std::unique_ptr<AssetCreator<AssetImpactFx>> CreateImpactTableLoaderIW3(MemoryManager& memory, ISearchPath& searchPath, const Zone& zone)
    {
        return std::make_unique<LoaderFxImpactTable>(memory, searchPath, zone);
    }
} // namespace fx
