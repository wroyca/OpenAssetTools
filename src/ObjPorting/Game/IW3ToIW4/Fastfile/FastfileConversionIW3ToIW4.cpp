#include "FastfileConversionIW3ToIW4.h"

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/ScriptCompatibility.h"
#include "Game/IW3IW4/ScriptReferences.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW3IW4/ZoneMarker.h"
#include "Game/IW3ToIW4/Script/ScriptConverterIW3ToIW4.h"
#include "Game/IW3ToIW4/Vehicle/VehicleDefConverterIW3ToIW4.h"
#include "Game/IW3ToIW4/World/WorldConversionIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"
#include "Porting/PortingState.h"

#include <algorithm>
#include <format>
#include <set>
#include <tuple>

namespace porting::iw3_iw4
{
    namespace
    {
        enum class Rule : std::uint8_t
        {
            WORLD,
            LEVEL_SCRIPT,
            DESTINATION_RULE,
            SINGLETON,
            MARKER,
            SCRIPT_RESOURCE,
            ROOT,
            REACHED,
            REFERENCE,
            UNSUPPORTED,
        };

        struct Entry
        {
            const XAssetInfoGeneric* m_asset;
            std::string m_name;
            bool m_reference;
            Rule m_rule;
            std::string m_detail;
            const XAssetInfoGeneric* m_resolved;
        };

        std::string Normalized(const std::string& name)
        {
            auto normalized = XAssetInfoGeneric::NormalizeAssetName(name);
            if (!normalized.empty() && normalized.front() == ',')
                normalized.erase(0u, 1u);
            return normalized;
        }

        bool IsWorldType(const asset_type_t type)
        {
            switch (type)
            {
            case IW3::ASSET_TYPE_CLIPMAP:
            case IW3::ASSET_TYPE_CLIPMAP_PVS:
            case IW3::ASSET_TYPE_COMWORLD:
            case IW3::ASSET_TYPE_GAMEWORLD_SP:
            case IW3::ASSET_TYPE_GAMEWORLD_MP:
            case IW3::ASSET_TYPE_MAP_ENTS:
            case IW3::ASSET_TYPE_GFXWORLD:
                return true;
            default:
                return false;
            }
        }

        std::string LevelScript(const std::string& mapName)
        {
            return std::format("maps/mp/{}.gsc", mapName);
        }

        std::string MapOfBsp(const std::string& bspName)
        {
            constexpr std::string_view prefix = "maps/mp/";
            constexpr std::string_view suffix = ".d3dbsp";
            const auto name = Normalized(bspName);
            if (name.starts_with(prefix) && name.ends_with(suffix))
                return name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
            return {};
        }

        bool IsEngineLoadedScript(const std::string& path)
        {
            return path.starts_with("maps/mp/gametypes/") || path.starts_with("codescripts/");
        }

        std::set<std::string> ScriptFileReferences(const SourceScope& scope)
        {
            std::set<std::string> references;
            for (const auto* zone : scope.GetZones())
            {
                for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetRawFile>())
                {
                    if (asset->IsReference() || !Normalized(asset->m_name).ends_with(".gsc"))
                        continue;
                    const auto& raw = *asset->Asset();
                    if (!raw.buffer || raw.len <= 0)
                        continue;
                    const auto analysis = AnalyzeScript(std::string_view(raw.buffer, static_cast<std::size_t>(raw.len)));
                    if (!analysis)
                        continue;
                    for (const auto& file : analysis->m_files)
                        references.emplace(file.m_path);
                }
            }
            return references;
        }

