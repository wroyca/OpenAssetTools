#include "ConversionPlan.h"

#include "AssetConverter.h"
#include "Game/IGame.h"
#include "NamespaceIsolation.h"
#include "PortingState.h"

#include <algorithm>
#include <deque>
#include <format>
#include <tuple>

using namespace porting;

const char* porting::FailureKindName(const FailureKind kind)
{
    switch (kind)
    {
    case FailureKind::MISSING_SOURCE:
        return "missing source";
    case FailureKind::UNSUPPORTED_SOURCE:
        return "unsupported source";
    case FailureKind::MISSING_DESTINATION_STOCK:
        return "missing destination stock";
    case FailureKind::DESTINATION_NAME_CONFLICT:
        return "destination name conflict";
    case FailureKind::INCOMPATIBLE_CAPABILITY:
        return "incompatible runtime capability";
    case FailureKind::INVALID_CROSS_ASSET_REFERENCE:
        return "invalid cross-asset reference";
    case FailureKind::CONFLICTING_SOURCE_DEFINITION:
        return "conflicting source definition";
    case FailureKind::DESTINATION_NAME_LIMIT:
        return "destination name limit";
    }
    return "unknown";
}

const char* porting::PlanDispositionName(const PlanDisposition disposition)
{
    switch (disposition)
    {
    case PlanDisposition::CONVERT:
        return "convert";
    case PlanDisposition::DESTINATION_RULE:
        return "destination rule";
    case PlanDisposition::UNSUPPORTED:
        return "unsupported";
    case PlanDisposition::MISSING:
        return "missing";
    case PlanDisposition::AMBIGUOUS:
        return "ambiguous";
    case PlanDisposition::ABSENT:
        return "absent";
    }
    return "unknown";
}

const char* porting::PlanIdentityName(const PlanIdentity identity)
{
    switch (identity)
    {
    case PlanIdentity::PUBLIC:
        return "public";
    case PlanIdentity::MAP_OWNED:
        return "map-owned";
    case PlanIdentity::MAP_SINGLETON:
        return "map-owned singleton";
    case PlanIdentity::CONTROLLED:
        return "controlled";
    case PlanIdentity::STOCK_CANDIDATE:
        return "stock candidate";
    case PlanIdentity::NONE:
        return "none";
    }
    return "unknown";
}

namespace
{
    std::string Normalized(const std::string& name)
    {
        auto normalized = XAssetInfoGeneric::NormalizeAssetName(name);
        if (!normalized.empty() && normalized.front() == ',')
            normalized.erase(0u, 1u);
        return normalized;
    }

    struct Edge
    {
        asset_type_t m_type;
        std::string m_name;
        std::size_t m_zone;
        const XAssetInfoGeneric* m_source;
        DependencyKind m_kind;
        std::optional<std::string> m_ambiguity;
        std::vector<DependencyIdentity> m_identities = {};
        std::optional<std::string> m_absent_behavior = std::nullopt;
    };

    bool SameIdentity(const DependencyIdentity& a, const DependencyIdentity& b)
    {
        return a.m_kind == b.m_kind && a.m_role == b.m_role && a.m_naming.m_max_name_length == b.m_naming.m_max_name_length
               && a.m_naming.m_kept_prefixes == b.m_naming.m_kept_prefixes && a.m_naming.m_stock_equivalence == b.m_naming.m_stock_equivalence
               && a.m_naming.m_resource_conflict == b.m_naming.m_resource_conflict;
    }

    bool IdentityOrder(const DependencyIdentity& a, const DependencyIdentity& b)
    {
        return std::make_tuple(a.m_kind, a.m_role, a.m_naming.m_kept_prefixes, a.m_naming.m_max_name_length, a.m_naming.m_stock_equivalence, a.m_naming.m_resource_conflict)
               < std::make_tuple(b.m_kind, b.m_role, b.m_naming.m_kept_prefixes, b.m_naming.m_max_name_length, b.m_naming.m_stock_equivalence, b.m_naming.m_resource_conflict);
    }

    std::size_t ZoneIndex(const SourceScope& scope, const XAssetInfoGeneric* asset)
    {
        if (!asset || !asset->m_zone)
            return scope.GetZones().size();
        const auto& zones = scope.GetZones();
        return static_cast<std::size_t>(std::ranges::find(zones, asset->m_zone) - zones.begin());
    }
} // namespace

