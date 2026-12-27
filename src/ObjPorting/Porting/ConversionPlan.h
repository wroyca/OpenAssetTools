#pragma once

#include "DependencyIdentity.h"
#include "DestinationStock.h"
#include "Pool/XAssetInfo.h"
#include "SourceScope.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace porting
{
    enum class FailureKind : std::uint8_t
    {
        MISSING_SOURCE,
        UNSUPPORTED_SOURCE,
        MISSING_DESTINATION_STOCK,
        DESTINATION_NAME_CONFLICT,
        INCOMPATIBLE_CAPABILITY,
        INVALID_CROSS_ASSET_REFERENCE,
        CONFLICTING_SOURCE_DEFINITION,
        DESTINATION_NAME_LIMIT,
    };

    [[nodiscard]] const char* FailureKindName(FailureKind kind);

    struct ConversionDiagnostic
    {
        FailureKind m_kind;
        std::string m_message;
        std::vector<std::string> m_path;
    };

    enum class DependencyKind : std::uint8_t
    {
        ROOT,
        POINTER,
        NAMED,
    };

    enum class PlanDisposition : std::uint8_t
    {
        CONVERT,
        DESTINATION_RULE,
        UNSUPPORTED,
        MISSING,
        AMBIGUOUS,
        ABSENT,
    };

    enum class PlanIdentity : std::uint8_t
    {
        PUBLIC,
        MAP_OWNED,
        MAP_SINGLETON,
        CONTROLLED,
        STOCK_CANDIDATE,
        NONE,
    };

    [[nodiscard]] const char* PlanDispositionName(PlanDisposition disposition);
    [[nodiscard]] const char* PlanIdentityName(PlanIdentity identity);

    struct PlannedDependency
    {
        std::size_t m_node;
        DependencyKind m_kind;
    };

    struct PlannedResource
    {
        std::string m_path;
        bool m_present;
    };

    struct NamedReference
    {
        asset_type_t m_type;
        std::string m_name;
        std::vector<DependencyIdentity> m_identities;
        std::optional<std::string> m_absent_behavior = std::nullopt;
    };

    struct PlannedIdentity
    {
        PlanIdentity m_identity;
        IdentityKind m_kind;
        std::string m_destination_name;
        std::vector<std::string> m_accepted_names;
        std::string m_role;
        std::string m_detail;
    };

    struct PlannedAsset
    {
        asset_type_t m_type;
        std::string m_name;
        const XAssetInfoGeneric* m_source;
        std::string m_description;
        std::string m_zone_name;
        PlanDisposition m_disposition;
        PlanIdentity m_identity;
        std::string m_destination_name;
        std::string m_detail;
        bool m_root;
        std::optional<std::size_t> m_parent;
        DependencyKind m_reached_by;
        std::vector<PlannedDependency> m_dependencies;
        std::vector<PlannedResource> m_resources;
        std::vector<PlannedIdentity> m_identities;
    };

    struct PlanRoot
    {
        asset_type_t m_type;
        std::string m_name;
        PlanIdentity m_identity = PlanIdentity::PUBLIC;
        bool m_public_required = true;
    };

    struct PlanPolicy
    {
        GameId m_destination_game;
        std::vector<asset_type_t> m_destination_rule_types;
        std::function<std::string(const std::string&)> m_map_owned_name;
        std::function<std::vector<NamedReference>(const XAssetInfoGeneric&)> m_named_references;
        std::size_t m_max_private_name = 63u;
        std::size_t m_max_asset_name = 64u;
        std::size_t m_max_resource_path = 255u;
    };

    class ConversionPlan
    {
    public:
        [[nodiscard]] static ConversionPlan
            Build(const SourceScope& sourceScope, const DestinationStock& destinationStock, std::vector<PlanRoot> roots, const PlanPolicy& policy);

        [[nodiscard]] const std::vector<PlannedAsset>& Assets() const;
        [[nodiscard]] const PlannedAsset* Find(const XAssetInfoGeneric& source) const;
        [[nodiscard]] std::vector<std::string> PathTo(std::size_t node) const;
        [[nodiscard]] const std::vector<ConversionDiagnostic>& Failures() const;
        [[nodiscard]] std::string Describe(std::size_t node) const;
        void ReleaseSources();

    private:
        std::size_t Add(asset_type_t type, std::string name, const XAssetInfoGeneric* source);

        GameId m_source_game = GameId::COUNT;
        std::vector<PlannedAsset> m_assets;
        std::map<const XAssetInfoGeneric*, std::size_t> m_by_source;
        std::map<std::pair<asset_type_t, std::string>, std::size_t> m_by_name;
        std::vector<ConversionDiagnostic> m_failures;
    };
} // namespace porting