        std::set<std::size_t> ReachedFromOutside(const ConversionPlan& plan)
        {
            const auto& assets = plan.Assets();
            const auto count = assets.size();
            std::vector<std::size_t> component(count, count);
            std::vector<std::size_t> index(count, count);
            std::vector<std::size_t> low(count, 0u);
            std::vector<bool> onStack(count, false);
            std::vector<std::size_t> stack;
            std::size_t next = 0u;
            std::size_t components = 0u;

            for (auto start = 0uz; start < count; start++)
            {
                if (index[start] != count)
                    continue;
                std::vector<std::pair<std::size_t, std::size_t>> work{{start, 0u}};
                index[start] = low[start] = next++;
                stack.emplace_back(start);
                onStack[start] = true;
                while (!work.empty())
                {
                    auto& [node, edge] = work.back();
                    if (edge < assets[node].m_dependencies.size())
                    {
                        const auto child = assets[node].m_dependencies[edge++].m_node;
                        if (index[child] == count)
                        {
                            index[child] = low[child] = next++;
                            stack.emplace_back(child);
                            onStack[child] = true;
                            work.emplace_back(child, 0u);
                        }
                        else if (onStack[child])
                            low[node] = std::min(low[node], index[child]);
                        continue;
                    }
                    const auto finished = node;
                    work.pop_back();
                    if (!work.empty())
                        low[work.back().first] = std::min(low[work.back().first], low[finished]);
                    if (low[finished] != index[finished])
                        continue;
                    std::size_t member;
                    do
                    {
                        member = stack.back();
                        stack.pop_back();
                        onStack[member] = false;
                        component[member] = components;
                    } while (member != finished);
                    components++;
                }
            }

            std::set<std::size_t> reached;
            for (auto node = 0uz; node < count; node++)
            {
                for (const auto& dependency : assets[node].m_dependencies)
                {
                    if (component[dependency.m_node] != component[node])
                        reached.emplace(dependency.m_node);
                }
            }
            return reached;
        }

        std::string DescribeEntry(const Entry& entry)
        {
            if (entry.m_resolved)
                return DescribeAsset(*entry.m_resolved);
            return DescribeAsset(*entry.m_asset);
        }

        class FastfileConversion
        {
        public:
            FastfileConversion(AssetPorter& porter, Zone& destination, const FastfileRequest& request)
                : m_porter(porter),
                  m_destination(destination),
                  m_request(request),
                  m_scope(porter.GetSourceScope()),
                  m_primary(m_scope.GetPrimaryZone())
            {
            }

            ConversionResult Run()
            {
                if (!SelectWorld())
                    return std::move(m_result);
                Classify();
                if (!Plan())
                {
                    Account();
                    return std::move(m_result);
                }
                Convert();
                AddGammaBlendMaterials();
                Account();
                m_result.m_capabilities = CapabilityManifest(m_porter.RuntimeRequirements(),
                                                             [this](const RuntimeRequirement& requirement)
                                                             {
                                                                 return IsWorldRequirement(requirement);
                                                             });
                if (!m_porter.IsComplete())
                    m_porter.Complete();
                Validate();
                m_result.m_success = m_destination.IsValid() && m_result.m_diagnostics.empty();
                return std::move(m_result);
            }

        private:
            void Refuse(ConversionDiagnostic diagnostic)
            {
                if (m_destination.IsValid())
                    m_destination.Invalidate(diagnostic.m_message);
                m_result.m_diagnostics.emplace_back(std::move(diagnostic));
            }

            ConversionDiagnostic WithPlanPath(ConversionDiagnostic diagnostic) const
            {
                if (diagnostic.m_path.empty())
                    return diagnostic;
                const auto& assets = m_result.m_plan.Assets();
                for (auto index = 0uz; index < assets.size(); index++)
                {
                    if (m_result.m_plan.Describe(index) != diagnostic.m_path.front())
                        continue;
                    auto path = m_result.m_plan.PathTo(index);
                    path.pop_back();
                    path.insert(path.end(), diagnostic.m_path.begin(), diagnostic.m_path.end());
                    diagnostic.m_path = std::move(path);
                    break;
                }
                return diagnostic;
            }

            bool SelectWorld()
            {
                m_source_map = m_request.m_source_map;
                if (m_request.m_mode == ConversionMode::FASTFILE && m_source_map.empty())
                {
                    const auto bsp = WorldBspName(Normalized(m_primary.m_name));
                    if (m_primary.m_pools.GetAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, bsp) || m_primary.m_pools.GetAsset(IW3::ASSET_TYPE_CLIPMAP, bsp))
                        m_source_map = Normalized(m_primary.m_name);
                }
                if (m_request.m_mode == ConversionMode::ROOTS && m_source_map.empty())
                {
                    for (const auto& [type, name] : m_request.m_roots)
                    {
                        if ((type == IW3::ASSET_TYPE_CLIPMAP_PVS || type == IW3::ASSET_TYPE_CLIPMAP) && !MapOfBsp(name).empty())
                            m_source_map = MapOfBsp(name);
                    }
                }
                m_world = !m_source_map.empty();
                m_destination_map = m_request.m_destination_map.empty() ? m_source_map : m_request.m_destination_map;
                if (!m_world)
                    return true;

