#include "PortingState.h"

#include "StockEquivalence.h"
#include "Utils/Logging/Log.h"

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

const XAssetInfoGeneric& Conversion::GetSource() const
{
    return *m_identity_source;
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

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortDependency(const XAssetInfoGeneric& sourceDependency, AssetCreationContext& context)
{
    assert(m_source_scope && !m_complete);

    if (!m_zone->IsValid())
        return std::unexpected(m_zone->InvalidationReason());

    const auto* source = m_source_scope->Resolve(sourceDependency);
    if (!source)
        return Fail(std::format("Could not port {}: no zone of the source scope contains the asset it references", DescribeAsset(sourceDependency)));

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
            if (!existing->second->GetNames() && HaveEquivalentSourceContents(*source, existing->second->GetSource()))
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
            return stock;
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

std::expected<std::string, std::string> PortingState::PortNamedDependency(const asset_type_t sourceAssetType,
                                                                          const std::string& sourceAssetName,
                                                                          const asset_type_t destinationAssetType,
                                                                          const std::shared_ptr<const NameMapping>& names,
                                                                          AssetCreationContext& context)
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

    const auto* converter = FindAssetConverter(source->m_zone->m_game_id, m_zone->m_game_id, source->m_type);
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

    if (const auto* conversion = FindConversion(*source, destinationName))
    {
        if (conversion->GetStatus() == Conversion::Status::FAILED)
            return std::unexpected(conversion->GetError());

        return conversion->GetDestinationName();
    }

    auto result = PortResolved(*source, destinationName, mapping, context);
    if (!result)
        return std::unexpected(std::move(result).error());

    return (*result)->m_name;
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

std::expected<XAssetInfoGeneric*, std::string> PortingState::PortResolved(const XAssetInfoGeneric& source,
                                                                          const std::string& destinationName,
                                                                          const std::shared_ptr<const NameMapping>& names,
                                                                          AssetCreationContext& context)
{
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
    const auto* converter = FindAssetConverter(source.m_zone->m_game_id, m_zone->m_game_id, source.m_type);
    if (!converter)
        return Fail(std::format("Could not port {}: there is no conversion to {}", DescribeAsset(source), destinationGame->GetShortName()));

    const auto destinationType = converter->GetDestinationAssetType();
    const auto destinationTypeName = destinationGame->GetAssetTypeName(destinationType).value_or("unknown");

    auto destinationKey = std::make_pair(destinationType, XAssetInfoGeneric::NormalizeAssetName(destinationName));
    if (const auto existingDestination = m_destinations.find(destinationKey); existingDestination != m_destinations.end())
    {
        auto* equivalent = const_cast<Conversion*>(existingDestination->second);
        if (!equivalent->GetNames() && !names && HaveEquivalentSourceContents(source, equivalent->GetSource()))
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

    if (!names || !names->DestinationNameOf(source.m_name))
    {
        if (auto conflict = FindNamespaceConflict(destinationType, destinationName))
            return Fail(std::format("Could not port {}: it would replace {}", DescribeAsset(source), *conflict));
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
