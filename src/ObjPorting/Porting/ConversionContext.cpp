#include "ConversionContext.h"

#include "Asset/GeneratedResources.h"
#include "PortingState.h"

#include <algorithm>
#include <format>
#include <utility>

using namespace porting;

ConversionContext::ConversionContext(PortingState& state,
                                     const XAssetInfoGeneric& source,
                                     const std::string& destinationName,
                                     const std::shared_ptr<const NameMapping>& names,
                                     AssetCreationContext& context,
                                     Zone& destinationZone)
    : m_state(state),
      m_source(source),
      m_destination_name(destinationName),
      m_names(names),
      m_context(context),
      m_destination_zone(destinationZone)
{
}

const std::string& ConversionContext::GetDestinationName() const
{
    return m_destination_name;
}

AssetCreationContext& ConversionContext::GetCreationContext() const
{
    return m_context;
}

Zone& ConversionContext::GetDestinationZone() const
{
    return m_destination_zone;
}

MemoryManager& ConversionContext::GetMemory() const
{
    return m_destination_zone.Memory();
}

std::expected<std::vector<std::uint8_t>, std::string> ConversionContext::ReadSourceResource(const std::string& path) const
{
    return m_state.ReadSourceResource(path);
}

std::optional<std::vector<std::uint8_t>> ConversionContext::ReadDestinationStockResource(const std::string& path) const
{
    return m_state.GetDestinationStock().ReadResource(path);
}

std::optional<std::string> ConversionContext::AddDestinationResource(const std::string& path, std::vector<std::uint8_t> data) const
{
    return m_context.GetZoneAssetCreationState<GeneratedResources>().Add(path, std::move(data));
}

const std::vector<std::uint8_t>* ConversionContext::FindDestinationResource(const std::string& path) const
{
    return m_context.GetZoneAssetCreationState<GeneratedResources>().Get(path);
}

AssetLookup ConversionContext::SourceLookup() const
{
    return [this](const asset_type_t assetType, const std::string& assetName)
    {
        return m_state.FindSource(assetType, assetName);
    };
}

std::optional<std::string> ConversionContext::ReserveOutput(const asset_type_t assetType, const std::string& assetName) const
{
    return m_state.ReserveOutput(m_source, m_destination_name, assetType, assetName, m_context);
}

std::expected<XAssetInfoGeneric*, std::string>
    ConversionContext::AddOutput(const asset_type_t assetType, const std::string& assetName, GenericAssetRegistration registration) const
{
    return m_state.AddOutput(m_source, m_destination_name, assetType, assetName, std::move(registration), m_context);
}

std::string ConversionContext::MapOwnedDestinationName(const std::string& sourceAssetName) const
{
    return m_state.MapOwnedDestinationName(sourceAssetName);
}

bool ConversionContext::IsMapOwnedSingleton(const asset_type_t destinationAssetType) const
{
    return m_state.IsPermittedSingleton(std::make_pair(destinationAssetType, XAssetInfoGeneric::NormalizeAssetName(m_destination_name)), m_source);
}

void ConversionContext::RecordSourceUse(const XAssetInfoGeneric& source, const std::string& destinationName) const
{
    m_state.RecordSourceUse(source, destinationName);
}

const std::vector<const Zone*>& ConversionContext::SourceZones() const
{
    return m_state.GetSourceZones();
}

const std::vector<const Zone*>& ConversionContext::DestinationStockZones() const
{
    return m_state.GetDestinationStock().GetZones();
}

std::vector<const XAssetInfoGeneric*> ConversionContext::FindDestinationStock(const asset_type_t assetType, const std::string& assetName) const
{
    return m_state.GetDestinationStock().FindAll(assetType, assetName);
}

const std::vector<const Zone*>& ConversionContext::DestinationNamespaceZones() const
{
    return m_state.GetDestinationStock().GetNamespaceZones();
}

std::vector<const XAssetInfoGeneric*> ConversionContext::FindDestinationNamespace(const asset_type_t assetType, const std::string& assetName) const
{
    return m_state.GetDestinationStock().FindInNamespace(assetType, assetName);
}

std::optional<std::pair<unsigned, std::string>> ConversionContext::NarrowDestination(const std::string& property, const unsigned allowed) const
{
    return m_state.NarrowDestination(property, allowed, m_destination_name);
}

std::optional<std::pair<unsigned, std::string>> ConversionContext::DestinationProperty(const std::string& property) const
{
    return m_state.DestinationProperty(property);
}

AssetLookup ConversionContext::DestinationStockLookup() const
{
    return [this](const asset_type_t assetType, const std::string& assetName)
    {
        return m_state.GetDestinationStock().Find(assetType, assetName);
    };
}

std::expected<const XAssetInfoGeneric*, std::string> ConversionContext::ResolveSourceDependency(const asset_type_t sourceAssetType,
                                                                                                const void* sourceAsset) const
{
    const auto dependency = std::ranges::find_if(m_source.m_dependencies,
                                                 [sourceAssetType, sourceAsset](const XAssetInfoGeneric* candidate)
                                                 {
                                                     return candidate->m_type == sourceAssetType && candidate->m_ptr == sourceAsset;
                                                 });

    if (dependency == m_source.m_dependencies.end())
        return std::unexpected(std::format("it refers to an asset that is not among the dependencies recorded for {}", DescribeAsset(m_source)));

    return m_state.ResolveSource(**dependency);
}