                m_result.m_bsp_name = WorldBspName(m_destination_map);
                if (m_source_map != m_destination_map)
                {
                    if (auto error = m_porter.RenameMap(m_source_map, m_destination_map))
                    {
                        Refuse(ConversionDiagnostic{FailureKind::DESTINATION_NAME_CONFLICT, std::move(*error), {}});
                        return false;
                    }
                }
                return true;
            }

            Rule ClassifyAsset(const XAssetInfoGeneric& asset, const std::string& name, std::string& detail) const
            {
                if (IsWorldType(asset.m_type))
                {
                    if (m_world && name == Normalized(WorldBspName(m_source_map)))
                        return Rule::WORLD;
                    detail = "it is a world asset, and the conversion converts no world of that name";
                    return Rule::UNSUPPORTED;
                }
                if (asset.m_type == IW3::ASSET_TYPE_TECHNIQUE_SET)
                    return Rule::DESTINATION_RULE;
                if (asset.m_type == IW3::ASSET_TYPE_IMPACT_FX && name.empty())
                {
                    if (m_world)
                        return Rule::SINGLETON;
                    detail = "it is the impact table both engines select by the empty name, which belongs to a map zone, and no world is converted";
                    return Rule::UNSUPPORTED;
                }
                if (asset.m_type == IW3::ASSET_TYPE_RAWFILE)
                {
                    if (m_world && name == LevelScript(m_source_map))
                        return Rule::LEVEL_SCRIPT;
                    if (name == Normalized(m_primary.m_name))
                        return Rule::MARKER;
                    if (name.ends_with(".gsc") || (name.starts_with("vision/") && name.ends_with(".vision")))
                        return Rule::SCRIPT_RESOURCE;
                    if (iw3_to_iw4::IsVehicleFile(asset))
                    {
                        if (auto refusal = iw3_to_iw4::VehicleFileRefusal(asset))
                        {
                            detail = std::move(*refusal);
                            return Rule::UNSUPPORTED;
                        }
                        return Rule::ROOT;
                    }
                    detail = "no conversion rule establishes what its contents mean in IW4";
                    return Rule::UNSUPPORTED;
                }
                return Rule::ROOT;
            }

            void Classify()
            {
                if (m_request.m_mode != ConversionMode::FASTFILE)
                    return;

                for (const auto* asset : m_primary.m_pools)
                {
                    Entry entry{asset, Normalized(asset->m_name), asset->IsReference(), Rule::ROOT, {}, nullptr};
                    if (entry.m_reference)
                    {
                        entry.m_rule = Rule::REFERENCE;
                        entry.m_resolved = m_scope.Resolve(*asset);
                    }
                    else
                    {
                        entry.m_rule = ClassifyAsset(*asset, entry.m_name, entry.m_detail);
                        entry.m_resolved = asset;
                    }
                    m_entries.emplace_back(std::move(entry));
                }
                std::ranges::sort(m_entries,
                                  [](const Entry& a, const Entry& b)
                                  {
                                      return std::make_tuple(a.m_asset->m_type, a.m_name, a.m_reference) < std::make_tuple(b.m_asset->m_type, b.m_name, b.m_reference);
                                  });
            }

            PlanPolicy Policy() const
            {
                return PlanPolicy{
                    .m_destination_game = GameId::IW4,
                    .m_destination_rule_types = {IW3::ASSET_TYPE_TECHNIQUE_SET},
                    .m_map_owned_name =
                        [this](const std::string& name)
                    {
                        return m_porter.MapOwnedDestinationName(name);
                    },
                    .m_named_references =
                        [this](const XAssetInfoGeneric& source)
                    {
                        if (!m_world || source.m_type != IW3::ASSET_TYPE_RAWFILE || Normalized(source.m_name) != LevelScript(m_source_map))
                            return std::vector<NamedReference>{};
                        return iw3_to_iw4::PlannedScriptReferences(source, m_scope, m_porter.GetDestinationStock());
                    },
                };
            }

