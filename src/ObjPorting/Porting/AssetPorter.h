#pragma once

#include "Asset/AssetCreationContext.h"
#include "DestinationStock.h"
#include "Game/IAsset.h"
#include "Pool/XAssetInfo.h"
#include "SourceScope.h"

#include <expected>
#include <string>

namespace porting
{
    class PortingState;

    class AssetPorter
    {
    public:
        AssetPorter(SourceScope sourceScope, AssetCreationContext& context, DestinationStock destinationStock = DestinationStock());

        std::expected<XAssetInfoGeneric*, std::string> Port(asset_type_t sourceAssetType, const std::string& sourceAssetName);
        std::expected<XAssetInfoGeneric*, std::string> Port(const XAssetInfoGeneric& sourceAsset);
        void Complete();

        template<AssetDefinition SourceAsset_t> std::expected<XAssetInfoGeneric*, std::string> Port(const std::string& sourceAssetName)
        {
            return Port(SourceAsset_t::EnumEntry, sourceAssetName);
        }

    private:
        SourceScope m_source_scope;
        DestinationStock m_destination_stock;
        AssetCreationContext& m_context;
        PortingState& m_state;
    };
} // namespace porting
