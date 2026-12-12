#include "LoaderFxImpactTableIW3.h"

#include "Csv/CsvStream.h"
#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Utils/Logging/Log.h"

#include <format>
#include <optional>
#include <string>
#include <vector>

using namespace IW3;

namespace
{
    template<size_t N> std::optional<size_t> FindName(const char* (&names)[N], const std::string& name)
    {
        for (auto i = 0uz; i < N; i++)
        {
            if (name == names[i])
                return i;
        }

        return std::nullopt;
    }

    class LoaderFxImpactTable final : public AssetCreator<AssetImpactFx>
    {
    public:
        LoaderFxImpactTable(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        // The table of a zone is impactfx/<zone>.csv. Without one, fall back
        // to the mod tools' fx/iw_impacts.csv, which the stock linker uses
        // for every map.
        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            auto fileName = std::format("impactfx/{}.csv", assetName);
            auto file = m_search_path.Open(fileName);
            if (!file.IsOpen())
            {
                fileName = "fx/iw_impacts.csv";
                file = m_search_path.Open(fileName);
                if (!file.IsOpen())
                    return AssetCreationResult::NoAction();
            }

            auto* table = m_memory.Alloc<FxImpactTable>();
            const std::string tableName = assetName == "default" ? assetName : "";
            table->name = m_memory.Dup(tableName.c_str());
            table->table = m_memory.Alloc<FxImpactEntry>(fx_constants::IMPACT_TYPE_COUNT);
            AssetRegistration<AssetImpactFx> registration(tableName, table);

            bool fleshListed[fx_constants::IMPACT_TYPE_COUNT][FX_FLESHTYPE_COUNT]{};

            const CsvInputStream csv(*file.m_stream);
            std::vector<std::string> row;
            auto line = 0u;
            while (csv.NextRow(row))
            {
                line++;
                if (row.empty() || row[0].empty() || row[0][0] == '#')
                    continue;

                if (row.size() < 2)
                {
                    con::error("{} line {}: expected an impact type and a surface type", fileName, line);
                    return AssetCreationResult::Failure();
                }

                const auto impactType = FindName(fx_constants::IMPACT_TYPE_NAMES, row[0]);
                if (!impactType)
                {
                    con::error("{} line {}: unknown impact type \"{}\"", fileName, line, row[0]);
                    return AssetCreationResult::Failure();
                }

                FxEffectDef* effect = nullptr;
                if (row.size() > 2 && !row[2].empty())
                {
                    auto* effectInfo = context.LoadDependency<AssetFx>(row[2]);
                    if (!effectInfo)
                    {
                        con::error("{} line {}: failed to load effect \"{}\"", fileName, line, row[2]);
                        return AssetCreationResult::Failure();
                    }

                    registration.AddDependency(effectInfo);
                    effect = effectInfo->Asset();
                }

                auto& entry = table->table[*impactType];
                if (const auto surfaceType = FindName(surfaceTypeNames, row[1]))
                    entry.nonflesh[*surfaceType] = effect;
                else if (const auto fleshType = FindName(fx_constants::FLESH_TYPE_NAMES, row[1]))
                {
                    entry.flesh[*fleshType] = effect;
                    fleshListed[*impactType][*fleshType] = effect != nullptr;
                }
                else
                {
                    con::error("{} line {}: unknown surface type \"{}\"", fileName, line, row[1]);
                    return AssetCreationResult::Failure();
                }
            }

            for (auto impactType = 0uz; impactType < fx_constants::IMPACT_TYPE_COUNT; impactType++)
            {
                auto& entry = table->table[impactType];
                for (auto fleshType = 0uz; fleshType < FX_FLESHTYPE_COUNT; fleshType++)
                {
                    if (!fleshListed[impactType][fleshType])
                        entry.flesh[fleshType] = entry.nonflesh[SURF_TYPE_FLESH];
                }
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace fx
{
    std::unique_ptr<AssetCreator<AssetImpactFx>> CreateImpactTableLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<LoaderFxImpactTable>(memory, searchPath);
    }
} // namespace fx