            std::vector<PlanRoot> WorldRoots() const
            {
                std::vector<PlanRoot> roots;
                if (!m_world)
                    return roots;
                const auto bsp = WorldBspName(m_source_map);
                for (const auto type : {IW3::ASSET_TYPE_CLIPMAP_PVS, IW3::ASSET_TYPE_COMWORLD, IW3::ASSET_TYPE_GAMEWORLD_MP, IW3::ASSET_TYPE_GFXWORLD})
                    roots.emplace_back(PlanRoot{type, bsp, PlanIdentity::MAP_OWNED});
                roots.emplace_back(PlanRoot{IW3::ASSET_TYPE_RAWFILE, LevelScript(m_source_map), PlanIdentity::MAP_OWNED});
                return roots;
            }

            bool Plan()
            {
                auto roots = WorldRoots();
                if (m_request.m_mode == ConversionMode::ROOTS)
                {
                    for (const auto& [type, name] : m_request.m_roots)
                    {
                        if (m_world && (type == IW3::ASSET_TYPE_CLIPMAP_PVS || type == IW3::ASSET_TYPE_CLIPMAP) && MapOfBsp(name) == m_source_map)
                            continue;
                        if (type == IW3::ASSET_TYPE_IMPACT_FX && Normalized(name).empty())
                        {
                            if (!m_world)
                            {
                                m_root_failures.emplace_back(ConversionDiagnostic{
                                    FailureKind::UNSUPPORTED_SOURCE,
                                    R"(IW3 impactfx "": it is the impact table both engines select by the empty name, which belongs to a map zone, and no world is converted)",
                                    {}});
                                continue;
                            }
                            roots.emplace_back(PlanRoot{type, name, PlanIdentity::MAP_SINGLETON});
                            continue;
                        }
                        roots.emplace_back(PlanRoot{type, name, PlanIdentity::PUBLIC});
                    }
                }
                else
                {
                    auto candidates = roots;
                    for (const auto& entry : m_entries)
                    {
                        if (entry.m_rule == Rule::ROOT)
                            candidates.emplace_back(PlanRoot{entry.m_asset->m_type, entry.m_name, PlanIdentity::PUBLIC, PublicRequired(entry)});
                        else if (entry.m_rule == Rule::SINGLETON)
                            candidates.emplace_back(PlanRoot{entry.m_asset->m_type, entry.m_name, PlanIdentity::MAP_SINGLETON});
                        else if (entry.m_rule == Rule::MARKER)
                            candidates.emplace_back(PlanRoot{entry.m_asset->m_type, entry.m_name, PlanIdentity::MAP_OWNED});
                    }
                    const auto candidatePlan = ConversionPlan::Build(m_scope, m_porter.GetDestinationStock(), candidates, Policy());
                    const auto reached = ReachedFromOutside(candidatePlan);
                    for (auto& entry : m_entries)
                    {
                        const auto* planned = candidatePlan.Find(*entry.m_asset);
                        const auto dependency = planned && reached.contains(static_cast<std::size_t>(planned - candidatePlan.Assets().data()));
                        switch (entry.m_rule)
                        {
                        case Rule::ROOT:
                            if (dependency)
                                entry.m_rule = Rule::REACHED;
                            else
                                roots.emplace_back(PlanRoot{entry.m_asset->m_type, entry.m_name, PlanIdentity::PUBLIC, PublicRequired(entry)});
                            break;
                        case Rule::SINGLETON:
                            roots.emplace_back(PlanRoot{entry.m_asset->m_type, entry.m_name, PlanIdentity::MAP_SINGLETON});
                            break;
                        case Rule::MARKER:
                            roots.emplace_back(PlanRoot{entry.m_asset->m_type, entry.m_name, PlanIdentity::MAP_OWNED});
                            break;
                        default:
                            break;
                        }
                    }
                }

                m_result.m_plan = ConversionPlan::Build(m_scope, m_porter.GetDestinationStock(), std::move(roots), Policy());
                m_result.m_preflight = m_result.m_plan.Failures();
                m_result.m_preflight.insert(m_result.m_preflight.end(), m_root_failures.begin(), m_root_failures.end());
                for (const auto& entry : m_entries)
                {
                    if (entry.m_rule == Rule::UNSUPPORTED)
                        m_result.m_preflight.emplace_back(
                            ConversionDiagnostic{FailureKind::UNSUPPORTED_SOURCE, std::format("{}: {}", DescribeAsset(*entry.m_asset), entry.m_detail), {DescribeAsset(*entry.m_asset)}});
                    else if (entry.m_rule == Rule::REFERENCE && !entry.m_resolved)
                        m_result.m_preflight.emplace_back(ConversionDiagnostic{
                            FailureKind::MISSING_SOURCE,
                            std::format("{}: the zone refers to it, and no zone of the source scope defines it", DescribeAsset(*entry.m_asset)),
                            {DescribeAsset(*entry.m_asset)}});
                    else if (entry.m_rule == Rule::REFERENCE)
                    {
                        if (auto ambiguity = m_scope.FindAmbiguity(entry.m_asset->m_type, entry.m_name))
                            m_result.m_preflight.emplace_back(ConversionDiagnostic{
                                FailureKind::CONFLICTING_SOURCE_DEFINITION, std::format("{}: {}", DescribeAsset(*entry.m_asset), *ambiguity), {DescribeAsset(*entry.m_asset)}});
                    }
                }

                if (!m_result.m_preflight.empty())
                {
                    Refuse(m_result.m_preflight.front());
                    return false;
                }

                for (const auto& planned : m_result.m_plan.Assets())
                {
                    if (!planned.m_source || planned.m_disposition != PlanDisposition::CONVERT)
                        continue;
                    std::vector<std::string> names;
                    for (const auto& identity : planned.m_identities)
                        names.insert(names.end(), identity.m_accepted_names.begin(), identity.m_accepted_names.end());
                    m_porter.ExpectDestinationNames(*planned.m_source, names);
                }
                m_porter.RequirePlannedSources();
                return true;
            }

