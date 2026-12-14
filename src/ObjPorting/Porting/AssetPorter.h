#pragma once

#include "Asset/AssetCreationContext.h"
#include "AssetRole.h"
#include "DestinationStock.h"
#include "Game/IAsset.h"
#include "Pool/XAssetInfo.h"
#include "SourceScope.h"

#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace porting
{
    class PortingState;

    class AssetPorter
    {
    public:
        AssetPorter(SourceScope sourceScope, AssetCreationContext& context, DestinationStock destinationStock = DestinationStock());

        std::expected<XAssetInfoGeneric*, std::string> Port(asset_type_t sourceAssetType, const std::string& sourceAssetName);
        std::expected<XAssetInfoGeneric*, std::string> Port(const XAssetInfoGeneric& sourceAsset);
        std::expected<XAssetInfoGeneric*, std::string> PortRole(const std::string& sourceAssetName, const AssetRole& role);
        std::expected<std::vector<std::pair<std::string, std::string>>, std::string> PortPrivate(asset_type_t sourceAssetType,
                                                                                                 const std::vector<std::string>& sourceAssetNames);
        [[nodiscard]] std::optional<std::string> DestinationNameOf(asset_type_t sourceAssetType, const std::string& sourceAssetName) const;
        [[nodiscard]] std::optional<std::string> RenameMap(const std::string& sourceMapName, const std::string& destinationMapName);
        [[nodiscard]] const std::vector<RuntimeRequirement>& RuntimeRequirements() const;
        void Complete();

        template<AssetDefinition SourceAsset_t>
        std::expected<std::vector<std::pair<std::string, std::string>>, std::string> PortPrivate(const std::vector<std::string>& sourceAssetNames)
        {
            return PortPrivate(SourceAsset_t::EnumEntry, sourceAssetNames);
        }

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