std::size_t ConversionPlan::Add(const asset_type_t type, std::string name, const XAssetInfoGeneric* source)
{
    const auto index = m_assets.size();
    std::string description;
    if (source)
        description = DescribeAsset(*source);
    else
    {
        const auto* game = IGame::GetGameById(m_source_game);
        description = std::format(R"({} {} "{}")", game->GetShortName(), game->GetAssetTypeName(type).value_or("unknown"), name);
    }
    m_assets.emplace_back(PlannedAsset{
        .m_type = type,
        .m_name = std::move(name),
        .m_source = source,
        .m_description = std::move(description),
        .m_zone_name = source && source->m_zone ? source->m_zone->m_name : std::string(),
        .m_disposition = PlanDisposition::CONVERT,
        .m_identity = PlanIdentity::NONE,
        .m_destination_name = {},
        .m_detail = {},
        .m_root = false,
        .m_parent = std::nullopt,
        .m_reached_by = DependencyKind::ROOT,
        .m_dependencies = {},
        .m_resources = {},
    });
    if (source)
        m_by_source.emplace(source, index);
    else
        m_by_name.emplace(std::make_pair(type, Normalized(m_assets.back().m_name)), index);
    return index;
}

ConversionPlan ConversionPlan::Build(const SourceScope& sourceScope, const DestinationStock& destinationStock, std::vector<PlanRoot> roots, const PlanPolicy& policy)
{
    ConversionPlan plan;
    plan.m_source_game = sourceScope.GetGame();
    const auto* destinationGame = IGame::GetGameById(policy.m_destination_game);

    std::ranges::sort(roots,
                      [](const PlanRoot& a, const PlanRoot& b)
                      {
                          return std::make_tuple(a.m_type, Normalized(a.m_name)) < std::make_tuple(b.m_type, Normalized(b.m_name));
                      });

    std::deque<std::size_t> queue;
    std::map<std::size_t, PlanIdentity> rootIdentities;
    std::map<std::size_t, bool> rootPublicRequired;
    std::map<std::size_t, std::vector<DependencyIdentity>> incoming;
    const IdentityQuery query(sourceScope, destinationStock);
    const auto reach = [&plan, &queue](const Edge& edge, const std::optional<std::size_t> parent) -> std::size_t
    {
        if (edge.m_source)
        {
            if (const auto known = plan.m_by_source.find(edge.m_source); known != plan.m_by_source.end())
                return known->second;
        }
        else if (const auto known = plan.m_by_name.find(std::make_pair(edge.m_type, Normalized(edge.m_name))); known != plan.m_by_name.end())
            return known->second;

        const auto index = plan.Add(edge.m_type, edge.m_source ? edge.m_source->m_name : Normalized(edge.m_name), edge.m_source);
        auto& asset = plan.m_assets[index];
        asset.m_parent = parent;
        asset.m_reached_by = edge.m_kind;
        if (edge.m_ambiguity)
        {
            asset.m_disposition = PlanDisposition::AMBIGUOUS;
            asset.m_detail = *edge.m_ambiguity;
        }
        else if (!edge.m_source && edge.m_absent_behavior)
        {
            asset.m_disposition = PlanDisposition::ABSENT;
            asset.m_detail = *edge.m_absent_behavior;
        }
        else if (!edge.m_source)
        {
            asset.m_disposition = PlanDisposition::MISSING;
            asset.m_detail = "no zone of the source scope contains it";
        }
        queue.emplace_back(index);
        return index;
    };

    for (const auto& root : roots)
    {
        const auto* source = sourceScope.Resolve(root.m_type, root.m_name);
        auto ambiguity = sourceScope.FindAmbiguity(root.m_type, root.m_name);
        const auto index = reach(Edge{root.m_type, root.m_name, ZoneIndex(sourceScope, source), source, DependencyKind::ROOT, std::move(ambiguity)}, std::nullopt);
        plan.m_assets[index].m_root = true;
        rootIdentities.insert_or_assign(index, root.m_identity);
        rootPublicRequired.insert_or_assign(index, root.m_public_required);
    }

    while (!queue.empty())
    {
        const auto index = queue.front();
        queue.pop_front();
        if (plan.m_assets[index].m_disposition != PlanDisposition::CONVERT)
            continue;

        const auto* source = plan.m_assets[index].m_source;
        const auto* converter = FindAssetConverter(sourceScope.GetGame(), policy.m_destination_game, *source);
        if (!converter)
        {
            if (std::ranges::find(policy.m_destination_rule_types, source->m_type) != policy.m_destination_rule_types.end())
            {
                plan.m_assets[index].m_disposition = PlanDisposition::DESTINATION_RULE;
                plan.m_assets[index].m_detail = "the converters of the assets that use it select the destination's own";
            }
            else
            {
                plan.m_assets[index].m_disposition = PlanDisposition::UNSUPPORTED;
                plan.m_assets[index].m_detail = std::format("there is no conversion to {}", destinationGame->GetShortName());
            }
            continue;
        }

        std::vector<Edge> edges;
        for (const auto* dependency : source->m_dependencies)
        {
            const auto* resolved = sourceScope.Resolve(*dependency);
            std::optional<std::string> ambiguity;
            if (dependency->IsReference())
                ambiguity = sourceScope.FindAmbiguity(dependency->m_type, dependency->m_name);
            const auto name = Normalized(dependency->m_name);
            edges.emplace_back(Edge{dependency->m_type,
                                    name,
                                    ZoneIndex(sourceScope, resolved),
                                    resolved,
                                    DependencyKind::POINTER,
                                    ambiguity,
                                    converter->IdentitiesOf(*source, dependency->m_type, name, query)});
        }
        for (const auto& [type, name] : converter->ScopedNamedDependencies(*source, query))
        {
            const auto* resolved = sourceScope.Resolve(type, name);
            const auto normalized = Normalized(name);
            edges.emplace_back(Edge{type,
                                    normalized,
                                    ZoneIndex(sourceScope, resolved),
                                    resolved,
                                    DependencyKind::NAMED,
                                    sourceScope.FindAmbiguity(type, name),
                                    converter->IdentitiesOf(*source, type, normalized, query)});
        }
        if (policy.m_named_references)
        {
            for (auto& reference : policy.m_named_references(*source))
            {
                const auto* resolved = sourceScope.Resolve(reference.m_type, reference.m_name);
                edges.emplace_back(Edge{reference.m_type,
                                        Normalized(reference.m_name),
                                        ZoneIndex(sourceScope, resolved),
                                        resolved,
                                        DependencyKind::NAMED,
                                        sourceScope.FindAmbiguity(reference.m_type, reference.m_name),
                                        std::move(reference.m_identities),
                                        std::move(reference.m_absent_behavior)});
            }
        }
        std::ranges::sort(edges,
                          [](const Edge& a, const Edge& b)
                          {
                              return std::make_tuple(a.m_type, a.m_name, a.m_zone, a.m_kind) < std::make_tuple(b.m_type, b.m_name, b.m_zone, b.m_kind);
                          });

        std::vector<PlannedDependency> dependencies;
        for (const auto& edge : edges)
        {
            const auto child = reach(edge, index);
            if (plan.m_assets[child].m_disposition == PlanDisposition::ABSENT && !edge.m_absent_behavior)
            {
                plan.m_assets[child].m_disposition = PlanDisposition::MISSING;
                plan.m_assets[child].m_detail = "no zone of the source scope contains it";
            }
            auto& requirements = incoming[child];
            for (const auto& identity : edge.m_identities)
            {
                if (std::ranges::none_of(requirements,
                                         [&identity](const DependencyIdentity& known)
                                         {
                                             return SameIdentity(known, identity);
                                         }))
                    requirements.emplace_back(identity);
            }

            if (std::ranges::none_of(dependencies,
                                     [child](const PlannedDependency& dependency)
                                     {
                                         return dependency.m_node == child;
                                     }))
                dependencies.emplace_back(PlannedDependency{child, edge.m_kind});
        }

        std::vector<PlannedResource> resources;
        for (const auto& path : converter->ResourceDependencies(*source))
            resources.emplace_back(PlannedResource{path, sourceScope.HasResource(path)});

        plan.m_assets[index].m_dependencies = std::move(dependencies);
        plan.m_assets[index].m_resources = std::move(resources);
    }

    const auto conflictOf = [&plan, &sourceScope, &policy, &destinationStock](const std::size_t index) -> std::vector<const XAssetInfoGeneric*>
    {
        const auto* source = plan.m_assets[index].m_source;
        const auto* converter = FindAssetConverter(sourceScope.GetGame(), policy.m_destination_game, *source);
        return destinationStock.FindInNamespace(converter->GetDestinationAssetType(), converter->PublicDestinationName(source->m_name));
    };

    std::map<std::size_t, std::vector<std::pair<FailureKind, std::string>>> refusals;
    for (auto index = 0uz; index < plan.m_assets.size(); index++)
    {
        auto& planned = plan.m_assets[index];
        if (planned.m_disposition != PlanDisposition::CONVERT)
            continue;

        const auto* source = planned.m_source;
        const auto* converter = FindAssetConverter(sourceScope.GetGame(), policy.m_destination_game, *source);
        const auto conflict = conflictOf(index);
        const auto conflictText = conflict.empty() ? std::string() : DescribeAsset(*conflict.front());
        const auto graphName = PrivateAssetName(*source) + converter->PrivateNameSuffix();
        const auto publicName = converter->PublicDestinationName(source->m_name);
        std::vector<PlannedIdentity> identities;
        const auto add = [&identities](PlannedIdentity identity)
        {
            for (auto& name : identity.m_accepted_names)
                name = XAssetInfoGeneric::NormalizeAssetName(name);
            const auto known = std::ranges::any_of(identities,
                                                   [&identity](const PlannedIdentity& existing)
                                                   {
                                                       return existing.m_identity == identity.m_identity && existing.m_kind == identity.m_kind
                                                              && existing.m_destination_name == identity.m_destination_name && existing.m_role == identity.m_role
                                                              && existing.m_accepted_names == identity.m_accepted_names;
                                                   });
            if (!known)
                identities.emplace_back(std::move(identity));
        };
        const auto refuse = [&refusals, index](const FailureKind kind, std::string message)
        {
            refusals[index].emplace_back(kind, std::move(message));
        };
        const auto limit = [&refuse, &destinationGame](const std::string& name, const std::size_t maximum)
        {
            if (name.size() > maximum)
                refuse(FailureKind::DESTINATION_NAME_LIMIT,
                       std::format(R"(its destination name "{}" is longer than the {} characters {} allows)", name, maximum, destinationGame->GetShortName()));
        };
        const auto mapOwned = [&policy, source]
        {
            const auto name = policy.m_map_owned_name ? policy.m_map_owned_name(source->m_name) : source->m_name;
            return PlannedIdentity{PlanIdentity::MAP_OWNED, IdentityKind::DEPENDENCY, name, {name}, {}, {}};
        };
        const auto publicIdentity = [&publicName](const IdentityKind kind)
        {
            return PlannedIdentity{PlanIdentity::PUBLIC, kind, publicName, {publicName}, {}, {}};
        };

        if (planned.m_root)
        {
            const auto rootIdentity = rootIdentities[index];
            if (rootIdentity == PlanIdentity::MAP_SINGLETON)
                add(PlannedIdentity{PlanIdentity::MAP_SINGLETON, IdentityKind::DEPENDENCY, publicName, {publicName}, {}, {}});
            else if (converter->IsMapOwned())
                add(mapOwned());
            else if (conflict.empty())
                add(publicIdentity(IdentityKind::DEPENDENCY));
            else if (converter->ComparesWithStock())
                add(PlannedIdentity{PlanIdentity::STOCK_CANDIDATE,
                                    IdentityKind::DEPENDENCY,
                                    publicName,
                                    {publicName},
                                    {},
                                    std::format("the destination namespace has it in {}; the conversion uses that one only when it is equivalent", conflictText)});
            else if (rootPublicRequired[index])
            {
                auto identity = publicIdentity(IdentityKind::DEPENDENCY);
                identity.m_detail = std::format("it keeps its public name, which {} already has in the destination namespace", conflictText);
                refuse(FailureKind::DESTINATION_NAME_CONFLICT, identity.m_detail);
                add(std::move(identity));
            }
            else
                add(PlannedIdentity{PlanIdentity::CONTROLLED,
                                    IdentityKind::PRIVATE_GRAPH,
                                    graphName,
                                    {graphName},
                                    {},
                                    std::format("the destination namespace has it in {}, which keeps its own identity, and no reference the conversion can't rewrite "
                                                "requires the public name, so it keeps a private one; references from outside the source zones, the source "
                                                "game's executable among them, were not examined",
                                                conflictText)});
        }

        auto requirements = incoming[index];
        std::ranges::stable_sort(requirements, IdentityOrder);
        for (const auto& requirement : requirements)
        {
            switch (requirement.m_kind)
            {
            case IdentityKind::DEPENDENCY:
                if (converter->IsMapOwned())
                    add(mapOwned());
                else if (conflict.empty())
                    add(publicIdentity(IdentityKind::DEPENDENCY));
                else
                    add(PlannedIdentity{converter->ComparesWithStock() ? PlanIdentity::STOCK_CANDIDATE : PlanIdentity::CONTROLLED,
                                        IdentityKind::PRIVATE_GRAPH,
                                        graphName,
                                        converter->ComparesWithStock() ? std::vector<std::string>{publicName, graphName} : std::vector<std::string>{graphName},
                                        {},
                                        std::format("the destination namespace has it in {}, and every reference that reaches it is rewritten, so it takes a "
                                                    "private name{}",
                                                    conflictText,
                                                    converter->ComparesWithStock() ? " unless it is equivalent to that one" : "")});
                break;
            case IdentityKind::PUBLIC_REQUIRED:
                if (converter->IsMapOwned())
                    add(mapOwned());
                else if (conflict.empty())
                    add(publicIdentity(IdentityKind::PUBLIC_REQUIRED));
                else if (converter->ComparesWithStock())
                    add(PlannedIdentity{PlanIdentity::STOCK_CANDIDATE,
                                        IdentityKind::PUBLIC_REQUIRED,
                                        publicName,
                                        {publicName},
                                        {},
                                        std::format("the destination namespace has it in {}; the conversion uses that one only when it is equivalent", conflictText)});
                else
                {
                    auto identity = publicIdentity(IdentityKind::PUBLIC_REQUIRED);
                    identity.m_detail = std::format("a reference the conversion doesn't rewrite needs its public name, which {} already has in the destination namespace", conflictText);
                    refuse(FailureKind::DESTINATION_NAME_CONFLICT, identity.m_detail);
                    add(std::move(identity));
                }
                break;
            case IdentityKind::ISOLATED:
            {
                const auto privateName = PrivateAssetName(*source, requirement.m_naming.m_kept_prefixes);
                if (conflict.empty())
                {
                    auto identity = publicIdentity(IdentityKind::ISOLATED);
                    if (requirement.m_naming.m_resource_conflict)
                    {
                        identity.m_accepted_names.emplace_back(privateName);
                        identity.m_detail = "its name is free in the destination namespace; a resource the destination stock holds differently gives it a private name";
                    }
                    add(std::move(identity));
                }
                else
                {
                    limit(privateName, requirement.m_naming.m_max_name_length);
                    add(PlannedIdentity{requirement.m_naming.m_stock_equivalence ? PlanIdentity::STOCK_CANDIDATE : PlanIdentity::CONTROLLED,
                                        IdentityKind::ISOLATED,
                                        privateName,
                                        {privateName},
                                        {},
                                        requirement.m_naming.m_stock_equivalence
                                            ? std::format("the destination namespace has it in {}; the conversion refers to that one when it is equivalent and "
                                                          "otherwise isolates it under a private name",
                                                          conflictText)
                                            : std::format("the destination namespace has it in {}; the converter that reaches it isolates it under a private name",
                                                          conflictText)});
                }
                break;
            }
            case IdentityKind::PRIVATE_GRAPH:
                if (conflict.empty())
                    add(publicIdentity(IdentityKind::PRIVATE_GRAPH));
                else
                    add(PlannedIdentity{converter->ComparesWithStock() ? PlanIdentity::STOCK_CANDIDATE : PlanIdentity::CONTROLLED,
                                        IdentityKind::PRIVATE_GRAPH,
                                        graphName,
                                        converter->ComparesWithStock() ? std::vector<std::string>{source->m_name, graphName} : std::vector<std::string>{graphName},
                                        {},
                                        std::format("the destination namespace has it in {}; the private graph that reaches it gives it a private name", conflictText)});
                break;
            case IdentityKind::ROLE:
            {
                const auto roleName = PrivateAssetName(*source, {}, requirement.m_role);
                add(PlannedIdentity{PlanIdentity::CONTROLLED,
                                    IdentityKind::ROLE,
                                    roleName,
                                    {roleName},
                                    requirement.m_role,
                                    std::format("it is converted in its role as {} under a name of its own", requirement.m_role)});
                break;
            }
            case IdentityKind::STOCK:
                add(PlannedIdentity{PlanIdentity::STOCK_CANDIDATE, IdentityKind::STOCK, source->m_name, {}, {}, "the converter that reaches it uses the destination's own"});
                break;
            case IdentityKind::MAPPED:
            {
                const auto kept = XAssetInfoGeneric::NormalizeAssetName(requirement.m_destination_name) == XAssetInfoGeneric::NormalizeAssetName(source->m_name);
                if (kept && !conflict.empty())
                    refuse(FailureKind::DESTINATION_NAME_CONFLICT,
                           std::format(R"(the converter that reaches it keeps its name "{}", which {} already has in the destination namespace)", source->m_name, conflictText));
                add(PlannedIdentity{kept ? PlanIdentity::PUBLIC : PlanIdentity::CONTROLLED,
                                    IdentityKind::MAPPED,
                                    requirement.m_destination_name,
                                    {requirement.m_destination_name},
                                    {},
                                    kept ? std::string() : std::format(R"(the converter that reaches it names it "{}")", requirement.m_destination_name)});
                break;
            }
            }
        }

        for (const auto& identity : identities)
        {
            if (identity.m_identity == PlanIdentity::PUBLIC || identity.m_identity == PlanIdentity::MAP_OWNED || identity.m_identity == PlanIdentity::MAP_SINGLETON)
                limit(identity.m_destination_name, policy.m_max_asset_name);
            else if (identity.m_identity == PlanIdentity::CONTROLLED && identity.m_kind != IdentityKind::ISOLATED)
                limit(identity.m_destination_name, policy.m_max_private_name);
        }

        if (!identities.empty())
        {
            planned.m_identity = identities.front().m_identity;
            planned.m_destination_name = identities.front().m_destination_name;
            planned.m_detail = identities.front().m_detail;
        }
        planned.m_identities = std::move(identities);
    }

    for (auto index = 0uz; index < plan.m_assets.size(); index++)
    {
        const auto& asset = plan.m_assets[index];
        const auto fail = [&plan, index](const FailureKind kind, std::string message)
        {
            plan.m_failures.emplace_back(ConversionDiagnostic{kind, std::format("{}: {}", plan.Describe(index), message), plan.PathTo(index)});
        };
        switch (asset.m_disposition)
        {
        case PlanDisposition::MISSING:
            fail(FailureKind::MISSING_SOURCE, asset.m_detail);
            continue;
        case PlanDisposition::AMBIGUOUS:
            fail(FailureKind::CONFLICTING_SOURCE_DEFINITION, asset.m_detail);
            continue;
        case PlanDisposition::UNSUPPORTED:
            fail(FailureKind::UNSUPPORTED_SOURCE, asset.m_detail);
            continue;
        case PlanDisposition::DESTINATION_RULE:
        case PlanDisposition::ABSENT:
            continue;
        case PlanDisposition::CONVERT:
            break;
        }

        for (const auto& [kind, message] : refusals[index])
            fail(kind, message);
        for (const auto& resource : asset.m_resources)
        {
            if (!resource.m_present)
                fail(FailureKind::MISSING_SOURCE, std::format(R"(it needs "{}", which is not among the resources of the source scope)", resource.m_path));
            else if (resource.m_path.size() > policy.m_max_resource_path)
                fail(FailureKind::DESTINATION_NAME_LIMIT, std::format(R"(its resource path "{}" is longer than {} characters)", resource.m_path, policy.m_max_resource_path));
        }
    }

    return plan;
}

const std::vector<PlannedAsset>& ConversionPlan::Assets() const
{
    return m_assets;
}

const PlannedAsset* ConversionPlan::Find(const XAssetInfoGeneric& source) const
{
    const auto found = m_by_source.find(&source);
    return found == m_by_source.end() ? nullptr : &m_assets[found->second];
}

std::string ConversionPlan::Describe(const std::size_t node) const
{
    return m_assets[node].m_description;
}

void ConversionPlan::ReleaseSources()
{
    for (auto& asset : m_assets)
        asset.m_source = nullptr;
    m_by_source.clear();
}

std::vector<std::string> ConversionPlan::PathTo(const std::size_t node) const
{
    std::vector<std::string> path;
    for (std::optional<std::size_t> current = node; current; current = m_assets[*current].m_parent)
        path.emplace_back(Describe(*current));
    std::ranges::reverse(path);
    return path;
}

const std::vector<ConversionDiagnostic>& ConversionPlan::Failures() const
{
    return m_failures;
}
