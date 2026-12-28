#include "AssetPorter.h"

#include "PortingState.h"

using namespace porting;

AssetPorter::AssetPorter(SourceScope sourceScope, AssetCreationContext& context, DestinationStock destinationStock)
    : m_source_scope(std::move(sourceScope)),
      m_destination_stock(std::move(destinationStock)),
      m_context(context),
      m_state(context.GetZoneAssetCreationState<PortingState>())
{
}

std::expected<XAssetInfoGeneric*, std::string> AssetPorter::Port(const asset_type_t sourceAssetType, const std::string& sourceAssetName)
{
    return m_state.Port(m_source_scope, m_destination_stock, sourceAssetType, sourceAssetName, m_context);
}

std::expected<XAssetInfoGeneric*, std::string> AssetPorter::Port(const XAssetInfoGeneric& sourceAsset)
{
    return m_state.Port(m_source_scope, m_destination_stock, sourceAsset, m_context);
}

std::expected<XAssetInfoGeneric*, std::string>
    AssetPorter::PortAs(const asset_type_t sourceAssetType, const std::string& sourceAssetName, const std::string& destinationAssetName)
{
    return m_state.PortAs(m_source_scope, m_destination_stock, sourceAssetType, sourceAssetName, destinationAssetName, m_context);
}

std::expected<XAssetInfoGeneric*, std::string> AssetPorter::PortRole(const std::string& sourceAssetName, const AssetRole& role)
{
    return m_state.PortRole(m_source_scope, m_destination_stock, sourceAssetName, role, m_context);
}

std::expected<std::vector<std::pair<std::string, std::string>>, std::string> AssetPorter::PortPrivate(const asset_type_t sourceAssetType,
                                                                                                      const std::vector<std::string>& sourceAssetNames)
{
    return m_state.PortPrivate(m_source_scope, m_destination_stock, sourceAssetType, sourceAssetNames, m_context);
}

std::optional<std::string> AssetPorter::DestinationNameOf(const asset_type_t sourceAssetType, const std::string& sourceAssetName) const
{
    return m_state.DestinationNameOf(sourceAssetType, sourceAssetName);
}

std::optional<std::string> AssetPorter::RenameMap(const std::string& sourceMapName, const std::string& destinationMapName)
{
    return m_state.RenameMap(sourceMapName, destinationMapName);
}

void AssetPorter::Complete()
{
    m_state.Complete();
}

const std::vector<RuntimeRequirement>& AssetPorter::RuntimeRequirements() const
{
    return m_state.GetRuntimeRequirements();
}

const SourceScope& AssetPorter::GetSourceScope() const
{
    return m_source_scope;
}

const DestinationStock& AssetPorter::GetDestinationStock() const
{
    return m_destination_stock;
}

void AssetPorter::ExpectDestinationNames(const XAssetInfoGeneric& sourceAsset, const std::vector<std::string>& destinationAssetNames)
{
    if (const auto* source = m_source_scope.Resolve(sourceAsset))
        m_state.ExpectDestinationNames(*source, destinationAssetNames);
}

void AssetPorter::RequirePlannedSources()
{
    m_state.RequirePlannedSources();
}

std::string AssetPorter::MapOwnedDestinationName(const std::string& sourceAssetName) const
{
    return m_state.MapOwnedDestinationName(sourceAssetName);
}

std::optional<SourceOutcome> AssetPorter::OutcomeOf(const XAssetInfoGeneric& sourceAsset) const
{
    const auto* source = m_source_scope.Resolve(sourceAsset);
    if (!source)
        return std::nullopt;
    return m_state.OutcomeOf(*source);
}

std::vector<std::string> AssetPorter::ConvertedDestinations(const asset_type_t sourceAssetType) const
{
    return m_state.ConvertedDestinations(sourceAssetType);
}

void AssetPorter::PermitMapOwnedSingleton(const asset_type_t destinationAssetType, const std::string& assetName)
{
    m_state.PermitMapOwnedSingleton(destinationAssetType, assetName);
}

bool AssetPorter::IsComplete() const
{
    return m_state.IsComplete();
}
