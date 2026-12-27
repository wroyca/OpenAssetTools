#include "Asset/AssetCreationContext.h"
#include "Asset/AssetCreatorCollection.h"
#include "Asset/GeneratedResources.h"
#include "Game/IGame.h"
#include "Game/IW3IW4/Material/AdmittedTechniques.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3ToIW4/Fastfile/FastfileConversionIW3ToIW4.h"
#include "Gdt/GdtLookup.h"
#include "IObjLoader.h"
#include "Porting/AssetPorter.h"
#include "Porting/BorrowedAssets.h"
#include "Porting/DestinationStock.h"
#include "Porting/FastfileConversion.h"
#include "Porting/SourceScope.h"
#include "SearchPath/IWD.h"
#include "SearchPath/SearchPaths.h"
#include "Utils/Logging/Log.h"
#include "Zone/Zone.h"
#include "ZoneLoading.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr auto USAGE = R"(usage: Porter [options] --output <file.ff>

  --source-zone-dir <dir>   directory of the source zones
  --source-zone <name>      source zone; the first is the primary, the rest its dependencies
  --source-iwd-dir <dir>    directory of the source game's iwd files
  --stock-zone-dir <dir>    directory of the destination game's zones
  --stock-zone <name>       zone of the destination stock
  --reference-zone <name>   zone of the destination game whose assets may be copied, though the destination doesn't load it
  --technique-zone <name>   zone of the destination game from which only the admitted technique sets are taken, once verified
  --borrow <type>:<name>@<zone>
                            destination asset the source scope lacks, taken with the parts of its closure the stock
                            lacks from a zone of the destination game the destination doesn't load
  --stock-iwd-dir <dir>     directory of the destination game's iwd files
  --iw4x                    the destination runs on IW4x
  --root <type>:<name>[=<destination name>]
                            source asset to port, under another name when one is given
  --map <source>=<destination>
                            convert the primary source zone, the map source, whole as the map destination,
                            instead of porting roots
  --name <zone>             name of the written zone, the output's stem by default
  --output <file.ff>        fastfile to write
  --resources-dir <dir>     directory to write the files the zone loads from iwds, next to the output by default
)";

    struct Root
    {
        std::string m_type;
        std::string m_name;
        std::optional<std::string> m_destination_name;
    };

    struct Options
    {
        fs::path m_source_zone_dir;
        std::vector<std::string> m_source_zones;
        std::optional<fs::path> m_source_iwd_dir;
        fs::path m_stock_zone_dir;
        std::vector<std::string> m_stock_zones;
        std::vector<std::string> m_reference_zones;
        std::vector<std::string> m_technique_zones;
        std::vector<std::string> m_borrows;
        std::optional<fs::path> m_stock_iwd_dir;
        bool m_iw4x = false;
        std::vector<Root> m_roots;
        std::optional<std::pair<std::string, std::string>> m_map;
        std::string m_name;
        fs::path m_output;
        fs::path m_resources_dir;
    };

    std::optional<Root> ParseRoot(const std::string& value)
    {
        const auto colon = value.find(':');
        if (colon == std::string::npos || colon == 0u || colon + 1u == value.size())
            return std::nullopt;

        Root root{value.substr(0, colon), value.substr(colon + 1u), std::nullopt};
        if (const auto equals = root.m_name.find('='); equals != std::string::npos)
        {
            root.m_destination_name = root.m_name.substr(equals + 1u);
            root.m_name.resize(equals);
            if (root.m_name.empty() || root.m_destination_name->empty())
                return std::nullopt;
        }
        return root;
    }

    std::optional<Options> ParseOptions(const int argc, const char** argv)
    {
        Options options;
        for (auto i = 1; i < argc; i++)
        {
            const std::string option(argv[i]);
            if (option == "--iw4x")
            {
                options.m_iw4x = true;
                continue;
            }
            if (option == "--help")
            {
                con::info(USAGE);
                return std::nullopt;
            }
            if (i + 1 == argc)
            {
                con::error("missing value for {}", option);
                return std::nullopt;
            }

            const std::string value(argv[++i]);
            if (option == "--source-zone-dir")
                options.m_source_zone_dir = value;
            else if (option == "--source-zone")
                options.m_source_zones.emplace_back(value);
            else if (option == "--source-iwd-dir")
                options.m_source_iwd_dir = value;
            else if (option == "--stock-zone-dir")
                options.m_stock_zone_dir = value;
            else if (option == "--stock-zone")
                options.m_stock_zones.emplace_back(value);
            else if (option == "--reference-zone")
                options.m_reference_zones.emplace_back(value);
            else if (option == "--technique-zone")
                options.m_technique_zones.emplace_back(value);
            else if (option == "--borrow")
                options.m_borrows.emplace_back(value);
            else if (option == "--stock-iwd-dir")
                options.m_stock_iwd_dir = value;
            else if (option == "--name")
                options.m_name = value;
            else if (option == "--output")
                options.m_output = value;
            else if (option == "--resources-dir")
                options.m_resources_dir = value;
            else if (option == "--map")
            {
                const auto equals = value.find('=');
                if (equals == std::string::npos || equals == 0u || equals + 1u == value.size())
                {
                    con::error("invalid map '{}'", value);
                    return std::nullopt;
                }
                options.m_map.emplace(value.substr(0, equals), value.substr(equals + 1u));
            }
            else if (option == "--root")
            {
                auto root = ParseRoot(value);
                if (!root)
                {
                    con::error("invalid root '{}'", value);
                    return std::nullopt;
                }
                options.m_roots.emplace_back(std::move(*root));
            }
            else
            {
                con::error("unknown option {}", option);
                return std::nullopt;
            }
        }

        if (options.m_source_zones.empty() || options.m_stock_zones.empty() || options.m_roots.empty() == !options.m_map || options.m_output.empty())
        {
            con::error(USAGE);
            return std::nullopt;
        }
        if (options.m_name.empty())
            options.m_name = options.m_output.stem().string();
        if (options.m_resources_dir.empty())
            options.m_resources_dir = options.m_output.parent_path() / options.m_name;
        return options;
    }

    std::unique_ptr<SearchPaths> LoadIwds(const fs::path& directory)
    {
        std::vector<fs::path> iwds;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            if (entry.path().extension() == ".iwd")
                iwds.emplace_back(entry.path());
        }
        std::ranges::sort(iwds, std::greater());

        auto searchPaths = std::make_unique<SearchPaths>();
        for (const auto& path : iwds)
        {
            auto iwd = iwd::LoadFromFile(path.string());
            if (!iwd)
            {
                con::error("could not load {}", path.string());
                return nullptr;
            }
            searchPaths->CommitSearchPath(std::move(iwd));
        }
        return searchPaths;
    }

    std::unique_ptr<Zone> LoadZone(const fs::path& directory, const std::string& name)
    {
        const auto path = directory / (name + ".ff");
        auto zone = ZoneLoading::LoadZone(path.string(), std::nullopt);
        if (!zone)
        {
            con::error("could not load {}: {}", path.string(), zone.error());
            return nullptr;
        }
        return std::move(*zone);
    }

    bool Write(const Options& options,
               const porting::SourceScope& scope,
               const porting::DestinationStock& stock,
               const IGame& sourceGame,
               const GameId destinationGame,
               const porting::iw3_iw4::FastfileRequest* request)
    {
        Zone destination(options.m_name, 0, destinationGame, GamePlatform::PC);
        SearchPaths searchPath;
        GdtLookup gdt;
        IgnoredAssetLookup ignored;
        AssetCreatorCollection creators(destination);
        AssetCreationContext context(destination, &creators, &ignored);
        IObjLoader::GetObjLoaderForGame(destinationGame)->ConfigureCreatorCollection(creators, destination, searchPath, gdt);

        if (request)
        {
            porting::AssetPorter porter(scope, context, stock);
            const auto conversion = porting::iw3_iw4::ConvertFastfile(porter, destination, *request);
            for (const auto& diagnostic : conversion.m_preflight)
                con::warn("{}: {}", porting::FailureKindName(diagnostic.m_kind), diagnostic.m_message);
            if (!conversion.m_success)
            {
                for (const auto& diagnostic : conversion.m_diagnostics)
                    con::error("{}: {}", porting::FailureKindName(diagnostic.m_kind), diagnostic.m_message);
                return false;
            }
            for (const auto& planned : conversion.m_plan.Assets())
            {
                if (planned.m_disposition == porting::PlanDisposition::ABSENT)
                    con::info("source {} \"{}\": {}", sourceGame.GetAssetTypeName(planned.m_type).value_or("asset"), planned.m_name, planned.m_detail);
            }
            for (const auto& metadata : conversion.m_source_metadata)
                con::info("kept the {} of source {} \"{}\" ({} bytes) out of the destination zone", metadata.m_kind, sourceGame.GetAssetTypeName(metadata.m_type).value_or("asset"), metadata.m_name, metadata.m_contents.size());
        }
        else
        {
            porting::AssetPorter porter(scope, context, stock);
            for (const auto& root : options.m_roots)
            {
                const auto type = sourceGame.FindAssetTypeByName(root.m_type);
                if (!type)
                {
                    con::error("unknown {} asset type '{}'", sourceGame.GetShortName(), root.m_type);
                    return false;
                }

                const auto result = root.m_destination_name ? porter.PortAs(*type, root.m_name, *root.m_destination_name) : porter.Port(*type, root.m_name);
                if (!result)
                {
                    con::error(result.error());
                    return false;
                }
            }
            porter.Complete();
        }
        creators.FinalizeZone(context);

        std::ofstream stream(options.m_output, std::ios::binary);
        if (!stream.is_open() || !ZoneWriting::WriteZone(stream, destination))
        {
            con::error("could not write {}", options.m_output.string());
            return false;
        }
        const auto& resources = context.GetZoneAssetCreationState<GeneratedResources>();
        const auto paths = resources.GetPaths();
        for (const auto& path : paths)
        {
            const auto* data = resources.Get(path);
            const auto file = options.m_resources_dir / path;
            std::error_code error;
            fs::create_directories(file.parent_path(), error);
            std::ofstream resource(file, std::ios::binary);
            if (error || !resource.is_open() || !resource.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(data->size())))
            {
                con::error("could not write {}", file.string());
                return false;
            }
        }

        con::info("Wrote {} ({} assets) and {} files to {}",
                  options.m_output.string(),
                  destination.m_pools.GetTotalAssetCount(),
                  paths.size(),
                  options.m_resources_dir.string());
        return true;
    }

    bool Port(const Options& options)
    {
        std::vector<std::unique_ptr<Zone>> sourceZones;
        for (const auto& name : options.m_source_zones)
        {
            sourceZones.emplace_back(LoadZone(options.m_source_zone_dir, name));
            if (!sourceZones.back())
                return false;
        }
        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        for (const auto& name : options.m_stock_zones)
        {
            stockZones.emplace_back(LoadZone(options.m_stock_zone_dir, name));
            if (!stockZones.back())
                return false;
            stockPointers.emplace_back(stockZones.back().get());
        }

        std::unique_ptr<SearchPaths> sourceResources;
        if (options.m_source_iwd_dir && !(sourceResources = LoadIwds(*options.m_source_iwd_dir)))
            return false;
        std::unique_ptr<SearchPaths> stockResources;
        if (options.m_stock_iwd_dir && !(stockResources = LoadIwds(*options.m_stock_iwd_dir)))
            return false;

        const auto& primary = *sourceZones.front();
        const auto destinationGame = stockZones.front()->m_game_id;
        const auto* sourceGame = IGame::GetGameById(primary.m_game_id);

        std::vector<const Zone*> dependencies;
        for (auto i = 1u; i < sourceZones.size(); i++)
            dependencies.emplace_back(sourceZones[i].get());
        const porting::SourceScope scope(primary, dependencies, sourceResources.get());

        if (options.m_iw4x)
        {
            auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockPointers));
            if (!iw4x)
            {
                con::error(iw4x.error());
                return false;
            }
            stockZones.emplace_back(std::move(*iw4x));
            stockPointers.emplace_back(stockZones.back().get());
        }

        const auto namespacePointers = stockPointers;
        for (const auto& name : options.m_reference_zones)
        {
            stockZones.emplace_back(LoadZone(options.m_stock_zone_dir, name));
            if (!stockZones.back())
                return false;
            stockPointers.emplace_back(stockZones.back().get());
        }

        std::vector<std::unique_ptr<Zone>> techniqueZones;
        std::vector<const Zone*> techniquePointers;
        for (const auto& name : options.m_technique_zones)
        {
            techniqueZones.emplace_back(LoadZone(options.m_stock_zone_dir, name));
            if (!techniqueZones.back())
                return false;
            techniquePointers.emplace_back(techniqueZones.back().get());
        }
        {
            auto admitted = porting::iw3_iw4::CreateAdmittedTechniqueZone(porting::DestinationStock(stockPointers), techniquePointers);
            if (!admitted)
            {
                con::error(admitted.error());
                return false;
            }
            stockZones.emplace_back(std::move(*admitted));
            stockPointers.emplace_back(stockZones.back().get());
        }

        std::vector<std::unique_ptr<Zone>> lenderZones;
        std::vector<const Zone*> lenderPointers;
        std::vector<porting::BorrowRequest> borrows;
        for (const auto& value : options.m_borrows)
        {
            const auto colon = value.find(':');
            const auto at = value.rfind('@');
            if (colon == std::string::npos || at == std::string::npos || at < colon)
            {
                con::error("--borrow takes <type>:<name>@<zone>, not '{}'", value);
                return false;
            }
            const auto* game = IGame::GetGameById(destinationGame);
            const auto type = game->FindAssetTypeByName(value.substr(0u, colon));
            if (!type)
            {
                con::error("unknown {} asset type '{}'", game->GetShortName(), value.substr(0u, colon));
                return false;
            }
            const auto zoneName = value.substr(at + 1u);
            borrows.emplace_back(porting::BorrowRequest{*type, value.substr(colon + 1u, at - colon - 1u), zoneName});
            if (std::ranges::none_of(lenderPointers,
                                     [&zoneName](const Zone* zone)
                                     {
                                         return zone->m_name == zoneName;
                                     }))
            {
                lenderZones.emplace_back(LoadZone(options.m_stock_zone_dir, zoneName));
                if (!lenderZones.back())
                    return false;
                lenderPointers.emplace_back(lenderZones.back().get());
            }
        }
        if (!borrows.empty())
        {
            std::vector<asset_type_t> stockOnly;
            for (const auto* name : {"techniqueset", "pixelshader", "vertexshader", "vertexdecl"})
            {
                if (const auto type = IGame::GetGameById(destinationGame)->FindAssetTypeByName(name))
                    stockOnly.emplace_back(*type);
            }
            auto borrowed = porting::CreateBorrowedZone(porting::DestinationStock(stockPointers), lenderPointers, borrows, stockOnly);
            if (!borrowed)
            {
                con::error(borrowed.error());
                return false;
            }
            stockZones.emplace_back(std::move(*borrowed));
            stockPointers.emplace_back(stockZones.back().get());
        }

        porting::DestinationStock stock(stockPointers, stockResources.get(), namespacePointers);
        if (options.m_iw4x)
            stock = stock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

        if (!options.m_map)
            return Write(options, scope, stock, *sourceGame, destinationGame, nullptr);

        porting::iw3_iw4::FastfileRequest request;
        request.m_source_map = options.m_map->first;
        request.m_destination_map = options.m_map->second;
        return Write(options, scope, stock, *sourceGame, destinationGame, &request);
    }
} // namespace

int main(const int argc, const char** argv)
{
    con::init();

    const auto options = ParseOptions(argc, argv);
    if (!options)
        return argc > 1 && std::string(argv[1]) == "--help" ? 0 : 1;

    return Port(*options) ? 0 : 1;
}
