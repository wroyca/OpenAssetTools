#pragma once

#include "Pool/XAssetInfo.h"
#include "RuntimeCapability.h"
#include "SearchPath/ISearchPath.h"
#include "Zone/Zone.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace porting
{
    enum class StockUse : std::uint8_t
    {
        COPY,
        REFER
    };

    class DestinationStock
    {
    public:
        explicit DestinationStock(std::vector<const Zone*> zones = {},
                                  ISearchPath* resources = nullptr,
                                  std::optional<std::vector<const Zone*>> namespaceZones = std::nullopt);

        [[nodiscard]] const std::vector<const Zone*>& GetZones() const;
        [[nodiscard]] const std::vector<const Zone*>& GetNamespaceZones() const;
        [[nodiscard]] bool Contains(const Zone& zone) const;
        [[nodiscard]] bool IsSameStock(const DestinationStock& other) const;
        [[nodiscard]] const XAssetInfoGeneric* Find(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] std::vector<const XAssetInfoGeneric*> FindAll(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] std::vector<const XAssetInfoGeneric*> FindInNamespace(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] ISearchPath* GetResources() const;
        [[nodiscard]] std::optional<std::vector<std::uint8_t>> ReadResource(const std::string& path) const;
        [[nodiscard]] DestinationStock WithCapabilities(std::vector<RuntimeCapability> capabilities) const;
        [[nodiscard]] bool HasCapability(RuntimeCapability capability) const;
        [[nodiscard]] const std::vector<RuntimeCapability>& GetCapabilities() const;

    private:
        std::vector<const Zone*> m_zones;
        std::vector<const Zone*> m_namespace_zones;
        ISearchPath* m_resources;
        std::vector<RuntimeCapability> m_capabilities;
        std::shared_ptr<std::optional<std::unordered_map<std::string, std::string>>> m_resource_names;
    };
} // namespace porting