std::expected<XAssetInfoGeneric*, std::string>
    ConversionContext::UseDestinationStock(const asset_type_t assetType,
                                           const std::string& assetName,
                                           const std::function<std::optional<std::string>(const XAssetInfoGeneric&, const AssetLookup&)>& check,
                                           GenericAssetRegistration& registration,
                                           const StockUse use)
{
    auto result = m_state.UseDestinationStock(assetType, assetName, check, m_context, use);
    if (result)
        registration.AddDependency(*result);

    return result;
}

std::expected<XAssetInfoGeneric*, std::string> ConversionContext::PortDependency(const asset_type_t sourceAssetType,
                                                                                 const void* sourceAsset,
                                                                                 const asset_type_t destinationAssetType,
                                                                                 GenericAssetRegistration& registration)
{
    if (!sourceAsset)
        return nullptr;

    const auto dependency = std::ranges::find_if(m_source.m_dependencies,
                                                 [sourceAssetType, sourceAsset](const XAssetInfoGeneric* candidate)
                                                 {
                                                     return candidate->m_type == sourceAssetType && candidate->m_ptr == sourceAsset;
                                                 });

    if (dependency == m_source.m_dependencies.end())
        return std::unexpected(std::format("it refers to an asset that is not among the dependencies recorded for {}", DescribeAsset(m_source)));

    auto result = m_state.PortDependency(**dependency, m_context);
    if (!result)
        return std::unexpected(std::move(result).error());

    auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format("{} was ported to an asset of another type", DescribeAsset(**dependency)));

    registration.AddDependency(destination);
    return destination;
}

std::expected<XAssetInfoGeneric*, std::string> ConversionContext::PortPublicDependency(const asset_type_t sourceAssetType,
                                                                                 const void* sourceAsset,
                                                                                 const asset_type_t destinationAssetType,
                                                                                 GenericAssetRegistration& registration)
{
    if (!sourceAsset)
        return nullptr;

    const auto dependency = std::ranges::find_if(m_source.m_dependencies,
                                                 [sourceAssetType, sourceAsset](const XAssetInfoGeneric* candidate)
                                                 {
                                                     return candidate->m_type == sourceAssetType && candidate->m_ptr == sourceAsset;
                                                 });

    if (dependency == m_source.m_dependencies.end())
        return std::unexpected(std::format("it refers to an asset that is not among the dependencies recorded for {}", DescribeAsset(m_source)));

    auto result = m_state.PortDependency(**dependency, m_context, true);
    if (!result)
        return std::unexpected(std::move(result).error());

    auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format("{} was ported to an asset of another type", DescribeAsset(**dependency)));

    registration.AddDependency(destination);
    return destination;
}

std::expected<std::string, std::string> ConversionContext::PortNamedDependency(const asset_type_t sourceAssetType,
                                                                               const std::string& sourceAssetName,
                                                                               const asset_type_t destinationAssetType,
                                                                               GenericAssetRegistration& registration)
{
    return PortNamedDependency(sourceAssetType, sourceAssetName, destinationAssetType, m_names, registration);
}

std::expected<std::string, std::string> ConversionContext::PortPublicNamedDependency(const asset_type_t sourceAssetType,
                                                                                     const std::string& sourceAssetName,
                                                                                     const asset_type_t destinationAssetType,
                                                                                     GenericAssetRegistration& registration)
{
    auto result = m_state.PortNamedDependency(sourceAssetType, sourceAssetName, destinationAssetType, m_names, m_context, true);
    if (result)
        registration.AddIndirectAssetReference(IndirectAssetReference(destinationAssetType, *result));

    return result;
}

std::expected<XAssetInfoGeneric*, std::string> ConversionContext::PortIsolatedDependency(const asset_type_t sourceAssetType,
                                                                                         const void* sourceAsset,
                                                                                         const asset_type_t destinationAssetType,
                                                                                         const IsolationRule& rule,
                                                                                         GenericAssetRegistration& registration)
{
    if (!sourceAsset)
        return nullptr;

    const auto dependency = std::ranges::find_if(m_source.m_dependencies,
                                                 [sourceAssetType, sourceAsset](const XAssetInfoGeneric* candidate)
                                                 {
                                                     return candidate->m_type == sourceAssetType && candidate->m_ptr == sourceAsset;
                                                 });

    if (dependency == m_source.m_dependencies.end())
        return std::unexpected(std::format("it refers to an asset that is not among the dependencies recorded for {}", DescribeAsset(m_source)));

    auto result = m_state.PortIsolatedDependency(**dependency, destinationAssetType, rule, m_context);
    if (!result)
        return std::unexpected(std::move(result).error());

    auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format("{} was ported to an asset of another type", DescribeAsset(**dependency)));

    registration.AddDependency(destination);
    return destination;
}