            bool PublicRequired(const Entry& entry) const
            {
                if (iw3_to_iw4::IsVehicleFile(*entry.m_asset))
                    return true;
                return std::ranges::any_of(m_request.m_public_names,
                                           [&entry](const std::pair<asset_type_t, std::string>& name)
                                           {
                                               return name.first == entry.m_asset->m_type && Normalized(name.second) == entry.m_name;
                                           });
            }

            const PlannedAsset* PrivateRoot(const Entry& entry) const
            {
                const auto* planned = m_result.m_plan.Find(*entry.m_asset);
                return planned && planned->m_root && planned->m_identity == PlanIdentity::CONTROLLED ? planned : nullptr;
            }

            bool Failed(const std::string& error)
            {
                Refuse(WithPlanPath(ClassifyFailure(error)));
                return false;
            }

            bool PortSingleton(const Entry& entry)
            {
                const auto* converter = FindAssetConverter(GameId::IW3, GameId::IW4, IW3::ASSET_TYPE_IMPACT_FX);
                std::vector<std::string> effects;
                for (const auto& [type, name] : converter->NamedDependencies(*entry.m_asset))
                {
                    if (type == IW3::ASSET_TYPE_FX && std::ranges::find(effects, name) == effects.end())
                        effects.emplace_back(name);
                }
                if (!effects.empty())
                {
                    if (const auto ported = m_porter.PortPrivate(IW3::ASSET_TYPE_FX, effects); !ported)
                        return Failed(std::format("Could not port {}: its effects could not be ported: {}", DescribeAsset(*entry.m_asset), ported.error()));
                }
                m_porter.PermitMapOwnedSingleton(IW4::ASSET_TYPE_IMPACT_FX, entry.m_name);
                if (const auto ported = m_porter.Port(*entry.m_asset); !ported)
                    return Failed(ported.error());
                return true;
            }

