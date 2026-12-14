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