std::expected<XAssetInfoGeneric*, std::string> ConversionContext::PortPrivateDependency(const asset_type_t sourceAssetType,
                                                                                        const void* sourceAsset,
                                                                                        const asset_type_t destinationAssetType,
                                                                                        GenericAssetRegistration& registration)
{
    if (!sourceAsset)
        return nullptr;

    const auto dependency = std::ranges::find_if(m_source.m_dependencies,
                                                 [sourceAssetType, sourceAsset](const XAssetInfoGeneric* candidate)
                                                 {
                                                     return candidate->m_type == sourceAssetType && candidate->m_ptr == sourceAsset;
                                                 });

    if (dependency == m_source.m_dependencies.end())
        return std::unexpected(std::format("it refers to an asset that is not among the dependencies recorded for {}", DescribeAsset(m_source)));

    auto result = m_state.PortPrivateDependency(**dependency, destinationAssetType, m_context);
    if (!result)
        return std::unexpected(std::move(result).error());

    auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format("{} was ported to an asset of another type", DescribeAsset(**dependency)));

    registration.AddDependency(destination);
    return destination;
}

std::expected<XAssetInfoGeneric*, std::string> ConversionContext::PortRoleDependency(const void* sourceAsset,
                                                                                     const AssetRole& role,
                                                                                     const asset_type_t destinationAssetType,
                                                                                     GenericAssetRegistration& registration)
{
    if (!sourceAsset)
        return nullptr;

    const auto dependency = std::ranges::find_if(m_source.m_dependencies,
                                                 [&role, sourceAsset](const XAssetInfoGeneric* candidate)
                                                 {
                                                     return candidate->m_type == role.m_source_type && candidate->m_ptr == sourceAsset;
                                                 });

    if (dependency == m_source.m_dependencies.end())
        return std::unexpected(std::format("it refers to an asset that is not among the dependencies recorded for {}", DescribeAsset(m_source)));

    auto result = m_state.PortRoleDependency(**dependency, role, m_context);
    if (!result)
        return std::unexpected(std::move(result).error());

    auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format("{} was ported as {} to an asset of another type", DescribeAsset(**dependency), role.m_name));

    registration.AddDependency(destination);
    return destination;
}

std::optional<std::string> ConversionContext::ReserveNames(const std::shared_ptr<const NameMapping>& names) const
{
    return m_state.ReserveNames(names, m_context);
}

std::expected<std::string, std::string> ConversionContext::PortNamedDependency(const asset_type_t sourceAssetType,
                                                                               const std::string& sourceAssetName,
                                                                               const asset_type_t destinationAssetType,
                                                                               const std::shared_ptr<const NameMapping>& names,
                                                                               GenericAssetRegistration& registration)
{
    auto result = m_state.PortNamedDependency(sourceAssetType, sourceAssetName, destinationAssetType, names, m_context);
    if (result)
        registration.AddIndirectAssetReference(IndirectAssetReference(destinationAssetType, *result));

    return result;
}

std::expected<std::string, std::string> ConversionContext::PortIsolatedNamedDependency(const asset_type_t sourceAssetType,
                                                                                       const std::string& sourceAssetName,
                                                                                       const asset_type_t destinationAssetType,
                                                                                       const IsolationRule& rule,
                                                                                       GenericAssetRegistration& registration)
{
    auto result = m_state.PortIsolatedNamedDependency(sourceAssetType, sourceAssetName, destinationAssetType, rule, m_context);
    if (!result)
        return std::unexpected(std::move(result).error());

    const auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format(R"(the asset "{}" was ported to an asset of another type)", sourceAssetName));

    auto name = destination->IsReference() ? destination->m_name.substr(1) : destination->m_name;
    registration.AddIndirectAssetReference(IndirectAssetReference(destinationAssetType, name));
    return name;
}

std::expected<std::string, std::string> ConversionContext::PortPrivateNamedDependency(const asset_type_t sourceAssetType,
                                                                                      const std::string& sourceAssetName,
                                                                                      const asset_type_t destinationAssetType,
                                                                                      GenericAssetRegistration& registration)
{
    auto result = m_state.PortPrivateNamedDependency(sourceAssetType, sourceAssetName, destinationAssetType, m_context);
    if (!result)
        return std::unexpected(std::move(result).error());

    const auto* destination = *result;
    if (destination->m_type != destinationAssetType)
        return std::unexpected(std::format(R"(the asset "{}" was ported to an asset of another type)", sourceAssetName));

    auto name = destination->IsReference() ? destination->m_name.substr(1) : destination->m_name;
    registration.AddIndirectAssetReference(IndirectAssetReference(destinationAssetType, name));
    return name;
}

bool ConversionContext::IsPortedUnderAnotherName() const
{
    return m_state.IsPortedUnderAnotherName(m_source, m_destination_name);
}

std::optional<std::string> ConversionContext::RequireCapability(const RuntimeCapability capability, const asset_type_t destinationAssetType) const
{
    return m_state.RequireCapability(capability, destinationAssetType, m_destination_name);
}

bool ConversionContext::HasCapability(const RuntimeCapability capability) const
{
    return m_state.GetDestinationStock().HasCapability(capability);
}