            void Convert()
            {
                if (m_world)
                {
                    if (const auto world = PortWorldAssets(m_porter, m_destination, m_source_map, m_destination_map); !world)
                    {
                        Failed(world.error());
                        return;
                    }
                    m_world_converted = true;
                }

                if (m_request.m_mode == ConversionMode::ROOTS)
                {
                    for (const auto& root : m_result.m_plan.Assets())
                    {
                        if (!root.m_root || !root.m_source || root.m_identity != PlanIdentity::MAP_SINGLETON)
                            continue;
                        if (!PortSingleton(Entry{root.m_source, Normalized(root.m_name), false, Rule::SINGLETON, {}, root.m_source}))
                            return;
                    }
                    for (const auto& root : m_result.m_plan.Assets())
                    {
                        if (!root.m_root || !root.m_source || root.m_identity == PlanIdentity::MAP_SINGLETON || IsWorldRoot(*root.m_source))
                            continue;
                        if (const auto ported = m_porter.Port(*root.m_source); !ported)
                        {
                            Failed(ported.error());
                            return;
                        }
                    }
                    return;
                }

                for (const auto& entry : m_entries)
                {
                    if (entry.m_rule == Rule::SINGLETON && !PortSingleton(entry))
                        return;
                }
                for (const auto& entry : m_entries)
                {
                    if (entry.m_rule != Rule::ROOT && entry.m_rule != Rule::MARKER)
                        continue;
                    if (m_porter.OutcomeOf(*entry.m_asset))
                        continue;
                    if (PrivateRoot(entry))
                    {
                        if (const auto ported = m_porter.PortPrivate(entry.m_asset->m_type, {entry.m_asset->m_name}); !ported)
                        {
                            Failed(ported.error());
                            return;
                        }
                        continue;
                    }
                    if (const auto ported = m_porter.Port(*entry.m_asset); !ported)
                    {
                        Failed(ported.error());
                        return;
                    }
                }
            }

            EntryAccount AccountOf(const Entry& entry, std::set<std::string>* scriptReferences)
            {
                EntryAccount account{entry.m_asset->m_type, entry.m_name, entry.m_reference, EntryOutcome::NOT_ATTEMPTED, {}, entry.m_detail};
                const auto outcome = entry.m_resolved ? m_porter.OutcomeOf(*entry.m_resolved) : std::nullopt;
                const auto fromOutcome = [&account, &outcome](const EntryOutcome converted)
                {
                    switch (outcome->m_kind)
                    {
                    case SourceOutcome::Kind::CONVERTED:
                    case SourceOutcome::Kind::USED:
                        account.m_outcome = converted;
                        break;
                    case SourceOutcome::Kind::STOCK:
                        account.m_outcome = EntryOutcome::STOCK;
                        account.m_detail = "an equivalent destination stock asset is used by reference";
                        break;
                    case SourceOutcome::Kind::FAILED:
                        account.m_outcome = EntryOutcome::FAILED;
                        account.m_detail = outcome->m_detail;
                        break;
                    }
                    account.m_destination_name = outcome->m_destination_name;
                };

                switch (entry.m_rule)
                {
                case Rule::WORLD:
                    if (m_world_converted)
                    {
                        account.m_outcome = EntryOutcome::WORLD;
                        account.m_destination_name = m_result.m_bsp_name;
                    }
                    break;
                case Rule::LEVEL_SCRIPT:
                    if (outcome)
                        fromOutcome(EntryOutcome::WORLD);
                    break;
                case Rule::DESTINATION_RULE:
                    account.m_outcome = EntryOutcome::DESTINATION_RULE;
                    account.m_detail = "not converted: the converted materials select the destination's own technique sets";
                    break;
                case Rule::REFERENCE:
                    if (!entry.m_resolved)
                    {
                        account.m_outcome = EntryOutcome::FAILED;
                        account.m_detail = "no zone of the source scope defines it";
                    }
                    else if (entry.m_asset->m_type == IW3::ASSET_TYPE_TECHNIQUE_SET)
                    {
                        account.m_outcome = EntryOutcome::DESTINATION_RULE;
                        account.m_detail = std::format(R"(a reference to zone "{}"; the converted materials select the destination's own technique sets)",
                                                       entry.m_resolved->m_zone->m_name);
                    }
                    else
                    {
                        account.m_outcome = EntryOutcome::REFERENCE;
                        if (outcome && outcome->m_kind == SourceOutcome::Kind::FAILED)
                        {
                            account.m_outcome = EntryOutcome::FAILED;
                            account.m_detail = outcome->m_detail;
                        }
                        else if (outcome)
                        {
                            account.m_destination_name = outcome->m_destination_name;
                            account.m_detail = std::format(R"(a reference to zone "{}", converted with the assets that use it)", entry.m_resolved->m_zone->m_name);
                        }
                        else
                            account.m_detail = std::format(R"(a reference to zone "{}"; no converted asset needs it)", entry.m_resolved->m_zone->m_name);
                    }
                    break;
                case Rule::SINGLETON:
                case Rule::ROOT:
                case Rule::REACHED:
                    if (outcome)
                        fromOutcome(EntryOutcome::CONVERTED);
                    break;
                case Rule::MARKER:
                    if (outcome)
                    {
                        fromOutcome(EntryOutcome::REGENERATED);
                        if (account.m_outcome == EntryOutcome::REGENERATED)
                        {
                            const auto* raw = static_cast<const IW3::RawFile*>(entry.m_asset->m_ptr);
                            const std::string_view contents =
                                raw->buffer ? std::string_view(raw->buffer, static_cast<std::size_t>(std::max(raw->len, 0))) : std::string_view();
                            if (const auto payload = iw3_iw4::ReadZoneMarkerPayload(contents))
                            {
                                account.m_detail = iw3_iw4::ZoneMarkerPayloadDetail(*payload);
                                if (payload->m_size != 0u)
                                    m_result.m_source_metadata.emplace_back(SourceMetadata{entry.m_asset->m_type, entry.m_name, "zone builder log", std::string(contents)});
                            }
                        }
                    }
                    break;
                case Rule::SCRIPT_RESOURCE:
                    if (outcome)
                        fromOutcome(EntryOutcome::CONVERTED);
                    else if (m_result.m_diagnostics.empty())
                    {
                        if (!scriptReferences)
                            break;
                        if (entry.m_name.ends_with(".gsc") && !IsEngineLoadedScript(entry.m_name) && !scriptReferences->contains(entry.m_name))
                        {
                            account.m_outcome = EntryOutcome::OPTIONAL;
                            account.m_detail = "no script of the source scope includes or calls it, and the engine loads it by no fixed name";
                        }
                        else
                        {
                            account.m_outcome = EntryOutcome::UNSUPPORTED;
                            account.m_detail = entry.m_name.ends_with(".gsc") ? "a script the converted scripts don't carry, which an unconverted script or the engine loads"
                                                                              : "a vision the converted scripts don't carry";
                        }
                    }
                    break;
                case Rule::UNSUPPORTED:
                    account.m_outcome = EntryOutcome::UNSUPPORTED;
                    break;
                }
                return account;
            }

