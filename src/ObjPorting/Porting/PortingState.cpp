#include "PortingState.h"

#include "Asset/AssetCreatorCollection.h"
#include "Gdt/GdtLookup.h"
#include "IObjLoader.h"
#include "SearchPath/SearchPaths.h"
#include "StockEquivalence.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <ranges>

using namespace porting;

std::string porting::DescribeAsset(const XAssetInfoGeneric& asset)
{
    const auto* zone = asset.m_zone;
    if (!zone)
        return std::format("\"{}\"", asset.m_name);

    const auto* game = IGame::GetGameById(zone->m_game_id);
    return std::format(
        R"({} {} "{}" of zone "{}")", game->GetShortName(), game->GetAssetTypeName(asset.m_type).value_or("unknown"), asset.m_name, zone->m_name);
}

std::optional<std::string> NameMapping::DestinationNameOf(const std::string& sourceAssetName) const
{
    const auto name = m_destination_names.find(XAssetInfoGeneric::NormalizeAssetName(sourceAssetName));
    if (name == m_destination_names.end())
        return std::nullopt;

    return name->second;
}

Conversion::Conversion(PortingState& state,
                       const XAssetInfoGeneric& source,
                       const IAssetConverter& converter,
                       std::string destinationName,
                       std::shared_ptr<const NameMapping> names,
                       Zone& destinationZone)
    : m_state(state),
      m_source(&source),
      m_identity_source(&source),
      m_source_description(DescribeAsset(source)),
      m_converter(converter),
      m_destination_name(std::move(destinationName)),
      m_names(std::move(names)),
      m_destination_zone(destinationZone),
      m_status(Status::RESERVED),
      m_result(nullptr)
{
}

std::optional<asset_type_t> Conversion::GetHandlingAssetType() const
{
    return m_converter.GetDestinationAssetType();
}

AssetCreationResult Conversion::CreateAsset(const std::string& assetName, AssetCreationContext& context)
{
    if (m_status == Status::CONVERTED)
        return AssetCreationResult::Success(m_result);

    if (m_status != Status::RESERVED)
        return AssetCreationResult::Failure();

    assert(m_source);
    m_status = Status::CONVERTING;

    ConversionContext conversion(m_state, *m_source, m_destination_name, m_names, context, m_destination_zone);
    auto result = m_converter.Convert(*m_source, conversion);
    m_source = nullptr;

    if (!result)
    {
        Fail(std::format("Could not port {}: {}", m_source_description, result.error()));
        return AssetCreationResult::Failure();
    }

    if (!*result)
    {
        Fail(std::format("Could not port {}: the converted asset could not be added", m_source_description));
        return AssetCreationResult::Failure();
    }

    m_status = Status::CONVERTED;
    m_result = *result;

    return AssetCreationResult::Success(m_result);
}

void Conversion::Fail(std::string error)
{
    m_source = nullptr;
    if (m_status == Status::FAILED)
        return;

    m_status = Status::FAILED;
    m_error = std::move(error);
    m_destination_zone.Invalidate(m_error);
    con::error("{}", m_error);
}

const XAssetInfoGeneric* Conversion::GetSource() const
{
    return m_identity_source;
}

void Conversion::ReleaseSource()
{
    m_identity_source = nullptr;
}

const std::string& Conversion::GetSourceDescription() const
{
    return m_source_description;
}

const std::string& Conversion::GetDestinationName() const
{
    return m_destination_name;
}

const std::shared_ptr<const NameMapping>& Conversion::GetNames() const
{
    return m_names;
}

Conversion::Status Conversion::GetStatus() const
{
    return m_status;
}

XAssetInfoGeneric* Conversion::GetResult() const
{
    return m_result;
}

const std::string& Conversion::GetError() const
{
    return m_error;
}

ConversionOutput::ConversionOutput(const Conversion& owner, const asset_type_t assetType)
    : m_owner(owner),
      m_asset_type(assetType),
      m_result(nullptr)
{
}

std::optional<asset_type_t> ConversionOutput::GetHandlingAssetType() const
{
    return m_asset_type;
}

AssetCreationResult ConversionOutput::CreateAsset(const std::string& assetName, AssetCreationContext& context)
{
    if (m_result)
        return AssetCreationResult::Success(m_result);

    if (!m_registration)
    {
        con::error(R"("{}" was requested before {} produced it)", assetName, m_owner.GetSourceDescription());
        return AssetCreationResult::Failure();
    }

    auto registration = std::move(*m_registration);
    m_registration.reset();

    m_result = context.AddAssetGeneric(std::move(registration));
    if (!m_result)
        return AssetCreationResult::Failure();

    return AssetCreationResult::Success(m_result);
}

void ConversionOutput::SetRegistration(GenericAssetRegistration registration)
{
    m_registration.emplace(std::move(registration));
}

const Conversion& ConversionOutput::GetOwner() const
{
    return m_owner;
}

XAssetInfoGeneric* ConversionOutput::GetResult() const
{
    return m_result;
}

PortingState::PortingState()
    : m_zone(nullptr),
      m_complete(false)
{
}

namespace
{
    constexpr std::size_t MAX_PRIVATE_GRAPH_NAME = 63u;
} // namespace

std::expected<std::vector<std::pair<std::string, std::string>>, std::string> PortingState::PortPrivate(const SourceScope& sourceScope,
                                                                                                       const DestinationStock& destinationStock,
                                                                                                       const asset_type_t sourceAssetType,
                                                                                                       const std::vector<std::string>& sourceAssetNames,
                                                                                                       AssetCreationContext& context)
{
    if (auto error = BeginPort(sourceScope, destinationStock))
        return std::unexpected(std::move(*error));

    const auto* sourceGame = IGame::GetGameById(sourceScope.GetGame());
    std::vector<const XAssetInfoGeneric*> roots;
    for (const auto& name : sourceAssetNames)
    {
        const auto* source = sourceScope.Resolve(sourceAssetType, name);
        if (!source)
        {
            return Fail(std::format(R"(Could not port {} {} "{}": no zone of the source scope contains it)",
                                    sourceGame->GetShortName(),
                                    sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                    name));
        }
        roots.emplace_back(source);
    }

    std::vector<const XAssetInfoGeneric*> graph;
    for (const auto* root : roots)
    {
        const auto* converter = FindAssetConverter(sourceScope.GetGame(), m_zone->m_game_id, *root);
        if (!converter)
            return Fail(std::format("Could not port {} {}: there is no conversion to {}",
                                    sourceGame->GetShortName(),
                                    sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                    IGame::GetGameById(m_zone->m_game_id)->GetShortName()));
        if (auto error = AssignPrivateIdentities(*root, *converter, graph, context))
            return Fail(std::format("Could not port {} in a private graph: {}", DescribeAsset(*root), *error));
    }

    for (const auto* root : roots)
    {
        const auto identity = m_private_identities.find(root);
        auto result = identity != m_private_identities.end() ? PortResolved(*root, DestinationNameOf(*root), identity->second, context)
                                                             : PortResolved(*root, root->m_name, nullptr, context);
        if (!result)
            return std::unexpected(std::move(result).error());
    }

    std::vector<std::pair<std::string, std::string>> names;
    for (const auto* root : roots)
        names.emplace_back(root->m_name, DestinationNameOf(*root));
    for (const auto* node : graph)
    {
        if (std::ranges::find(roots, node) == roots.end())
            names.emplace_back(node->m_name, DestinationNameOf(*node));
    }
    for (const auto* node : graph)
        m_graph_names.insert_or_assign(std::make_pair(node->m_type, XAssetInfoGeneric::NormalizeAssetName(node->m_name)), DestinationNameOf(*node));

    return names;
}

