#include "ScriptConverterIW3ToIW4.h"

#include "Game/IW3IW4/Destructibles.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/ScriptCompatibility.h"
#include "Game/IW3IW4/ScriptReferences.h"
#include "Game/IW3IW4/ScriptTranslation.h"
#include "Game/IW3IW4/VisionTransfer.h"
#include "Game/IW3IW4/WorldModelTransfer.h"

#include <algorithm>
#include <format>
#include <map>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr auto MAX_REPORTED_ISSUES = 8u;
        constexpr std::string_view UNSET_VISION = "r_glow \"0\"\nr_filmEnable \"0\"\n";

        std::string Normalized(std::string path)
        {
            for (auto& c : path)
            {
                if (c == '\\')
                    c = '/';
                else if (c >= 'A' && c <= 'Z')
                    c = static_cast<char>(c - 'A' + 'a');
            }
            return path;
        }

        std::string MapNameOf(const std::string& scriptPath)
        {
            const auto slash = scriptPath.rfind('/');
            auto name = slash == std::string::npos ? scriptPath : scriptPath.substr(slash + 1u);
            if (name.ends_with(".gsc"))
                name.resize(name.size() - 4u);
            return name;
        }

        std::expected<std::string, std::string> PortEffectReference(const std::string& name,
                                                                    const PublicWorldNames& publicNames,
                                                                    ConversionContext& conversion,
                                                                    GenericAssetRegistration& registration)
        {
            if (publicNames.NamedByEntities(name))
                return conversion.PortNamedDependency<IW3::AssetFx, IW4::AssetFx>(name, registration);
            return conversion.PortPrivateNamedDependency<IW3::AssetFx, IW4::AssetFx>(name, registration);
        }

        std::expected<std::string, std::string> PortSoundReference(const std::string& name,
                                                                   const PublicWorldNames& publicNames,
                                                                   ConversionContext& conversion,
                                                                   GenericAssetRegistration& registration)
        {
            if (publicNames.NamedByEntities(name))
                return conversion.PortNamedDependency<IW3::AssetSound, IW4::AssetSound>(name, registration);
            return conversion.PortPrivateNamedDependency<IW3::AssetSound, IW4::AssetSound>(name, registration);
        }

        std::expected<std::string, std::string> PortReference(const ScriptAssetKind kind,
                                                              const std::string& name,
                                                              const PublicWorldNames& publicNames,
                                                              ConversionContext& conversion,
                                                              GenericAssetRegistration& registration)
        {
            switch (kind)
            {
            case ScriptAssetKind::XMODEL:
                if (!publicNames.HasEntities())
                    return conversion.PortIsolatedNamedDependency<IW3::AssetXModel, IW4::AssetXModel>(name, WorldModelIsolation(), registration);
                return conversion.PortNamedDependency<IW3::AssetXModel, IW4::AssetXModel>(name, registration);
            case ScriptAssetKind::FX:
                return PortEffectReference(name, publicNames, conversion, registration);
            case ScriptAssetKind::WEAPON:
                return conversion.PortNamedDependency<IW3::AssetWeapon, IW4::AssetWeapon>(name, registration);
            case ScriptAssetKind::SOUND:
                return PortSoundReference(name, publicNames, conversion, registration);
            case ScriptAssetKind::MATERIAL:
                return conversion.PortNamedDependency<IW3::AssetMaterial, IW4::AssetMaterial>(name, registration);
            default:
                return std::unexpected(std::format("the converter has no conversion for {} references", ScriptAssetKindName(kind)));
            }
        }

        std::expected<std::string, std::string> PortDestructibleReference(const ScriptAssetKind kind,
                                                                          const std::string& name,
                                                                          const PublicWorldNames& publicNames,
                                                                          ConversionContext& conversion,
                                                                          GenericAssetRegistration& registration)
        {
            switch (kind)
            {
            case ScriptAssetKind::XMODEL:
                return PortWorldModelNamed(conversion, name, publicNames, registration);
            case ScriptAssetKind::FX:
                return PortEffectReference(name, publicNames, conversion, registration);
            case ScriptAssetKind::SOUND:
                return PortSoundReference(name, publicNames, conversion, registration);
            default:
                return std::unexpected(std::format("the converter has no conversion for {} references", ScriptAssetKindName(kind)));
            }
        }

        IW4::RawFile* MakeRawFile(ConversionContext& conversion, const std::string& name, const std::string& text)
        {
            auto& memory = conversion.GetMemory();
            auto* file = memory.Alloc<IW4::RawFile>();
            file->name = memory.Dup(name.c_str());
            file->compressedLen = 0;
            file->len = static_cast<int>(text.size());
            file->data.buffer = memory.Dup(text.c_str());
            return file;
        }

        std::string DescribeIssues(const std::vector<ScriptIssue>& issues)
        {
            std::string description;
            auto reported = 0u;
            for (const auto& issue : issues)
            {
                if (reported == MAX_REPORTED_ISSUES)
                {
                    description += std::format("; and {} more", issues.size() - reported);
                    break;
                }
                if (reported++ > 0u)
                    description += "; ";
                description += DescribeScriptIssue(issue);
                if (issue.m_developer)
                    description += " (developer code)";
                else if (!issue.m_multiplayer)
                    description += " (code the multiplayer path doesn't reach)";
            }
            return description;
        }

        std::optional<std::pair<std::string, std::string>> SoldierTypes(ConversionContext& conversion, const std::string& map)
        {
            const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_STRINGTABLE, "mp/mapsTable.csv");
            if (!asset || asset->IsReference())
                return std::nullopt;
            const auto& table = *static_cast<const IW3::StringTable*>(asset->m_ptr);
            std::pair<std::string, std::string> types("desert", "desert");
            if (table.columnCount < 3 || !table.values)
                return types;
            for (auto row = 0; row < table.rowCount; row++)
            {
                const auto* values = &table.values[row * table.columnCount];
                if (!values[0] || Normalized(values[0]) != map)
                    continue;
                if (values[1] && *values[1])
                    types.first = Normalized(values[1]);
                if (values[2] && *values[2])
                    types.second = Normalized(values[2]);
                break;
            }
            return types;
        }

        std::string
            DestinationScriptPath(const ConversionContext& conversion, const std::string& path, const std::string& sourceMap, const std::string& destinationMap)
        {
            const auto slash = path.rfind('/');
            const auto directory = path.substr(0u, slash + 1u);
            const auto stem = MapNameOf(path);
            if (stem.starts_with(sourceMap))
                return conversion.MapOwnedDestinationName(path);
            return std::format("{}{}{}{}.gsc", directory, destinationMap, stem.starts_with('_') ? "" : "_", stem);
        }

        std::optional<std::string>
            AddScriptCompatibility(ConversionContext& conversion, const ScriptCompatibility& compatibility, const std::string& destinationMap)
        {
            if (compatibility.Empty())
                return std::nullopt;

            const auto recordName = ScriptCompatibilityRecordName(destinationMap);
            if (conversion.ReadDestinationStockResource(recordName))
                return std::format(R"(its compatibility record would be named "{}", which the destination's file system holds)", recordName);
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, recordName))
                return std::format("its compatibility record can't be created: {}", *error);
            AssetRegistration<IW4::AssetRawFile> output(recordName, MakeRawFile(conversion, recordName, WriteScriptCompatibility(compatibility)));
            if (auto added = conversion.AddOutput(recordName, std::move(output)); !added)
                return std::format("its compatibility record could not be added: {}", added.error());
            return std::nullopt;
        }

        std::optional<std::string> AddVision(ConversionContext& conversion, const std::optional<std::string>& sourceVision, const std::string& destinationMap)
        {
            const auto destinationPath = std::format("vision/{}.vision", destinationMap);
            std::string text(UNSET_VISION);
            if (sourceVision)
            {
                const auto sourcePath = std::format("vision/{}.vision", *sourceVision);
                const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_RAWFILE, sourcePath);
                if (!asset || asset->IsReference())
                    return std::format(R"(it names the vision "{}", which no source zone holds)", sourcePath);
                const auto& raw = *static_cast<const IW3::RawFile*>(asset->m_ptr);
                auto translated =
                    TranslateIw3Vision(std::string_view(raw.buffer ? raw.buffer : "", raw.buffer && raw.len > 0 ? static_cast<std::size_t>(raw.len) : 0u));
                if (!translated)
                    return std::format(R"(its vision "{}" can't be converted: {})", sourcePath, translated.error());
                text = std::move(*translated);
            }
            if (conversion.ReadDestinationStockResource(destinationPath))
                return std::format(R"(its vision would be named "{}", which the destination's file system holds)", destinationPath);
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, destinationPath))
                return std::format(R"(its vision "{}" can't be created: {})", destinationPath, *error);
            AssetRegistration<IW4::AssetRawFile> output(destinationPath, MakeRawFile(conversion, destinationPath, text));
            if (auto added = conversion.AddOutput(destinationPath, std::move(output)); !added)
                return std::format(R"(its vision "{}" could not be added: {})", destinationPath, added.error());
            return std::nullopt;
        }
    } // namespace

    bool ScriptConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::expected<XAssetInfo<IW4::RawFile>*, std::string> ScriptConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::RawFile>& sourceAsset,
                                                                                                ConversionContext& conversion) const
    {
        const auto rootPath = Normalized(sourceAsset.m_name);
        if (!rootPath.ends_with(".gsc"))
            return std::unexpected("only GSC scripts convert; its contents have no established IW4 meaning");

        const auto sourceMap = MapNameOf(rootPath);
        const auto destinationMap = MapNameOf(Normalized(conversion.GetDestinationName()));
        const auto levelScript = rootPath.starts_with("maps/mp/");
        const auto* rootZone = sourceAsset.m_zone;

        ScriptTranslationInput input;
        input.m_root_path = rootPath;
        input.m_source_map = sourceMap;
        input.m_soldier_types = SoldierTypes(conversion, sourceMap);
        input.m_lookup = [&conversion, &sourceAsset, &rootPath, rootZone](const std::string& path) -> std::optional<ScriptSource>
        {
            const auto* asset = path == rootPath ? &sourceAsset : conversion.SourceLookup()(IW3::ASSET_TYPE_RAWFILE, path);
            if (!asset || asset->IsReference())
                return std::nullopt;
            const auto& raw = *static_cast<const IW3::RawFile*>(asset->m_ptr);
            if (!raw.buffer || raw.len < 0)
                return std::nullopt;
            return ScriptSource{std::string(raw.buffer, static_cast<std::size_t>(raw.len)), asset->m_zone == rootZone};
        };
        input.m_destination = [&conversion](const std::string& path) -> std::optional<ScriptSource>
        {
            if (const auto file = conversion.ReadDestinationStockResource(path))
                return ScriptSource{std::string(file->begin(), file->end()), false};
            for (const auto* asset : conversion.FindDestinationStock(IW4::ASSET_TYPE_RAWFILE, path))
            {
                if (asset->IsReference())
                    continue;
                if (auto text = Iw4RawFileText(*static_cast<const IW4::RawFile*>(asset->m_ptr)))
                    return ScriptSource{std::move(*text), false};
            }
            return std::nullopt;
        };

        std::vector<MapEntity> entities;
        if (const auto* mapEnts = FindSourceMapEnts(conversion, std::format("maps/mp/{}.d3dbsp", sourceMap)); mapEnts && mapEnts->entityString)
        {
            auto parsed = ParseEntityString(std::string_view(mapEnts->entityString, mapEnts->numEntityChars > 0 ? mapEnts->numEntityChars - 1 : 0));
            if (!parsed)
                return std::unexpected(std::format("the entities of its map can't be read: {}", parsed.error()));
            entities = std::move(*parsed);
            input.m_entities = &entities;
        }

        auto plan = PlanScriptTranslation(input);
        if (!plan.m_issues.empty())
            return std::unexpected(std::format("its scripts can't be translated: {}", DescribeIssues(plan.m_issues)));

        std::map<std::string, std::string> destinationPaths;
        for (const auto& unit : plan.m_units)
        {
            const auto destinationPath = unit.m_path == rootPath ? conversion.GetDestinationName()
                                         : levelScript           ? DestinationScriptPath(conversion, unit.m_path, sourceMap, destinationMap)
                                                                 : unit.m_path;
            destinationPaths.emplace(unit.m_path, destinationPath);
            if (conversion.ReadDestinationStockResource(Normalized(destinationPath)))
            {
                return std::unexpected(std::format(
                    R"(the port of the script "{}" would be named "{}", which the destination's file system holds and IW4x reads ahead of a fastfile)",
                    unit.m_path,
                    destinationPath));
            }
            if (unit.m_path == rootPath)
                continue;
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, destinationPath))
                return std::unexpected(std::format(R"(it reaches the script "{}", whose port can't be created: {})", unit.m_path, *error));
        }

        if (plan.m_iw3_character_sets)
        {
            if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_IW3_CHARACTER_SETS, IW4::ASSET_TYPE_RAWFILE))
                return std::unexpected(std::move(*error));
        }

        std::string destructibleTypesPath;
        if (plan.m_iw3_destructibles)
        {
            if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_IW3_DESTRUCTIBLES, IW4::ASSET_TYPE_RAWFILE))
                return std::unexpected(std::move(*error));
            destructibleTypesPath = DestinationScriptPath(conversion, std::string(IW3_DESTRUCTIBLE_TYPES), sourceMap, destinationMap);
            if (conversion.ReadDestinationStockResource(Normalized(destructibleTypesPath)))
            {
                return std::unexpected(
                    std::format(R"(its destructible types would be named "{}", which the destination's file system holds and IW4x reads ahead of a fastfile)",
                                destructibleTypesPath));
            }
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, destructibleTypesPath))
                return std::unexpected(std::format(R"(its destructible types "{}" can't be created: {})", destructibleTypesPath, *error));
        }

        if (plan.m_naked_visions.size() > 1u)
        {
            return std::unexpected(std::format(
                R"(its scripts set the naked vision to both "{}" and "{}", and IW4's _load resets it to the map's own vision, which can hold only one)",
                plan.m_naked_visions[0],
                plan.m_naked_visions[1]));
        }
        const auto nakedVision = plan.m_naked_visions.empty() ? std::nullopt : std::optional(plan.m_naked_visions.front());

        const PublicWorldNames publicNames(FindSourceMapEnts(conversion, std::format("maps/mp/{}.d3dbsp", sourceMap)), conversion.SourceZones());
        AssetRegistration<IW4::AssetRawFile> registration(conversion.GetDestinationName());
        std::map<std::pair<ScriptAssetKind, std::string>, std::string> ported;
        for (const auto& unit : plan.m_units)
        {
            for (const auto& reference : unit.m_analysis.m_references)
            {
                if (!reference.m_name)
                    continue;
                const auto key = std::make_pair(reference.m_kind, *reference.m_name);
                if (ported.contains(key))
                    continue;
                if (reference.m_kind == ScriptAssetKind::VISION)
                {
                    if (*reference.m_name != nakedVision.value_or(sourceMap))
                    {
                        return std::unexpected(std::format(
                            R"(the script "{}" names the vision "{}" on line {}, which is not the vision its map's level script sets, the only one the converter carries)",
                            unit.m_path,
                            *reference.m_name,
                            reference.m_line));
                    }
                    ported.emplace(key, destinationMap);
                    continue;
                }
                auto name = PortReference(reference.m_kind, *reference.m_name, publicNames, conversion, registration);
                if (!name)
                {
                    return std::unexpected(std::format(R"(the script "{}" names the {} "{}" on line {}, which could not be ported: {})",
                                                       unit.m_path,
                                                       ScriptAssetKindName(reference.m_kind),
                                                       *reference.m_name,
                                                       reference.m_line,
                                                       name.error()));
                }
                ported.emplace(key, std::move(*name));
            }
        }

        std::map<std::pair<ScriptAssetKind, std::string>, std::string> destructiblePorted;
        for (const auto& reference : DestructibleReferences(plan.m_destructible_types))
        {
            const auto key = std::make_pair(reference.m_kind, reference.m_name);
            if (destructiblePorted.contains(key))
                continue;
            auto name = PortDestructibleReference(reference.m_kind, reference.m_name, publicNames, conversion, registration);
            if (!name)
            {
                return std::unexpected(std::format(R"(its destructible type "{}" names the {} "{}" on line {} of {}, which could not be ported: {})",
                                                   reference.m_type,
                                                   ScriptAssetKindName(reference.m_kind),
                                                   reference.m_name,
                                                   reference.m_line,
                                                   IW3_DESTRUCTIBLE_TYPES,
                                                   name.error()));
            }
            destructiblePorted.emplace(key, std::move(*name));
        }

        if (levelScript)
        {
            if (auto error = AddVision(conversion, nakedVision, destinationMap))
                return std::unexpected(*error);
        }
        if (auto error =
                AddScriptCompatibility(conversion,
                                       ScriptCompatibility{.m_iw3_character_sets = plan.m_iw3_character_sets, .m_iw3_destructibles = plan.m_iw3_destructibles},
                                       destinationMap))
            return std::unexpected(*error);

        const ScriptAssetRename assets = [&ported](const ScriptAssetKind kind, const std::string& name) -> std::optional<std::string>
        {
            const auto found = ported.find(std::make_pair(kind, name));
            return found == ported.end() ? std::nullopt : std::optional(found->second);
        };
        const ScriptPathRename paths = [&destinationPaths](const std::string& path) -> std::optional<std::string>
        {
            const auto found = destinationPaths.find(path);
            return found == destinationPaths.end() ? std::nullopt : std::optional(Normalized(found->second));
        };

        if (plan.m_iw3_destructibles)
        {
            const auto text = WriteDestructibleTypes(plan.m_destructible_types,
                                                     [&destructiblePorted](const ScriptAssetKind kind, const std::string& name)
                                                     {
                                                         return destructiblePorted.at(std::make_pair(kind, name));
                                                     });
            AssetRegistration<IW4::AssetRawFile> output(destructibleTypesPath, MakeRawFile(conversion, destructibleTypesPath, text));
            if (auto added = conversion.AddOutput(destructibleTypesPath, std::move(output)); !added)
                return std::unexpected(std::format(R"(its destructible types "{}" could not be added: {})", destructibleTypesPath, added.error()));

            const auto unit = std::ranges::find(plan.m_units, plan.m_destructible_unit, &ScriptUnit::m_path);
            unit->m_edits.emplace_back(
                plan.m_destructible_init_offset, 0u, std::format("\n\t{}", DestructibleInitStatement(Normalized(destructibleTypesPath))));
        }

        for (auto& unit : plan.m_units)
        {
            auto text = RewriteScript(unit.m_text, unit.m_analysis, assets, paths, std::move(unit.m_edits));
            if (!text)
                return std::unexpected(std::format(R"(the script "{}" can't be rewritten: {})", unit.m_path, text.error()));
            const auto& destinationPath = destinationPaths.at(unit.m_path);
            auto* file = MakeRawFile(conversion, destinationPath, *text);
            if (unit.m_path != rootPath)
            {
                AssetRegistration<IW4::AssetRawFile> output(destinationPath, file);
                if (auto added = conversion.AddOutput(destinationPath, std::move(output)); !added)
                    return std::unexpected(std::format(R"(the port of the script "{}" could not be added: {})", unit.m_path, added.error()));
                continue;
            }
            registration.SetAsset(file);
        }

        auto* root = conversion.GetCreationContext().AddAsset(std::move(registration));
        if (!root)
            return std::unexpected("its port could not be added");
        return root;
    }
} // namespace porting::iw3_to_iw4
