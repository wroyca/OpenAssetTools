#include "LoaderImpactFxIW5.h"

#include "FX/ImpactTableCsvLoader.h"
#include "Game/IW5/FX/FxConstantsIW5.h"

using namespace IW5;

namespace
{
    class ImpactFxLoader final : public AssetCreator<AssetImpactFx>
    {
    public:
        ImpactFxLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto fileNames = fx::FindImpactTableFiles(m_search_path);
            if (fileNames.empty())
                return AssetCreationResult::NoAction();

            auto* impactTable = m_memory.Alloc<FxImpactTable>();
            impactTable->name = m_memory.Dup(assetName.c_str());
            impactTable->table = m_memory.Alloc<FxImpactEntry>(fx_constants::IMPACT_TYPE_COUNT);
            AssetRegistration<AssetImpactFx> registration(assetName, impactTable);

            if (!fx::LoadImpactTableCsv<AssetFx>(m_search_path,
                                                 fileNames,
                                                 impactTable->table,
                                                 fx_constants::IMPACT_TYPE_NAMES,
                                                 fx_constants::SURFACE_TYPE_NAMES,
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
    };
} // namespace

namespace fx
{
    std::unique_ptr<AssetCreator<AssetImpactFx>> CreateImpactFxLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<ImpactFxLoader>(memory, searchPath);
    }
} // namespace fx