            void Account()
            {
                if (m_request.m_mode == ConversionMode::ROOTS)
                {
                    for (const auto& planned : m_result.m_plan.Assets())
                    {
                        if (!planned.m_root)
                            continue;
                        EntryAccount account{planned.m_type, planned.m_name, false, EntryOutcome::NOT_ATTEMPTED, {}, planned.m_detail};
                        if (planned.m_source)
                        {
                            if (const auto outcome = m_porter.IsComplete() ? std::nullopt : m_porter.OutcomeOf(*planned.m_source))
                            {
                                account.m_destination_name = outcome->m_destination_name;
                                account.m_outcome = outcome->m_kind == SourceOutcome::Kind::FAILED  ? EntryOutcome::FAILED
                                                    : outcome->m_kind == SourceOutcome::Kind::STOCK ? EntryOutcome::STOCK
                                                    : IsWorldRoot(*planned.m_source)                ? EntryOutcome::WORLD
                                                                                                     : EntryOutcome::CONVERTED;
                                if (outcome->m_kind == SourceOutcome::Kind::FAILED)
                                    account.m_detail = outcome->m_detail;
                            }
                        }
                        m_result.m_entries.emplace_back(std::move(account));
                    }
                    return;
                }

                std::optional<std::set<std::string>> scriptReferences;
                if (m_result.m_diagnostics.empty())
                    scriptReferences = ScriptFileReferences(m_scope);
                for (const auto& entry : m_entries)
                {
                    m_result.m_entries.emplace_back(AccountOf(entry, scriptReferences ? &*scriptReferences : nullptr));
                    const auto& account = m_result.m_entries.back();
                    if (const auto* planned = PrivateRoot(entry); planned && account.m_outcome == EntryOutcome::CONVERTED)
                    {
                        m_result.m_entries.back().m_detail = planned->m_detail;
                        m_result.m_private_identities.emplace_back(IdentityMapping{entry.m_asset->m_type, entry.m_asset->m_name, account.m_destination_name, planned->m_detail});
                    }
                }

                if (!m_result.m_diagnostics.empty())
                    return;
                for (auto index = 0uz; index < m_entries.size(); index++)
                {
                    const auto& account = m_result.m_entries[index];
                    if (account.m_outcome == EntryOutcome::UNSUPPORTED)
                        Refuse(ConversionDiagnostic{FailureKind::UNSUPPORTED_SOURCE,
                                                    std::format("{}: {}", DescribeEntry(m_entries[index]), account.m_detail),
                                                    {DescribeEntry(m_entries[index])}});
                    else if (account.m_outcome == EntryOutcome::NOT_ATTEMPTED)
                        Refuse(ConversionDiagnostic{FailureKind::UNSUPPORTED_SOURCE,
                                                    std::format("{}: the world reaches it, and no conversion carries it", DescribeEntry(m_entries[index])),
                                                    {DescribeEntry(m_entries[index])}});
                }
            }