std::expected<XAssetInfoGeneric*, std::string>
    PortingState::PortPrivateDependency(const XAssetInfoGeneric& sourceDependency, const asset_type_t destinationAssetType, AssetCreationContext& context)
{
    assert(m_source_scope && m_destination_stock && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceDependency);
    if (!source)
        return Fail(std::format("Could not port {}: no zone of the source scope contains the asset it references", DescribeAsset(sourceDependency)));

    const auto* converter = FindAssetConverter(source->m_zone->m_game_id, m_zone->m_game_id, *source);
    if (!converter || converter->GetDestinationAssetType() != destinationAssetType)
        return Fail(
            std::format("Could not port {}: there is no conversion to {}", DescribeAsset(*source), IGame::GetGameById(m_zone->m_game_id)->GetShortName()));

    std::vector<const XAssetInfoGeneric*> graph;
    if (auto error = AssignPrivateIdentities(*source, *converter, graph, context))
        return Fail(std::format("Could not port {} in a private graph: {}", DescribeAsset(*source), *error));

    const auto identity = m_private_identities.find(source);
    auto result = identity != m_private_identities.end() ? PortResolved(*source, DestinationNameOf(*source), identity->second, context)
                                                         : PortResolved(*source, source->m_name, nullptr, context);
    if (!result)
        return std::unexpected(std::move(result).error());

    for (const auto* node : graph)
        m_graph_names.insert_or_assign(std::make_pair(node->m_type, XAssetInfoGeneric::NormalizeAssetName(node->m_name)), DestinationNameOf(*node));
    return result;
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortPrivateNamedDependency(const asset_type_t sourceAssetType,
                                                                                        const std::string& sourceAssetName,
                                                                                        const asset_type_t destinationAssetType,
                                                                                        AssetCreationContext& context)
{
    assert(m_source_scope && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceAssetType, sourceAssetName);
    if (!source)
    {
        const auto* sourceGame = IGame::GetGameById(m_source_scope->GetGame());
        return std::unexpected(std::format(R"(no zone of the source scope contains {} {} "{}")",
                                           sourceGame->GetShortName(),
                                           sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                           sourceAssetName));
    }

    return PortPrivateDependency(*source, destinationAssetType, context);
}

std::optional<std::string> PortingState::DestinationNameOf(const asset_type_t sourceAssetType, const std::string& sourceAssetName) const
{
    const auto name = m_graph_names.find(std::make_pair(sourceAssetType, XAssetInfoGeneric::NormalizeAssetName(sourceAssetName)));
    if (name == m_graph_names.end())
        return std::nullopt;

    return name->second;
}

void PortingState::ExpectDestinationNames(const XAssetInfoGeneric& source, const std::vector<std::string>& destinationNames)
{
    auto& names = m_expected_names[&source];
    for (const auto& name : destinationNames)
        names.emplace(XAssetInfoGeneric::NormalizeAssetName(name));
}

void PortingState::RequirePlannedSources()
{
    m_planned_sources_only = true;
}

std::string PortingState::DestinationNameOf(const XAssetInfoGeneric& source) const
{
    if (const auto identity = m_private_identities.find(&source); identity != m_private_identities.end())
        return *identity->second->DestinationNameOf(source.m_name);
    if (const auto equivalent = m_equivalent_stock_names.find(&source); equivalent != m_equivalent_stock_names.end())
        return equivalent->second;

    return source.m_name;
}

std::optional<std::string> PortingState::AssignPrivateIdentities(const XAssetInfoGeneric& source,
                                                                 const IAssetConverter& converter,
                                                                 std::vector<const XAssetInfoGeneric*>& graph,
                                                                 AssetCreationContext& context)
{
    if (std::ranges::find(graph, &source) != graph.end())
        return std::nullopt;
    graph.emplace_back(&source);

    const auto destinationType = converter.GetDestinationAssetType();
    const auto& name = source.m_name;
    if (!m_private_identities.contains(&source) && !m_equivalent_stock_names.contains(&source) && !FindConversion(source, name))
    {
        const auto key = std::make_pair(destinationType, XAssetInfoGeneric::NormalizeAssetName(name));
        const auto compared = std::ranges::find(m_compared_sources, &source) != m_compared_sources.end();
        std::optional<std::string> conflict;
        auto inNamespace = false;
        if (compared)
            conflict = "the destination definition it is compared with";
        else if (auto namespaceConflict = FindNamespaceConflict(destinationType, name))
        {
            conflict = std::move(namespaceConflict);
            inNamespace = true;
        }
        else if (const auto existing = m_destinations.find(key); existing != m_destinations.end())
            conflict = std::format("the port of {}", existing->second->GetSourceDescription());
        else if (const auto reserved = m_reserved_names.find(key); reserved != m_reserved_names.end())
            conflict = std::format("the name reserved for {}", reserved->second->m_identity);

        if (conflict)
        {
            if (inNamespace && converter.ComparesWithStock())
            {
                if (const auto* stock = m_destination_stock->Find(destinationType, name); stock && !CheckStockEquivalence(source, converter, *stock))
                {
                    m_equivalent_stock_names.emplace(&source, stock->m_name);
                    return std::nullopt;
                }
            }

            const auto privateName = PrivateAssetName(source) + converter.PrivateNameSuffix();
            if (privateName.size() > MAX_PRIVATE_GRAPH_NAME)
                return std::format(R"({} takes {}, and its private name "{}" is longer than {} characters)",
                                   DescribeAsset(source),
                                   *conflict,
                                   privateName,
                                   MAX_PRIVATE_GRAPH_NAME);

            auto names = std::make_shared<NameMapping>();
            names->m_asset_type = destinationType;
            names->m_identity = std::format("the private copy of {}", DescribeAsset(source));
            names->m_destination_names.emplace(XAssetInfoGeneric::NormalizeAssetName(name), privateName);
            if (auto error = ReserveNames(names, context))
                return std::format(R"({} takes {}, and its private name "{}" can't be used: {})", DescribeAsset(source), *conflict, privateName, *error);
            m_private_identities.emplace(&source, std::move(names));
        }
    }

    for (const auto& [childType, childName] : converter.NamedDependencies(source))
    {
        const auto* child = m_source_scope->Resolve(childType, childName);
        if (!child)
            continue;
        const auto* childConverter = FindAssetConverter(source.m_zone->m_game_id, m_zone->m_game_id, *child);
        if (!childConverter)
            continue;
        if (auto error = AssignPrivateIdentities(*child, *childConverter, graph, context))
            return error;
    }

    return std::nullopt;
}

std::optional<std::string>
    PortingState::CheckStockEquivalence(const XAssetInfoGeneric& source, const IAssetConverter& converter, const XAssetInfoGeneric& stock)
{
    if (const auto cached = m_stock_equivalence.find(&source); cached != m_stock_equivalence.end())
        return cached->second;

    std::optional<std::string> result;
    {
        Zone scratch(std::format("{}_equivalence", m_zone->m_name), 0, m_zone->m_game_id, m_zone->m_platform);
        AssetCreatorCollection creators(scratch);
        SearchPaths searchPaths;
        GdtLookup gdt;
        IObjLoader::GetObjLoaderForGame(scratch.m_game_id)->ConfigureCreatorCollection(creators, scratch, searchPaths, gdt);
        IgnoredAssetLookup ignored;
        AssetCreationContext scratchContext(scratch, &creators, &ignored);
        auto& scratchState = scratchContext.GetZoneAssetCreationState<PortingState>();
        scratchState.m_compared_sources = m_compared_sources;
        scratchState.m_compared_sources.emplace_back(&source);

        const auto names = scratchState.PortPrivate(*m_source_scope, *m_destination_stock, source.m_type, {source.m_name}, scratchContext);
        if (!names)
            result = std::format("the converted definition can't be built: {}", names.error());
        else
        {
            const auto* converted = scratch.m_pools.GetAsset(converter.GetDestinationAssetType(), names->front().second);
            if (!converted || converted->IsReference())
                result = "the conversion produced no definition to compare";
            else
            {
                const AssetLookup convertedLookup = [&scratch](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
                {
                    return scratch.m_pools.GetAssetOrAssetReference(type, name);
                };
                const AssetLookup stockLookup = [this](const asset_type_t type, const std::string& name)
                {
                    return m_destination_stock->Find(type, name);
                };
                result = converter.CompareWithStock(*converted, convertedLookup, stock, stockLookup);
            }
        }
    }

    m_stock_equivalence.emplace(&source, result);
    return result;
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::UseEquivalentStock(const XAssetInfoGeneric& source,
                                                                                const IAssetConverter& converter,
                                                                                const std::string& conflict,
                                                                                AssetCreationContext& context)
{
    auto stock = UseDestinationStock(
        converter.GetDestinationAssetType(),
        source.m_name,
        [this, &source, &converter](const XAssetInfoGeneric& stockAsset, const AssetLookup&)
        {
            return CheckStockEquivalence(source, converter, stockAsset);
        },
        context,
        StockUse::REFER);
    if (!stock)
        return Fail(std::format("Could not port {}: it would replace {}, and {}", DescribeAsset(source), conflict, stock.error()));

    m_equivalent_stock_names.insert_or_assign(&source, (*stock)->IsReference() ? (*stock)->m_name.substr(1) : (*stock)->m_name);
    return stock;
}

void PortingState::Inject(ZoneAssetCreationInjection& inject)
{
    m_zone = &inject.m_zone;
}

std::optional<std::string> PortingState::BeginPort(const SourceScope& sourceScope, const DestinationStock& destinationStock)
{
    assert(m_zone);

    if (m_complete)
        return std::format(R"(Porting into zone "{}" is already complete)", m_zone->m_name);

    if (!m_zone->IsValid())
        return std::format(R"(Zone "{}" is invalid: {})", m_zone->m_name, m_zone->InvalidationReason());

    if (!m_source_scope)
    {
        m_source_scope.emplace(sourceScope);
        m_destination_stock.emplace(destinationStock);
        return std::nullopt;
    }

    if (!m_source_scope->IsSameScope(sourceScope) || !m_destination_stock->IsSameStock(destinationStock))
    {
        Fail(std::format(R"(Zone "{}" is already ported from another source scope)", m_zone->m_name));
        return m_zone->InvalidationReason();
    }

    return std::nullopt;
}

std::unexpected<std::string> PortingState::Fail(std::string error)
{
    assert(m_zone);

    m_zone->Invalidate(error);
    con::error("{}", error);

    return std::unexpected(std::move(error));
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::Port(const SourceScope& sourceScope,
                                                                  const DestinationStock& destinationStock,
                                                                  const asset_type_t sourceAssetType,
                                                                  const std::string& sourceAssetName,
                                                                  AssetCreationContext& context)
{
    if (auto error = BeginPort(sourceScope, destinationStock))
        return std::unexpected(std::move(*error));

    const auto* source = sourceScope.Resolve(sourceAssetType, sourceAssetName);
    if (!source)
    {
        const auto* sourceGame = IGame::GetGameById(sourceScope.GetGame());
        return Fail(std::format(R"(Could not port {} {} "{}": no zone of the source scope contains it)",
                                sourceGame->GetShortName(),
                                sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                sourceAssetName));
    }

    return PortResolved(*source, source->m_name, nullptr, context);
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::Port(const SourceScope& sourceScope,
                                                                  const DestinationStock& destinationStock,
                                                                  const XAssetInfoGeneric& sourceAsset,
                                                                  AssetCreationContext& context)
{
    if (auto error = BeginPort(sourceScope, destinationStock))
        return std::unexpected(std::move(*error));

    if (!sourceAsset.m_zone || !sourceScope.Contains(*sourceAsset.m_zone))
        return Fail(std::format("Could not port {}: its zone is not part of the source scope", DescribeAsset(sourceAsset)));

    const auto* source = sourceScope.Resolve(sourceAsset);
    if (!source)
        return Fail(std::format("Could not port {}: no zone of the source scope contains the asset it references", DescribeAsset(sourceAsset)));

    return PortResolved(*source, source->m_name, nullptr, context);
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortAs(const SourceScope& sourceScope,
                                                                    const DestinationStock& destinationStock,
                                                                    const asset_type_t sourceAssetType,
                                                                    const std::string& sourceAssetName,
                                                                    const std::string& destinationAssetName,
                                                                    AssetCreationContext& context)
{
    if (auto error = BeginPort(sourceScope, destinationStock))
        return std::unexpected(std::move(*error));

    const auto* sourceGame = IGame::GetGameById(sourceScope.GetGame());
    const auto* source = sourceScope.Resolve(sourceAssetType, sourceAssetName);
    if (!source)
    {
        return Fail(std::format(R"(Could not port {} {} "{}": no zone of the source scope contains it)",
                                sourceGame->GetShortName(),
                                sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                sourceAssetName));
    }
    if (destinationAssetName.empty())
        return Fail(std::format("Could not port {} as an empty name", DescribeAsset(*source)));

    return PortResolved(*source, destinationAssetName, nullptr, context);
}

bool PortingState::TakesPrivateIdentity(const XAssetInfoGeneric& source) const
{
    if (m_private_identities.contains(&source) || m_equivalent_stock_names.contains(&source))
        return false;
    const auto* converter = FindAssetConverter(source.m_zone->m_game_id, m_zone->m_game_id, source);
    if (!converter || converter->IsMapOwned())
        return false;
    const auto publicName = converter->PublicDestinationName(source.m_name);
    if (FindConversion(source, publicName))
        return false;
    const auto key = std::make_pair(converter->GetDestinationAssetType(), XAssetInfoGeneric::NormalizeAssetName(publicName));
    if (IsPermittedSingleton(key, source))
        return false;
    return FindNamespaceConflict(converter->GetDestinationAssetType(), publicName).has_value();
}

std::expected<XAssetInfoGeneric*, std::string>
    PortingState::PortDependency(const XAssetInfoGeneric& sourceDependency, AssetCreationContext& context, const bool publicRequired)
{
    assert(m_source_scope && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceDependency);
    if (!source)
        return Fail(std::format("Could not port {}: no zone of the source scope contains the asset it references", DescribeAsset(sourceDependency)));

    if (const auto identity = m_private_identities.find(source); identity != m_private_identities.end())
        return PortResolved(*source, DestinationNameOf(*source), identity->second, context);
    if (!publicRequired && TakesPrivateIdentity(*source))
    {
        const auto* converter = FindAssetConverter(source->m_zone->m_game_id, m_zone->m_game_id, *source);
        return PortPrivateDependency(*source, converter->GetDestinationAssetType(), context);
    }
    return PortResolved(*source, source->m_name, nullptr, context);
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortIsolatedDependency(const XAssetInfoGeneric& sourceDependency,
                                                                                    const asset_type_t destinationAssetType,
                                                                                    const IsolationRule& rule,
                                                                                    AssetCreationContext& context)
{
    assert(m_source_scope && m_destination_stock && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceDependency);
    if (!source)
        return Fail(std::format("Could not port {}: no zone of the source scope contains the asset it references", DescribeAsset(sourceDependency)));

    const auto& name = source->m_name;
    const auto privateName = PrivateAssetName(*source, rule.m_kept_prefixes);
    for (const auto* candidate : {&name, &privateName})
    {
        if (const auto* conversion = FindConversion(*source, *candidate))
        {
            if (conversion->GetStatus() == Conversion::Status::FAILED)
                return std::unexpected(conversion->GetError());
            return PortResolved(*source, *candidate, conversion->GetNames(), context);
        }
    }

    const auto key = std::make_pair(destinationAssetType, XAssetInfoGeneric::NormalizeAssetName(name));
    auto conflict = FindNamespaceConflict(destinationAssetType, name);
    if (!conflict)
    {
        if (const auto existing = m_destinations.find(key); existing != m_destinations.end())
        {
            if (const auto* existingSource = existing->second->GetSource();
                !existing->second->GetNames() && existingSource && HaveEquivalentSourceContents(*source, *existingSource))
                return PortResolved(*source, name, nullptr, context);
            conflict = std::format("the port of {}", existing->second->GetSourceDescription());
        }
        else if (const auto reserved = m_reserved_names.find(key); reserved != m_reserved_names.end())
            conflict = std::format("the name reserved for {}", reserved->second->m_identity);
        else if (rule.m_resource_conflict)
            conflict = rule.m_resource_conflict(*source);
    }

    if (!conflict)
        return PortResolved(*source, name, nullptr, context);

    if (rule.m_stock_equivalence && m_destination_stock->Find(destinationAssetType, name))
    {
        auto stock = UseDestinationStock(
            destinationAssetType,
            name,
            [&rule, source](const XAssetInfoGeneric& stockAsset, const AssetLookup& lookup)
            {
                return rule.m_stock_equivalence(*source, stockAsset, lookup);
            },
            context,
            StockUse::REFER);
        if (stock)
        {
            m_equivalent_stock_names.insert_or_assign(source, (*stock)->IsReference() ? (*stock)->m_name.substr(1) : (*stock)->m_name);
            return stock;
        }
    }

    const auto* game = IGame::GetGameById(m_zone->m_game_id);
    if (privateName.size() > rule.m_max_name_length)
    {
        return Fail(std::format(R"(Could not port {}: its name would replace {}, and its private name "{}" is longer than the {} characters {} allows)",
                                DescribeAsset(*source),
                                *conflict,
                                privateName,
                                rule.m_max_name_length,
                                game->GetShortName()));
    }

    auto names = std::make_shared<NameMapping>();
    names->m_asset_type = destinationAssetType;
    names->m_identity = std::format("the private copy of {}", DescribeAsset(*source));
    names->m_destination_names.emplace(XAssetInfoGeneric::NormalizeAssetName(name), privateName);
    if (auto error = ReserveNames(names, context))
        return Fail(
            std::format(R"(Could not port {}: its name would replace {}, and its private name can't be used: {})", DescribeAsset(*source), *conflict, *error));

    return PortResolved(*source, privateName, names, context);
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortIsolatedNamedDependency(const asset_type_t sourceAssetType,
                                                                                         const std::string& sourceAssetName,
                                                                                         const asset_type_t destinationAssetType,
                                                                                         const IsolationRule& rule,
                                                                                         AssetCreationContext& context)
{
    assert(m_source_scope && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceAssetType, sourceAssetName);
    if (!source)
    {
        const auto* sourceGame = IGame::GetGameById(m_source_scope->GetGame());
        return std::unexpected(std::format(R"(no zone of the source scope contains {} {} "{}")",
                                           sourceGame->GetShortName(),
                                           sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                           sourceAssetName));
    }

    return PortIsolatedDependency(*source, destinationAssetType, rule, context);
}

std::expected<std::string, std::string> PortingState::PortNamedDependency(const asset_type_t sourceAssetType,
                                                                          const std::string& sourceAssetName,
                                                                          const asset_type_t destinationAssetType,
                                                                          const std::shared_ptr<const NameMapping>& names,
                                                                          AssetCreationContext& context,
                                                                          const bool publicRequired)
{
    assert(m_source_scope && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* sourceGame = IGame::GetGameById(m_source_scope->GetGame());
    const auto* source = m_source_scope->Resolve(sourceAssetType, sourceAssetName);
    if (!source)
    {
        return std::unexpected(std::format(R"(no zone of the source scope contains {} {} "{}")",
                                           sourceGame->GetShortName(),
                                           sourceGame->GetAssetTypeName(sourceAssetType).value_or("unknown"),
                                           sourceAssetName));
    }

    const auto* converter = FindAssetConverter(source->m_zone->m_game_id, m_zone->m_game_id, *source);
    if (converter && converter->GetDestinationAssetType() != destinationAssetType)
        return std::unexpected(std::format("{} would be ported to an asset of another type", DescribeAsset(*source)));

    std::shared_ptr<const NameMapping> mapping;
    auto destinationName = source->m_name;
    if (names && names->m_asset_type == destinationAssetType)
    {
        if (auto mapped = names->DestinationNameOf(source->m_name))
        {
            mapping = names;
            destinationName = std::move(*mapped);
        }
    }
    if (!mapping)
    {
        if (const auto identity = m_private_identities.find(source); identity != m_private_identities.end())
        {
            mapping = identity->second;
            destinationName = *mapping->DestinationNameOf(source->m_name);
        }
    }

    if (const auto* conversion = FindConversion(*source, destinationName))
    {
        if (conversion->GetStatus() == Conversion::Status::FAILED)
            return std::unexpected(conversion->GetError());

        return conversion->GetDestinationName();
    }

    if (!mapping && !publicRequired && TakesPrivateIdentity(*source))
    {
        auto ported = PortPrivateDependency(*source, destinationAssetType, context);
        if (!ported)
            return std::unexpected(std::move(ported).error());
        return (*ported)->IsReference() ? (*ported)->m_name.substr(1) : (*ported)->m_name;
    }

    auto result = PortResolved(*source, destinationName, mapping, context);
    if (!result)
        return std::unexpected(std::move(result).error());

    if ((*result)->IsReference())
        return (*result)->m_name.substr(1);
    return (*result)->m_name;
}

namespace
{
    constexpr auto MAP_NAME_LENGTH = 48uz;

    std::string BspName(const std::string& mapName)
    {
        return std::format("maps/mp/{}.d3dbsp", mapName);
    }

    std::optional<std::string> CheckMapName(const std::string& mapName)
    {
        if (mapName.empty())
            return "a map name is empty";
        if (mapName.size() > MAP_NAME_LENGTH)
            return std::format(R"(the map name "{}" is longer than the {} characters a map name may have)", mapName, MAP_NAME_LENGTH);
        if (mapName.find_first_of("/\\.") != std::string::npos)
            return std::format(R"(the map name "{}" contains a path separator or a dot)", mapName);

        return std::nullopt;
    }
} // namespace

std::optional<std::string> PortingState::RenameMap(const std::string& sourceMapName, const std::string& destinationMapName)
{
    if (auto error = CheckMapName(sourceMapName))
        return std::format("Could not rename map: {}", *error);
    if (auto error = CheckMapName(destinationMapName))
        return std::format("Could not rename map: {}", *error);

    const auto sourceName = XAssetInfoGeneric::NormalizeAssetName(BspName(sourceMapName));
    const auto destinationName = BspName(destinationMapName);
    if (const auto existing = m_map_destination_names.find(sourceName); existing != m_map_destination_names.end())
    {
        if (XAssetInfoGeneric::NormalizeAssetName(existing->second) == XAssetInfoGeneric::NormalizeAssetName(destinationName))
            return std::nullopt;
        return std::format(R"(Could not rename map "{}" to "{}": it is already renamed to "{}")", sourceMapName, destinationMapName, existing->second);
    }

    for (const auto& [key, conversion] : m_conversions_by_source)
    {
        if (conversion->GetSource() && XAssetInfoGeneric::NormalizeAssetName(conversion->GetSource()->m_name) == sourceName)
            return std::format(
                R"(Could not rename map "{}" to "{}": {} was already ported)", sourceMapName, destinationMapName, conversion->GetSourceDescription());
    }

    m_map_destination_names.emplace(sourceName, destinationName);
    return std::nullopt;
}

std::string PortingState::MapOwnedDestinationName(const std::string& sourceAssetName) const
{
    const auto normalized = XAssetInfoGeneric::NormalizeAssetName(sourceAssetName);
    if (const auto renamed = m_map_destination_names.find(normalized); renamed != m_map_destination_names.end())
        return renamed->second;

    constexpr auto BSP_PREFIX = std::string_view("maps/mp/");
    constexpr auto BSP_SUFFIX = std::string_view(".d3dbsp");
    if (!normalized.ends_with(".gsc"))
    {
        for (const auto& [sourceBsp, destinationBsp] : m_map_destination_names)
        {
            if (sourceBsp.substr(BSP_PREFIX.size(), sourceBsp.size() - BSP_PREFIX.size() - BSP_SUFFIX.size()) == normalized)
                return destinationBsp.substr(BSP_PREFIX.size(), destinationBsp.size() - BSP_PREFIX.size() - BSP_SUFFIX.size());
        }
        return sourceAssetName;
    }
    for (const auto& [sourceBsp, destinationBsp] : m_map_destination_names)
    {
        const auto sourceMap = sourceBsp.substr(BSP_PREFIX.size(), sourceBsp.size() - BSP_PREFIX.size() - BSP_SUFFIX.size());
        const auto destinationMap = destinationBsp.substr(BSP_PREFIX.size(), destinationBsp.size() - BSP_PREFIX.size() - BSP_SUFFIX.size());
        for (const auto directory : {std::string_view("maps/mp/"), std::string_view("maps/createart/"), std::string_view("maps/createfx/")})
        {
            const auto prefix = std::string(directory) + sourceMap;
            if (!normalized.starts_with(prefix))
                continue;
            const auto rest = normalized.substr(prefix.size());
            if (rest == ".gsc" || rest.starts_with('_'))
                return std::string(directory) + destinationMap + rest;
        }
    }
    return sourceAssetName;
}

std::optional<std::string> PortingState::ReserveNames(const std::shared_ptr<const NameMapping>& names, AssetCreationContext& context)
{
    class ReservedName final : public IAssetCreator
    {
    public:
        explicit ReservedName(const asset_type_t assetType)
            : m_asset_type(assetType)
        {
        }

        [[nodiscard]] std::optional<asset_type_t> GetHandlingAssetType() const override
        {
            return m_asset_type;
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext&) override
        {
            con::error(R"("{}" is reserved and never created)", assetName);
            return AssetCreationResult::Failure();
        }

    private:
        asset_type_t m_asset_type;
    };

    assert(names && m_destination_stock && !m_complete);

    const auto* game = IGame::GetGameById(m_zone->m_game_id);
    const auto typeName = game->GetAssetTypeName(names->m_asset_type).value_or("unknown");

    std::vector<std::pair<std::string, bool>> requested;
    for (const auto& name : names->m_destination_names | std::views::values)
        requested.emplace_back(name, false);
    for (const auto& name : names->m_reserved_names)
        requested.emplace_back(name, true);

    for (const auto& [name, reservedOnly] : requested)
    {
        const auto key = std::make_pair(names->m_asset_type, XAssetInfoGeneric::NormalizeAssetName(name));
        const auto destination = std::format(R"({} {} "{}")", game->GetShortName(), typeName, name);

        if (const auto reserved = m_reserved_names.find(key); reserved != m_reserved_names.end())
        {
            if (reserved->second->m_identity != names->m_identity)
                return std::format("{} is reserved for {}", destination, reserved->second->m_identity);
            continue;
        }

        if (const auto existing = m_destinations.find(key); existing != m_destinations.end())
        {
            const auto keepsName = !reservedOnly && names->m_destination_names.contains(key.second) && !existing->second->GetNames();
            if (!keepsName)
                return std::format("{} is already the port of {}", destination, existing->second->GetSourceDescription());
            continue;
        }

        if (const auto stock = m_destination_stock->FindInNamespace(names->m_asset_type, name); !stock.empty())
            return std::format("the destination stock already has {}, in {}", destination, DescribeAsset(*stock.front()));

        if (m_zone->m_pools.GetAssetOrAssetReference(names->m_asset_type, name))
            return std::format(R"(zone "{}" already contains {})", m_zone->m_name, destination);

        if (reservedOnly)
        {
            auto creator = std::make_unique<ReservedName>(names->m_asset_type);
            if (context.ReserveAsset(names->m_asset_type, name, *creator) != AssetReservationResult::RESERVED)
                return std::format("{} can't be reserved", destination);
            m_name_reservations.emplace_back(std::move(creator));
        }
    }

    for (const auto& [name, reservedOnly] : requested)
        m_reserved_names.try_emplace(std::make_pair(names->m_asset_type, XAssetInfoGeneric::NormalizeAssetName(name)), names);

    return std::nullopt;
}

bool PortingState::IsPortedUnderAnotherName(const XAssetInfoGeneric& source, const std::string& destinationName) const
{
    const auto normalized = XAssetInfoGeneric::NormalizeAssetName(destinationName);
    for (auto conversion = m_conversions_by_source.lower_bound(std::make_pair(&source, std::string()));
         conversion != m_conversions_by_source.end() && conversion->first.first == &source;
         ++conversion)
    {
        if (conversion->first.second != normalized)
            return true;
    }

    return false;
}

Conversion* PortingState::FindConversion(const XAssetInfoGeneric& source, const std::string& destinationName) const
{
    const auto conversion = m_conversions_by_source.find(std::make_pair(&source, XAssetInfoGeneric::NormalizeAssetName(destinationName)));
    return conversion != m_conversions_by_source.end() ? conversion->second : nullptr;
}

std::optional<std::string> PortingState::FindNamespaceConflict(const asset_type_t assetType, const std::string& assetName) const
{
    const auto existing = m_destination_stock->FindInNamespace(assetType, assetName);
    if (existing.empty())
        return std::nullopt;

    return std::format("{}, which the destination namespace loads under that name", DescribeAsset(*existing.front()));
}

std::expected<std::vector<std::uint8_t>, std::string> PortingState::ReadSourceResource(const std::string& path) const
{
    assert(m_source_scope && !m_complete);
    return m_source_scope->ReadResource(path);
}

std::expected<const XAssetInfoGeneric*, std::string> PortingState::ResolveSource(const XAssetInfoGeneric& sourceAsset) const
{
    assert(m_source_scope && !m_complete);

    const auto* source = m_source_scope->Resolve(sourceAsset);
    if (!source)
        return std::unexpected(std::format("no zone of the source scope contains {}", DescribeAsset(sourceAsset)));

    return source;
}

const XAssetInfoGeneric* PortingState::FindSource(const asset_type_t assetType, const std::string& assetName) const
{
    assert(m_source_scope && !m_complete);
    return m_source_scope->Resolve(assetType, assetName);
}

const std::vector<const Zone*>& PortingState::GetSourceZones() const
{
    assert(m_source_scope && !m_complete);
    return m_source_scope->GetZones();
}

const DestinationStock& PortingState::GetDestinationStock() const
{
    assert(m_destination_stock && !m_complete);
    return *m_destination_stock;
}

std::optional<std::pair<unsigned, std::string>>
    PortingState::NarrowDestination(const std::string& property, const unsigned allowed, const std::string& requirer)
{
    assert(m_destination_stock && !m_complete);

    const auto existing = m_destination_properties.find(property);
    if (existing == m_destination_properties.end())
    {
        m_destination_properties.emplace(property, std::make_pair(allowed, requirer));
        return std::nullopt;
    }

    const auto narrowed = existing->second.first & allowed;
    if (narrowed == 0)
        return existing->second;
    if (narrowed != existing->second.first)
        existing->second = std::make_pair(narrowed, requirer);
    return std::nullopt;
}

std::optional<std::pair<unsigned, std::string>> PortingState::DestinationProperty(const std::string& property) const
{
    assert(m_destination_stock && !m_complete);

    const auto existing = m_destination_properties.find(property);
    if (existing == m_destination_properties.end())
        return std::nullopt;
    return existing->second;
}

std::expected<XAssetInfoGeneric*, std::string>
    PortingState::UseDestinationStock(const asset_type_t assetType,
                                      const std::string& assetName,
                                      const std::function<std::optional<std::string>(const XAssetInfoGeneric&, const AssetLookup&)>& check,
                                      AssetCreationContext& context,
                                      const StockUse use)
{
    assert(m_destination_stock && !m_complete);

    const auto* game = IGame::GetGameById(m_zone->m_game_id);
    const auto* stockAsset = m_destination_stock->Find(assetType, assetName);
    if (!stockAsset)
    {
        return std::unexpected(std::format(
            R"(no zone of the destination stock contains {} {} "{}")", game->GetShortName(), game->GetAssetTypeName(assetType).value_or("unknown"), assetName));
    }

    const AssetLookup lookup = [this](const asset_type_t type, const std::string& name)
    {
        return m_destination_stock->Find(type, name);
    };

    if (auto error = check(*stockAsset, lookup))
        return std::unexpected(std::format("{} can't be used: {}", DescribeAsset(*stockAsset), *error));

    if (use == StockUse::COPY)
        return AddStockAsset(*stockAsset, context);

    auto* reference = context.LoadReferenceDependencyGeneric(assetType, stockAsset->m_name);
    if (!reference)
        return std::unexpected(std::format(R"(a reference to {} could not be added to zone "{}")", DescribeAsset(*stockAsset), m_zone->m_name));
    if (!reference->IsReference())
        return std::unexpected(
            std::format(R"(zone "{}" already contains an asset in place of the reference to {})", m_zone->m_name, DescribeAsset(*stockAsset)));

    return reference;
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::AddStockAsset(const XAssetInfoGeneric& stockAsset, AssetCreationContext& context)
{
    class StockAssetRegistration final : public GenericAssetRegistration
    {
    public:
        explicit StockAssetRegistration(const XAssetInfoGeneric& stockAsset)
            : GenericAssetRegistration(stockAsset.m_type, stockAsset.m_name, stockAsset.m_ptr)
        {
        }
    };

    if (auto* existing = m_zone->m_pools.GetAssetOrAssetReference(stockAsset.m_type, stockAsset.m_name))
    {
        if (HaveSameStockContents(m_zone->m_game_id, *existing, stockAsset))
            return existing;

        return std::unexpected(std::format(R"(zone "{}" already contains another asset in place of {})", m_zone->m_name, DescribeAsset(stockAsset)));
    }

    if (!stockAsset.m_used_script_strings.empty() || !stockAsset.m_indirect_asset_references.empty())
        return std::unexpected(
            std::format("{} uses script strings or indirect asset references, which stock assets can't bring along", DescribeAsset(stockAsset)));

    StockAssetRegistration registration(stockAsset);
    for (const auto* dependency : stockAsset.m_dependencies)
    {
        const auto* stockDependency = dependency;
        if (dependency->IsReference() || !dependency->m_zone || !m_destination_stock->Contains(*dependency->m_zone))
            stockDependency = m_destination_stock->Find(dependency->m_type, dependency->IsReference() ? dependency->m_name.substr(1) : dependency->m_name);

        if (!stockDependency)
            return std::unexpected(
                std::format("{} depends on {}, which no zone of the destination stock contains", DescribeAsset(stockAsset), DescribeAsset(*dependency)));

        auto addedDependency = AddStockAsset(*stockDependency, context);
        if (!addedDependency)
            return addedDependency;

        registration.AddDependency(*addedDependency);
    }

    auto* added = context.AddAssetGeneric(std::move(registration));
    if (!added)
        return std::unexpected(std::format(R"({} could not be added to zone "{}")", DescribeAsset(stockAsset), m_zone->m_name));

    added->m_zone = stockAsset.m_zone;
    return added;
}

std::optional<std::string> PortingState::ReserveOutput(const XAssetInfoGeneric& source,
                                                       const std::string& destinationName,
                                                       const asset_type_t assetType,
                                                       const std::string& assetName,
                                                       AssetCreationContext& context)
{
    assert(m_source_scope && !m_complete);

    auto* owner = FindConversion(source, destinationName);
    assert(owner && owner->GetStatus() == Conversion::Status::CONVERTING);

    const auto* destinationGame = IGame::GetGameById(m_zone->m_game_id);
    const auto destination =
        std::format(R"({} {} "{}")", destinationGame->GetShortName(), destinationGame->GetAssetTypeName(assetType).value_or("unknown"), assetName);

    auto key = std::make_pair(assetType, XAssetInfoGeneric::NormalizeAssetName(assetName));
    if (const auto existing = m_destinations.find(key); existing != m_destinations.end())
        return std::format("{} is already the port of {}", destination, existing->second->GetSourceDescription());
    if (const auto reserved = m_reserved_names.find(key); reserved != m_reserved_names.end())
        return std::format("{} is reserved for {}", destination, reserved->second->m_identity);
    if (auto conflict = FindNamespaceConflict(assetType, assetName))
        return std::format("{} would replace {}", destination, *conflict);

    auto output = std::make_unique<ConversionOutput>(*owner, assetType);
    switch (context.ReserveAsset(assetType, assetName, *output))
    {
    case AssetReservationResult::RESERVED:
        break;

    case AssetReservationResult::ALREADY_EXISTS:
        return std::format(R"(zone "{}" already contains {})", m_zone->m_name, destination);

    case AssetReservationResult::IGNORED:
        return std::format(R"({} is ignored by zone "{}")", destination, m_zone->m_name);

    case AssetReservationResult::ALREADY_RESERVED:
        return std::format("{} is reserved by another creator", destination);
    }

    m_destinations.emplace(key, owner);
    m_outputs.emplace(std::move(key), std::move(output));
    return std::nullopt;
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::AddOutput(const XAssetInfoGeneric& source,
                                                                       const std::string& destinationName,
                                                                       const asset_type_t assetType,
                                                                       const std::string& assetName,
                                                                       GenericAssetRegistration registration,
                                                                       AssetCreationContext& context)
{
    assert(m_source_scope && !m_complete);

    const auto* owner = FindConversion(source, destinationName);
    assert(owner);

    const auto output = m_outputs.find(std::make_pair(assetType, XAssetInfoGeneric::NormalizeAssetName(assetName)));
    if (output == m_outputs.end() || &output->second->GetOwner() != owner)
        return std::unexpected(std::format(R"("{}" was not reserved for it)", assetName));

    if (output->second->GetResult())
        return std::unexpected(std::format(R"("{}" was already added)", assetName));

    output->second->SetRegistration(std::move(registration));

    auto* result = context.LoadDependencyGeneric(assetType, assetName);
    if (!result || result != output->second->GetResult())
        return std::unexpected(std::format(R"("{}" could not be added to zone "{}")", assetName, m_zone->m_name));

    return result;
}

void PortingState::Complete()
{
    m_complete = true;
    m_expected_names.clear();
    m_planned_sources_only = false;
    for (auto& conversion : m_conversions)
        conversion->ReleaseSource();
    m_outputs.clear();
    m_conversions_by_source.clear();
    m_reserved_names.clear();
    m_source_scope.reset();
    m_destination_stock.reset();
}

bool PortingState::IsComplete() const
{
    return m_complete;
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortRole(const SourceScope& sourceScope,
                                                                      const DestinationStock& destinationStock,
                                                                      const std::string& sourceAssetName,
                                                                      const AssetRole& role,
                                                                      AssetCreationContext& context)
{
    if (auto error = BeginPort(sourceScope, destinationStock))
        return std::unexpected(std::move(*error));

    const auto* source = sourceScope.Resolve(role.m_source_type, sourceAssetName);
    if (!source)
    {
        const auto* sourceGame = IGame::GetGameById(sourceScope.GetGame());
        return Fail(std::format(R"(Could not port {} {} "{}" as {}: no zone of the source scope contains it)",
                                sourceGame->GetShortName(),
                                sourceGame->GetAssetTypeName(role.m_source_type).value_or("unknown"),
                                sourceAssetName,
                                role.m_name));
    }

    return PortRoleResolved(*source, role, context);
}

std::expected<XAssetInfoGeneric*, std::string>
    PortingState::PortRoleDependency(const XAssetInfoGeneric& sourceDependency, const AssetRole& role, AssetCreationContext& context)
{
    assert(m_source_scope && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceDependency);
    if (!source)
        return Fail(std::format("Could not port {}: no zone of the source scope contains the asset it references", DescribeAsset(sourceDependency)));

    return PortRoleResolved(*source, role, context);
}

std::expected<XAssetInfoGeneric*, std::string>
    PortingState::PortRoleResolved(const XAssetInfoGeneric& source, const AssetRole& role, AssetCreationContext& context)
{
    assert(role.m_converter && !role.m_name.empty());

    if (source.m_type != role.m_source_type)
        return Fail(std::format("Could not port {} as {}: the role converts another asset type", DescribeAsset(source), role.m_name));

    return PortResolved(source, PrivateAssetName(source, {}, role.m_name), nullptr, context, role.m_converter);
}

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortResolved(const XAssetInfoGeneric& source,
                                                                          const std::string& requestedName,
                                                                          const std::shared_ptr<const NameMapping>& names,
                                                                          AssetCreationContext& context,
                                                                          const IAssetConverter* roleConverter)
{
    const auto* requestedConverter = roleConverter ? roleConverter : FindAssetConverter(source.m_zone->m_game_id, m_zone->m_game_id, source);
    const auto destinationName = names || !requestedConverter || requestedName != source.m_name ? requestedName
                                 : requestedConverter->IsMapOwned()                             ? MapOwnedDestinationName(source.m_name)
                                                                                                : requestedConverter->PublicDestinationName(source.m_name);
    if (const auto expected = m_expected_names.find(&source); expected != m_expected_names.end())
    {
        if (!expected->second.contains(XAssetInfoGeneric::NormalizeAssetName(destinationName)))
        {
            std::string planned;
            for (const auto& name : expected->second)
                planned += std::format(R"({}"{}")", planned.empty() ? "" : ", ", name);
            return Fail(std::format(R"(Could not port {} as "{}": the conversion plan gives it {})",
                                    DescribeAsset(source),
                                    destinationName,
                                    planned.empty() ? "no destination name of its own" : std::format("the destination names {}", planned)));
        }
    }
    else if (m_planned_sources_only)
        return Fail(std::format(R"(Could not port {} as "{}": the conversion plan doesn't reach it)", DescribeAsset(source), destinationName));

    if (const auto* existingConversion = FindConversion(source, destinationName))
    {
        const auto& conversion = *existingConversion;
        switch (conversion.GetStatus())
        {
        case Conversion::Status::CONVERTED:
            return conversion.GetResult();

        case Conversion::Status::FAILED:
            return std::unexpected(conversion.GetError());

        default:
            return Fail(std::format("Could not port {}: it was requested again while it is being converted", conversion.GetSourceDescription()));
        }
    }

    const auto* destinationGame = IGame::GetGameById(m_zone->m_game_id);
    const auto* converter = requestedConverter;
    if (!converter)
        return Fail(std::format("Could not port {}: there is no conversion to {}", DescribeAsset(source), destinationGame->GetShortName()));

    const auto destinationType = converter->GetDestinationAssetType();
    const auto destinationTypeName = destinationGame->GetAssetTypeName(destinationType).value_or("unknown");

    auto destinationKey = std::make_pair(destinationType, XAssetInfoGeneric::NormalizeAssetName(destinationName));
    if (const auto existingDestination = m_destinations.find(destinationKey); existingDestination != m_destinations.end())
    {
        auto* equivalent = const_cast<Conversion*>(existingDestination->second);
        if (const auto* equivalentSource = equivalent->GetSource();
            !equivalent->GetNames() && !names && equivalentSource && HaveEquivalentSourceContents(source, *equivalentSource))
        {
            m_conversions_by_source.emplace(std::make_pair(&source, destinationKey.second), equivalent);
            if (equivalent->GetStatus() == Conversion::Status::CONVERTED)
                return equivalent->GetResult();
            if (equivalent->GetStatus() == Conversion::Status::FAILED)
                return std::unexpected(equivalent->GetError());
            return Fail(std::format(
                "Could not port {}: it was requested again while {} is being converted", DescribeAsset(source), equivalent->GetSourceDescription()));
        }

        return Fail(std::format(R"(Could not port {}: {} {} "{}" is already the port of {})",
                                DescribeAsset(source),
                                destinationGame->GetShortName(),
                                destinationTypeName,
                                destinationName,
                                existingDestination->second->GetSourceDescription()));
    }

    if (const auto reserved = m_reserved_names.find(destinationKey);
        reserved != m_reserved_names.end() && (!names || names->m_identity != reserved->second->m_identity))
    {
        return Fail(std::format(R"(Could not port {}: {} {} "{}" is reserved for {})",
                                DescribeAsset(source),
                                destinationGame->GetShortName(),
                                destinationTypeName,
                                destinationName,
                                reserved->second->m_identity));
    }

    if ((!names || !names->DestinationNameOf(source.m_name)) && !IsPermittedSingleton(destinationKey, source))
    {
        if (auto conflict = FindNamespaceConflict(destinationType, destinationName))
        {
            if (converter->ComparesWithStock()
                && XAssetInfoGeneric::NormalizeAssetName(destinationName) == XAssetInfoGeneric::NormalizeAssetName(source.m_name))
                return UseEquivalentStock(source, *converter, *conflict, context);
            return Fail(std::format("Could not port {}: it would replace {}", DescribeAsset(source), *conflict));
        }
    }

    auto conversion = std::make_unique<Conversion>(*this, source, *converter, destinationName, names, *m_zone);

    switch (context.ReserveAsset(destinationType, destinationName, *conversion))
    {
    case AssetReservationResult::RESERVED:
        break;

    case AssetReservationResult::ALREADY_EXISTS:
        return Fail(std::format(
            R"(Could not port {}: zone "{}" already contains {} "{}")", DescribeAsset(source), m_zone->m_name, destinationTypeName, destinationName));

    case AssetReservationResult::IGNORED:
        return Fail(
            std::format(R"(Could not port {}: {} "{}" is ignored by zone "{}")", DescribeAsset(source), destinationTypeName, destinationName, m_zone->m_name));

    case AssetReservationResult::ALREADY_RESERVED:
        return Fail(std::format(R"(Could not port {}: {} "{}" is reserved by another creator)", DescribeAsset(source), destinationTypeName, destinationName));
    }

    auto* conversionPtr = conversion.get();
    m_conversions_by_source.emplace(std::make_pair(&source, XAssetInfoGeneric::NormalizeAssetName(destinationName)), conversionPtr);
    m_conversions.emplace_back(std::move(conversion));
    m_destinations.emplace(std::move(destinationKey), conversionPtr);

    auto* result = context.LoadDependencyGeneric(destinationType, destinationName);
    if (!result)
        conversionPtr->Fail(std::format(R"(Could not port {}: {} "{}" was not created)", DescribeAsset(source), destinationTypeName, destinationName));

    assert(conversionPtr->GetStatus() == Conversion::Status::CONVERTED || conversionPtr->GetStatus() == Conversion::Status::FAILED);

    if (!result)
        return std::unexpected(conversionPtr->GetError());

    return result;
}

std::optional<std::string> PortingState::RequireCapability(const RuntimeCapability capability, const asset_type_t assetType, const std::string& assetName)
{
    if (!GetDestinationStock().HasCapability(capability))
        return std::format("it requires the {} capability, which the destination doesn't provide", RuntimeCapabilityName(capability));
    const auto known =
        std::ranges::any_of(m_runtime_requirements,
                            [&](const RuntimeRequirement& requirement)
                            {
                                return requirement.m_capability == capability && requirement.m_asset_type == assetType && requirement.m_asset_name == assetName;
                            });
    if (!known)
        m_runtime_requirements.emplace_back(RuntimeRequirement{capability, assetType, assetName});
    return std::nullopt;
}

const std::vector<RuntimeRequirement>& PortingState::GetRuntimeRequirements() const
{
    return m_runtime_requirements;
}

void PortingState::PermitMapOwnedSingleton(const asset_type_t destinationAssetType, const std::string& assetName)
{
    auto key = std::make_pair(destinationAssetType, XAssetInfoGeneric::NormalizeAssetName(assetName));
    if (std::ranges::find(m_map_singletons, key) == m_map_singletons.end())
        m_map_singletons.emplace_back(std::move(key));
}

bool PortingState::IsPermittedSingleton(const std::pair<asset_type_t, std::string>& destinationKey, const XAssetInfoGeneric& source) const
{
    return m_source_scope && source.m_zone == &m_source_scope->GetPrimaryZone()
           && std::ranges::find(m_map_singletons, destinationKey) != m_map_singletons.end();
}

void PortingState::RecordSourceUse(const XAssetInfoGeneric& source, const std::string& destinationName)
{
    m_source_uses.try_emplace(&source, destinationName);
}

std::vector<std::string> PortingState::ConvertedDestinations(const asset_type_t sourceAssetType) const
{
    std::vector<std::string> destinations;
    for (const auto& conversion : m_conversions)
    {
        if (conversion->GetStatus() == Conversion::Status::CONVERTED && conversion->GetSource() && conversion->GetSource()->m_type == sourceAssetType)
            destinations.emplace_back(conversion->GetDestinationName());
    }
    return destinations;
}

std::optional<SourceOutcome> PortingState::OutcomeOf(const XAssetInfoGeneric& source) const
{
    for (auto conversion = m_conversions_by_source.lower_bound(std::make_pair(&source, std::string()));
         conversion != m_conversions_by_source.end() && conversion->first.first == &source;
         ++conversion)
    {
        switch (conversion->second->GetStatus())
        {
        case Conversion::Status::CONVERTED:
            return SourceOutcome{SourceOutcome::Kind::CONVERTED, conversion->second->GetDestinationName(), {}};
        case Conversion::Status::FAILED:
            return SourceOutcome{SourceOutcome::Kind::FAILED, conversion->second->GetDestinationName(), conversion->second->GetError()};
        default:
            break;
        }
    }
    if (const auto equivalent = m_equivalent_stock_names.find(&source); equivalent != m_equivalent_stock_names.end())
        return SourceOutcome{SourceOutcome::Kind::STOCK, equivalent->second, {}};
    if (const auto use = m_source_uses.find(&source); use != m_source_uses.end())
        return SourceOutcome{SourceOutcome::Kind::USED, use->second, {}};
    return std::nullopt;
}
