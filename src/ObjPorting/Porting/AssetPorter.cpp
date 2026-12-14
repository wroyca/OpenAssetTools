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

void AssetPorter::Complete()
{
    m_state.Complete();
}