            bool IsWorldRoot(const XAssetInfoGeneric& source) const
            {
                if (!m_world)
                    return false;
                const auto name = Normalized(source.m_name);
                return (IsWorldType(source.m_type) && name == Normalized(WorldBspName(m_source_map)))
                       || (source.m_type == IW3::ASSET_TYPE_RAWFILE && name == LevelScript(m_source_map));
            }

            void AddGammaBlendMaterials()
            {
                if (!m_world_converted || !m_destination.IsValid())
                    return;
                auto* record = m_destination.m_pools.GetAsset<IW4::AssetRawFile>(WorldCompatibilityRecordName(m_result.m_bsp_name));
                if (!record || !record->Asset())
                    return;
                const auto text = Iw4RawFileText(*record->Asset());
                if (!text)
                {
                    Failed("the compatibility record of the world can't be decompressed");
                    return;
                }
                auto compatibility = ReadWorldCompatibility(*text);
                if (!compatibility)
                {
                    Failed(std::format("the compatibility record of the world can't be read back: {}", compatibility.error()));
                    return;
                }
                if (!compatibility->m_iw3_fog_blend)
                    return;

                std::set<std::string> materials;
                for (const auto& name : m_porter.ConvertedDestinations(IW3::ASSET_TYPE_MATERIAL))
                {
                    const auto* material = m_destination.m_pools.GetAsset<IW4::AssetMaterial>(name);
                    if (!material || !material->Asset()->stateBitsTable)
                        continue;
                    const auto& asset = *material->Asset();
                    for (auto i = 0u; i < asset.stateBitsCount; i++)
                    {
                        const auto& bits = asset.stateBitsTable[i].loadBits.structured;
                        if (bits.blendOpRgb != 0u && bits.gammaWrite != 0u)
                        {
                            materials.emplace(name);
                            break;
                        }
                    }
                }
                if (materials.empty())
                    return;

                compatibility->m_iw3_gamma_blend_materials.assign(materials.begin(), materials.end());
                const auto written = WriteWorldCompatibility(*compatibility);
                auto* raw = record->Asset();
                raw->compressedLen = 0;
                raw->data.buffer = m_destination.Memory().Dup(written.c_str());
                raw->len = static_cast<int>(written.size());
            }

            bool IsWorldRequirement(const RuntimeRequirement& requirement) const
            {
                if (!m_world)
                    return false;
                const auto name = Normalized(requirement.m_asset_name);
                return name == Normalized(m_result.m_bsp_name) || name == LevelScript(m_destination_map);
            }

            void Validate()
            {
                if (!m_world || !m_destination.IsValid())
                    return;
                for (auto& error : ValidateWorld(m_destination, m_destination_map))
                    Refuse(ConversionDiagnostic{FailureKind::INVALID_CROSS_ASSET_REFERENCE, std::format("the world of {}: {}", m_source_map, error), {}});
            }

            AssetPorter& m_porter;
            Zone& m_destination;
            const FastfileRequest& m_request;
            const SourceScope& m_scope;
            const Zone& m_primary;
            ConversionResult m_result;
            std::vector<Entry> m_entries;
            std::vector<ConversionDiagnostic> m_root_failures;
            std::string m_source_map;
            std::string m_destination_map;
            bool m_world = false;
            bool m_world_converted = false;
        };
    } // namespace

    ConversionResult ConvertFastfile(AssetPorter& porter, Zone& destination, const FastfileRequest& request)
    {
        auto result = FastfileConversion(porter, destination, request).Run();
        result.m_plan.ReleaseSources();
        return result;
    }
} // namespace porting::iw3_iw4
