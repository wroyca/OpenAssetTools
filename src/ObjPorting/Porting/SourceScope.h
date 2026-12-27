#pragma once

#include "Pool/XAssetInfo.h"
#include "SearchPath/ISearchPath.h"
#include "Zone/Zone.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace porting
{
    class SourceScope
    {
    public:
        explicit SourceScope(const Zone& primaryZone, std::vector<const Zone*> dependencyZones = {}, ISearchPath* resources = nullptr);

        [[nodiscard]] GameId GetGame() const;
        [[nodiscard]] const Zone& GetPrimaryZone() const;
        [[nodiscard]] const std::vector<const Zone*>& GetZones() const;
        [[nodiscard]] bool Contains(const Zone& zone) const;
        [[nodiscard]] ISearchPath* GetResources() const;
        [[nodiscard]] bool IsSameScope(const SourceScope& other) const;
        [[nodiscard]] SourceScope WithEngineDefaults() const;
        [[nodiscard]] bool ResolvesEngineDefaults() const;

        [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> ReadResource(const std::string& path) const;

        [[nodiscard]] const XAssetInfoGeneric* Resolve(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] const XAssetInfoGeneric* Resolve(const XAssetInfoGeneric& asset) const;
        [[nodiscard]] std::vector<const XAssetInfoGeneric*> Definitions(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] std::optional<std::string> FindAmbiguity(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] bool HasResource(const std::string& path) const;

    private:
        [[nodiscard]] std::string FindResourceName(const std::string& path) const;
        [[nodiscard]] const XAssetInfoGeneric* ResolveInZones(asset_type_t assetType, const std::string& assetName) const;

        std::vector<const Zone*> m_zones;
        bool m_engine_defaults = false;
        ISearchPath* m_resources;
        std::shared_ptr<std::optional<std::unordered_map<std::string, std::string>>> m_resource_names;
    };
} // namespace porting
