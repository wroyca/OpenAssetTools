#include "ScriptConverterIW3ToIW4.h"

#include "Game/IW3IW4/Destructibles.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/GlobalEffects.h"
#include "Game/IW3IW4/OldSchoolPickups.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/ScriptCompatibility.h"
#include "Game/IW3IW4/ScriptReferences.h"
#include "Game/IW3IW4/ScriptTranslation.h"
#include "Game/IW3IW4/VisionTransfer.h"
#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/WorldModelTransfer.h"
#include "Game/IW3IW4/ZoneMarker.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <optional>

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

        std::optional<std::pair<asset_type_t, asset_type_t>> ReferenceTypes(const ScriptAssetKind kind)
        {
            switch (kind)
            {
            case ScriptAssetKind::XMODEL:
                return std::make_pair(IW3::ASSET_TYPE_XMODEL, IW4::ASSET_TYPE_XMODEL);
            case ScriptAssetKind::FX:
                return std::make_pair(IW3::ASSET_TYPE_FX, IW4::ASSET_TYPE_FX);
            case ScriptAssetKind::WEAPON:
                return std::make_pair(IW3::ASSET_TYPE_WEAPON, IW4::ASSET_TYPE_WEAPON);
            case ScriptAssetKind::SOUND:
                return std::make_pair(IW3::ASSET_TYPE_SOUND, IW4::ASSET_TYPE_SOUND);
            case ScriptAssetKind::MATERIAL:
                return std::make_pair(IW3::ASSET_TYPE_MATERIAL, IW4::ASSET_TYPE_MATERIAL);
            default:
                return std::nullopt;
            }
        }

        constexpr auto ABSENT_EFFECT_BEHAVIOR =
            "IW3's loadfx only stores the name (0x4CE8C0) and its client registers it with the asset lookup (0x43BAB0), which answers a missing effect "
            "with a copy of the default effect misc/missing_fx; IW4 has the same default, so the name is kept and no effect is converted";

        enum class AbsentEffect : std::uint8_t
        {
            PRESENT,
            ABSENT,
            BORROWED,
        };

        using StockFind = std::function<std::vector<const XAssetInfoGeneric*>(asset_type_t, const std::string&)>;

        AbsentEffect ClassifyAbsentEffect(const ScriptAssetKind kind, const std::string& name, const AssetLookup& sourceLookup, const StockFind& destinationStock)
        {
            if (kind != ScriptAssetKind::FX || sourceLookup(IW3::ASSET_TYPE_FX, name))
                return AbsentEffect::PRESENT;
            return destinationStock(IW4::ASSET_TYPE_FX, name).empty() ? AbsentEffect::ABSENT : AbsentEffect::BORROWED;
        }

        std::string BorrowedEffectBehavior(const XAssetInfoGeneric& stockEffect)
        {
            return std::format(R"(no zone of the source scope contains it, and the destination stock's zone "{}" holds an IW4 effect of that name, which the conversion borrows)",
                               stockEffect.m_zone ? stockEffect.m_zone->m_name : "");
        }

        std::optional<std::expected<std::string, std::string>>
            ResolveAbsentEffect(const ScriptAssetKind kind, const std::string& name, ConversionContext& conversion, GenericAssetRegistration& registration)
        {
            const auto absent = ClassifyAbsentEffect(kind,
                                                     name,
                                                     conversion.SourceLookup(),
                                                     [&conversion](const asset_type_t type, const std::string& assetName)
                                                     {
                                                         return conversion.FindDestinationStock(type, assetName);
                                                     });
            if (absent == AbsentEffect::PRESENT)
                return std::nullopt;
            if (absent == AbsentEffect::ABSENT)
                return name;
            const auto use = conversion.FindDestinationNamespace(IW4::ASSET_TYPE_FX, name).empty() ? StockUse::COPY : StockUse::REFER;
            auto borrowed = conversion.UseDestinationStock(
                IW4::ASSET_TYPE_FX,
                name,
                [](const XAssetInfoGeneric&, const AssetLookup&) -> std::optional<std::string>
                {
                    return std::nullopt;
                },
                registration,
                use);
            if (!borrowed)
                return std::unexpected(std::format("it is in no zone of the source scope, and borrowing the destination's effect of that name failed: {}", borrowed.error()));
            return name;
        }

        DependencyIdentity EffectOrSoundIdentity(const std::string& name, const PublicWorldNames& publicNames)
        {
            return publicNames.NamedByEntities(name) ? PublicRequired() : PrivateGraph();
        }

        DependencyIdentity ScriptReferenceIdentity(const ScriptAssetKind kind, const std::string& name, const PublicWorldNames& publicNames)
        {
            switch (kind)
            {
            case ScriptAssetKind::XMODEL:
                return publicNames.HasEntities() ? PublicRequired() : Isolated(ModelNaming());
            case ScriptAssetKind::FX:
            case ScriptAssetKind::SOUND:
                return EffectOrSoundIdentity(name, publicNames);
            default:
                return PublicRequired();
            }
        }

        std::optional<DependencyIdentity> DestructibleReferenceIdentity(const ScriptAssetKind kind, const std::string& name, const PublicWorldNames& publicNames)
        {
            switch (kind)
            {
            case ScriptAssetKind::XMODEL:
                return WorldModelIdentity(name, publicNames);
            case ScriptAssetKind::FX:
            case ScriptAssetKind::SOUND:
                return EffectOrSoundIdentity(name, publicNames);
            default:
                return std::nullopt;
            }
        }

        std::expected<std::string, std::string> PortReference(const ScriptAssetKind kind,
                                                              const std::string& name,
                                                              const PublicWorldNames& publicNames,
                                                              ConversionContext& conversion,
                                                              GenericAssetRegistration& registration)
        {
            const auto types = ReferenceTypes(kind);
            if (!types)
                return std::unexpected(std::format("the converter has no conversion for {} references", ScriptAssetKindName(kind)));
            return PortNamedWithIdentity(conversion, ScriptReferenceIdentity(kind, name, publicNames), types->first, types->second, name, registration);
        }

        std::expected<std::string, std::string> PortDestructibleReference(const ScriptAssetKind kind,
                                                                          const std::string& name,
                                                                          const PublicWorldNames& publicNames,
                                                                          ConversionContext& conversion,
                                                                          GenericAssetRegistration& registration)
        {
            const auto types = ReferenceTypes(kind);
            const auto identity = DestructibleReferenceIdentity(kind, name, publicNames);
            if (!types || !identity)
                return std::unexpected(std::format("the converter has no conversion for {} references", ScriptAssetKindName(kind)));
            return PortNamedWithIdentity(conversion, *identity, types->first, types->second, name, registration);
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

        std::optional<std::pair<std::string, std::string>> SoldierTypes(const AssetLookup& sourceLookup, const std::string& map)
        {
            const auto* asset = sourceLookup(IW3::ASSET_TYPE_STRINGTABLE, "mp/mapsTable.csv");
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
                conversion.RecordSourceUse(*asset, destinationPath);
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

    namespace
    {
        using StockResourceReader = std::function<std::optional<std::vector<std::uint8_t>>(const std::string& path)>;
        using StockRawFileFinder = std::function<std::vector<const XAssetInfoGeneric*>(const std::string& path)>;

        std::expected<ScriptTranslationInput, std::string> TranslationInput(const XAssetInfoGeneric& root,
                                                                            const AssetLookup& sourceLookup,
                                                                            const StockResourceReader& readStockResource,
                                                                            const StockRawFileFinder& findStockRawFile,
                                                                            std::vector<MapEntity>& entities)
        {
            const auto rootPath = Normalized(root.m_name);
            const auto sourceMap = MapNameOf(rootPath);
            const auto* rootZone = root.m_zone;

            ScriptTranslationInput input;
            input.m_root_path = rootPath;
            input.m_source_map = sourceMap;
            input.m_soldier_types = SoldierTypes(sourceLookup, sourceMap);
            input.m_lookup = [sourceLookup, &root, rootPath, rootZone](const std::string& path) -> std::optional<ScriptSource>
            {
                const auto* asset = path == rootPath ? &root : sourceLookup(IW3::ASSET_TYPE_RAWFILE, path);
                if (!asset || asset->IsReference())
                    return std::nullopt;
                const auto& raw = *static_cast<const IW3::RawFile*>(asset->m_ptr);
                if (!raw.buffer || raw.len < 0)
                    return std::nullopt;
                return ScriptSource{std::string(raw.buffer, static_cast<std::size_t>(raw.len)), asset->m_zone == rootZone};
            };
            input.m_destination = [readStockResource, findStockRawFile](const std::string& path) -> std::optional<ScriptSource>
            {
                if (const auto file = readStockResource(path))
                    return ScriptSource{std::string(file->begin(), file->end()), false};
                for (const auto* asset : findStockRawFile(path))
                {
                    if (asset->IsReference())
                        continue;
                    if (auto text = Iw4RawFileText(*static_cast<const IW4::RawFile*>(asset->m_ptr)))
                        return ScriptSource{std::move(*text), false};
                }
                return std::nullopt;
            };

            const auto* mapEntsAsset = sourceLookup(IW3::ASSET_TYPE_MAP_ENTS, std::format("maps/mp/{}.d3dbsp", sourceMap));
            const auto* mapEnts = mapEntsAsset && !mapEntsAsset->IsReference() ? static_cast<const IW3::MapEnts*>(mapEntsAsset->m_ptr) : nullptr;
            if (mapEnts && mapEnts->entityString)
            {
                auto parsed = ParseEntityString(std::string_view(mapEnts->entityString, mapEnts->numEntityChars > 0 ? mapEnts->numEntityChars - 1 : 0));
                if (!parsed)
                    return std::unexpected(std::format("the entities of its map can't be read: {}", parsed.error()));
                entities = std::move(*parsed);
                input.m_entities = &entities;
            }
            return input;
        }

        std::optional<asset_type_t> ReferenceType(const ScriptAssetKind kind)
        {
            switch (kind)
            {
            case ScriptAssetKind::XMODEL:
                return IW3::ASSET_TYPE_XMODEL;
            case ScriptAssetKind::FX:
                return IW3::ASSET_TYPE_FX;
            case ScriptAssetKind::WEAPON:
                return IW3::ASSET_TYPE_WEAPON;
            case ScriptAssetKind::SOUND:
                return IW3::ASSET_TYPE_SOUND;
            case ScriptAssetKind::MATERIAL:
                return IW3::ASSET_TYPE_MATERIAL;
            default:
                return std::nullopt;
            }
        }
    } // namespace

    std::vector<NamedReference>
        PlannedScriptReferences(const XAssetInfoGeneric& levelScript, const SourceScope& sourceScope, const DestinationStock& destinationStock)
    {
        std::vector<NamedReference> references;
        std::vector<MapEntity> entities;
        const AssetLookup sourceLookup = [&sourceScope](const asset_type_t type, const std::string& name)
        {
            return sourceScope.Resolve(type, name);
        };
        const auto input = TranslationInput(
            levelScript,
            sourceLookup,
            [&destinationStock](const std::string& path)
            {
                return destinationStock.ReadResource(path);
            },
            [&destinationStock](const std::string& path)
            {
                return destinationStock.FindAll(IW4::ASSET_TYPE_RAWFILE, path);
            },
            entities);
        if (!input)
            return references;

        const auto plan = PlanScriptTranslation(*input);
        const PublicWorldNames publicNames(FindSourceMapEnts(sourceScope, std::format("maps/mp/{}.d3dbsp", MapNameOf(Normalized(levelScript.m_name)))),
                                           sourceScope.GetZones());
        const auto absentBehavior = [&sourceLookup, &destinationStock](const ScriptAssetKind kind, const std::string& name) -> std::optional<std::string>
        {
            const auto stock = [&destinationStock](const asset_type_t type, const std::string& assetName)
            {
                return destinationStock.FindAll(type, assetName);
            };
            switch (ClassifyAbsentEffect(kind, name, sourceLookup, stock))
            {
            case AbsentEffect::ABSENT:
                return std::string(ABSENT_EFFECT_BEHAVIOR);
            case AbsentEffect::BORROWED:
                return BorrowedEffectBehavior(*stock(IW4::ASSET_TYPE_FX, name).front());
            default:
                return std::nullopt;
            }
        };
        const auto add = [&references](const ScriptAssetKind kind,
                                       const std::string& name,
                                       const std::optional<DependencyIdentity>& identity,
                                       const std::optional<std::string>& absent)
        {
            const auto type = ReferenceType(kind);
            if (!type || !identity)
                return;
            auto reference = std::ranges::find_if(references,
                                                  [&type, &name](const NamedReference& known)
                                                  {
                                                      return known.m_type == *type && known.m_name == name;
                                                  });
            if (reference == references.end())
                reference = references.insert(references.end(), NamedReference{*type, name, {}, absent});
            else if (!absent)
                reference->m_absent_behavior.reset();
            reference->m_identities.emplace_back(*identity);
        };
        for (const auto& unit : plan.m_units)
        {
            for (const auto& reference : unit.m_analysis.m_references)
            {
                if (reference.m_name)
                    add(reference.m_kind,
                        *reference.m_name,
                        ScriptReferenceIdentity(reference.m_kind, *reference.m_name, publicNames),
                        absentBehavior(reference.m_kind, *reference.m_name));
            }
        }
        for (const auto& reference : DestructibleReferences(plan.m_destructible_types))
            add(reference.m_kind, reference.m_name, DestructibleReferenceIdentity(reference.m_kind, reference.m_name, publicNames), std::nullopt);
        for (const auto& reference : GlobalEffectReferences(plan.m_global_effects))
            add(reference.m_kind,
                reference.m_name,
                DestructibleReferenceIdentity(reference.m_kind, reference.m_name, publicNames),
                absentBehavior(reference.m_kind, reference.m_name));
        return references;
    }

    bool ScriptConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::expected<XAssetInfo<IW4::RawFile>*, std::string> ScriptConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::RawFile>& sourceAsset,
                                                                                                ConversionContext& conversion) const
    {
        const auto rootPath = Normalized(sourceAsset.m_name);
        if (sourceAsset.m_zone && rootPath == Normalized(sourceAsset.m_zone->m_name))
        {
            const auto* buffer = sourceAsset.Asset()->buffer;
            const auto payload =
                ReadZoneMarkerPayload(buffer ? std::string_view(buffer, static_cast<std::size_t>(std::max(sourceAsset.Asset()->len, 0))) : std::string_view());
            if (!payload)
                return std::unexpected(std::format("it is named after its zone, its marker, and {}", payload.error()));
            const auto& destinationZone = conversion.GetDestinationZone().m_name;
            if (Normalized(conversion.GetDestinationName()) != Normalized(destinationZone))
                return std::unexpected(std::format(R"(it is its zone's marker, and its port "{}" would not name the destination zone "{}")",
                                                   conversion.GetDestinationName(),
                                                   destinationZone));
            AssetRegistration<IW4::AssetRawFile> marker(conversion.GetDestinationName(), MakeRawFile(conversion, conversion.GetDestinationName(), {}));
            auto* added = conversion.GetCreationContext().AddAsset(std::move(marker));
            if (!added)
                return std::unexpected("its port could not be added");
            return added;
        }
        if (!rootPath.ends_with(".gsc"))
            return std::unexpected("only GSC scripts convert; its contents have no established IW4 meaning");

        const auto sourceMap = MapNameOf(rootPath);
        const auto destinationMap = MapNameOf(Normalized(conversion.GetDestinationName()));
        const auto levelScript = rootPath.starts_with("maps/mp/");

        std::vector<MapEntity> entities;
        auto input = TranslationInput(
            sourceAsset,
            conversion.SourceLookup(),
            [&conversion](const std::string& path)
            {
                return conversion.ReadDestinationStockResource(path);
            },
            [&conversion](const std::string& path)
            {
                return conversion.FindDestinationStock(IW4::ASSET_TYPE_RAWFILE, path);
            },
            entities);
        if (!input)
            return std::unexpected(std::move(input).error());

        auto plan = PlanScriptTranslation(*input);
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

        if (plan.m_iw3_oldschool_pickups)
        {
            if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_IW3_OLDSCHOOL_PICKUPS, IW4::ASSET_TYPE_RAWFILE))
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

        std::string globalEffectsPath;
        if (plan.m_iw3_global_effects)
        {
            if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_IW3_GLOBAL_EFFECTS, IW4::ASSET_TYPE_RAWFILE))
                return std::unexpected(std::move(*error));
            globalEffectsPath = DestinationScriptPath(conversion, std::string(IW3_GLOBAL_EFFECTS_SCRIPT), sourceMap, destinationMap);
            if (conversion.ReadDestinationStockResource(Normalized(globalEffectsPath)))
            {
                return std::unexpected(
                    std::format(R"(its global effects would be named "{}", which the destination's file system holds and IW4x reads ahead of a fastfile)",
                                globalEffectsPath));
            }
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, globalEffectsPath))
                return std::unexpected(std::format(R"(its global effects "{}" can't be created: {})", globalEffectsPath, *error));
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
                if (auto kept = ResolveAbsentEffect(reference.m_kind, *reference.m_name, conversion, registration))
                {
                    if (!*kept)
                        return std::unexpected(std::format(R"(the script "{}" names the {} "{}" on line {}, which could not be ported: {})",
                                                           unit.m_path,
                                                           ScriptAssetKindName(reference.m_kind),
                                                           *reference.m_name,
                                                           reference.m_line,
                                                           kept->error()));
                    ported.emplace(key, std::move(**kept));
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

        std::map<std::pair<ScriptAssetKind, std::string>, std::string> globalEffectPorted;
        for (const auto& reference : GlobalEffectReferences(plan.m_global_effects))
        {
            const auto key = std::make_pair(reference.m_kind, reference.m_name);
            if (globalEffectPorted.contains(key))
                continue;
            if (auto kept = ResolveAbsentEffect(reference.m_kind, reference.m_name, conversion, registration))
            {
                if (!*kept)
                    return std::unexpected(std::format(R"(its global effect for the structs "{}" names the {} "{}" on line {} of {}, which could not be ported: {})",
                                                       reference.m_targetname,
                                                       ScriptAssetKindName(reference.m_kind),
                                                       reference.m_name,
                                                       reference.m_line,
                                                       IW3_GLOBAL_EFFECTS_SCRIPT,
                                                       kept->error()));
                globalEffectPorted.emplace(key, std::move(**kept));
                continue;
            }
            auto name = PortDestructibleReference(reference.m_kind, reference.m_name, publicNames, conversion, registration);
            if (!name)
            {
                return std::unexpected(std::format(R"(its global effect for the structs "{}" names the {} "{}" on line {} of {}, which could not be ported: {})",
                                                   reference.m_targetname,
                                                   ScriptAssetKindName(reference.m_kind),
                                                   reference.m_name,
                                                   reference.m_line,
                                                   IW3_GLOBAL_EFFECTS_SCRIPT,
                                                   name.error()));
            }
            globalEffectPorted.emplace(key, std::move(*name));
        }

        if (levelScript)
        {
            if (auto error = AddVision(conversion, nakedVision, destinationMap))
                return std::unexpected(*error);
        }
        if (auto error =
                AddScriptCompatibility(conversion,
                                       ScriptCompatibility{.m_iw3_character_sets = plan.m_iw3_character_sets,
                                                           .m_iw3_destructibles = plan.m_iw3_destructibles,
                                                           .m_iw3_oldschool_pickups = plan.m_iw3_oldschool_pickups,
                                                           .m_iw3_global_effects = plan.m_iw3_global_effects},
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
            if (const auto* types = conversion.SourceLookup()(IW3::ASSET_TYPE_RAWFILE, std::string(IW3_DESTRUCTIBLE_TYPES)); types && !types->IsReference())
                conversion.RecordSourceUse(*types, destructibleTypesPath);

            const auto unit = std::ranges::find(plan.m_units, plan.m_destructible_unit, &ScriptUnit::m_path);
            unit->m_edits.emplace_back(
                plan.m_destructible_init_offset, 0u, std::format("\n\t{}", DestructibleInitStatement(Normalized(destructibleTypesPath))));
        }

        if (plan.m_iw3_global_effects)
        {
            const auto text = WriteGlobalEffects(plan.m_global_effects,
                                                 plan.m_global_effect_claims,
                                                 [&globalEffectPorted](const ScriptAssetKind kind, const std::string& name)
                                                 {
                                                     return globalEffectPorted.at(std::make_pair(kind, name));
                                                 });
            AssetRegistration<IW4::AssetRawFile> output(globalEffectsPath, MakeRawFile(conversion, globalEffectsPath, text));
            if (auto added = conversion.AddOutput(globalEffectsPath, std::move(output)); !added)
                return std::unexpected(std::format(R"(its global effects "{}" could not be added: {})", globalEffectsPath, added.error()));
            if (const auto* table = conversion.SourceLookup()(IW3::ASSET_TYPE_RAWFILE, std::string(IW3_GLOBAL_EFFECTS_SCRIPT)); table && !table->IsReference())
                conversion.RecordSourceUse(*table, globalEffectsPath);

            const auto unit = std::ranges::find(plan.m_units, plan.m_global_effects_unit, &ScriptUnit::m_path);
            unit->m_edits.emplace_back(plan.m_global_effects_init_offset, 0u, std::format("{}\n\t", GlobalEffectsInitStatement(Normalized(globalEffectsPath))));
        }

        if (plan.m_iw3_oldschool_pickups)
        {
            const auto unit = std::ranges::find(plan.m_units, plan.m_oldschool_unit, &ScriptUnit::m_path);
            unit->m_edits.emplace_back(plan.m_oldschool_offset, 0u, std::format("\n\t{}", iw3_iw4::OldSchoolDeleteStatement()));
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
                if (const auto* source = conversion.SourceLookup()(IW3::ASSET_TYPE_RAWFILE, unit.m_path); source && !source->IsReference())
                    conversion.RecordSourceUse(*source, destinationPath);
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
