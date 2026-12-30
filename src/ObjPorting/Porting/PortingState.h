#pragma once

#include "Asset/AssetCreationContext.h"
#include "Asset/IAssetCreator.h"
#include "Asset/IZoneAssetCreationState.h"
#include "AssetConverter.h"
#include "AssetLookup.h"
#include "AssetRole.h"
#include "DestinationStock.h"
#include "NamespaceIsolation.h"
#include "SourceOutcome.h"
#include "SourceScope.h"

#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace porting
{
    [[nodiscard]] std::string DescribeAsset(const XAssetInfoGeneric& asset);

    class PortingState;

    struct NameMapping
    {
        [[nodiscard]] std::optional<std::string> DestinationNameOf(const std::string& sourceAssetName) const;

        std::string m_identity;
        asset_type_t m_asset_type;
        std::map<std::string, std::string> m_destination_names;
        std::vector<std::string> m_reserved_names;
    };

    class Conversion final : public IAssetCreator
    {
    public:
        enum class Status : std::uint8_t
        {
            RESERVED,
            CONVERTING,
            CONVERTED,
            FAILED
        };

        Conversion(PortingState& state,
                   const XAssetInfoGeneric& source,
                   const IAssetConverter& converter,
                   std::string destinationName,
                   std::shared_ptr<const NameMapping> names,
                   Zone& destinationZone);

        [[nodiscard]] std::optional<asset_type_t> GetHandlingAssetType() const override;
        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override;

        void Fail(std::string error);

        [[nodiscard]] const XAssetInfoGeneric* GetSource() const;
        void ReleaseSource();
        [[nodiscard]] const std::string& GetSourceDescription() const;
        [[nodiscard]] const std::string& GetDestinationName() const;
        [[nodiscard]] const std::shared_ptr<const NameMapping>& GetNames() const;
        [[nodiscard]] Status GetStatus() const;
        [[nodiscard]] XAssetInfoGeneric* GetResult() const;
        [[nodiscard]] const std::string& GetError() const;

    private:
        PortingState& m_state;
        const XAssetInfoGeneric* m_source;
        const XAssetInfoGeneric* m_identity_source;
        std::string m_source_description;
        const IAssetConverter& m_converter;
        std::string m_destination_name;
        std::shared_ptr<const NameMapping> m_names;
        Zone& m_destination_zone;
        Status m_status;
        XAssetInfoGeneric* m_result;
        std::string m_error;
    };

    class ConversionOutput final : public IAssetCreator
    {
    public:
        ConversionOutput(const Conversion& owner, asset_type_t assetType);

        [[nodiscard]] std::optional<asset_type_t> GetHandlingAssetType() const override;
        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override;

        void SetRegistration(GenericAssetRegistration registration);

        [[nodiscard]] const Conversion& GetOwner() const;
        [[nodiscard]] XAssetInfoGeneric* GetResult() const;

    private:
        const Conversion& m_owner;
        asset_type_t m_asset_type;
        std::optional<GenericAssetRegistration> m_registration;
        XAssetInfoGeneric* m_result;
    };

    class PortingState final : public IZoneAssetCreationState
    {
    public:
        PortingState();

        void Inject(ZoneAssetCreationInjection& inject) override;

        std::expected<XAssetInfoGeneric*, std::string> Port(const SourceScope& sourceScope,
                                                            const DestinationStock& destinationStock,
                                                            asset_type_t sourceAssetType,
                                                            const std::string& sourceAssetName,
                                                            AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string>
            Port(const SourceScope& sourceScope, const DestinationStock& destinationStock, const XAssetInfoGeneric& sourceAsset, AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string> PortAs(const SourceScope& sourceScope,
                                                              const DestinationStock& destinationStock,
                                                              asset_type_t sourceAssetType,
                                                              const std::string& sourceAssetName,
                                                              const std::string& destinationAssetName,
                                                              AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string>
            PortDependency(const XAssetInfoGeneric& sourceDependency, AssetCreationContext& context, bool publicRequired = false);
        std::expected<XAssetInfoGeneric*, std::string> PortRole(const SourceScope& sourceScope,
                                                                const DestinationStock& destinationStock,
                                                                const std::string& sourceAssetName,
                                                                const AssetRole& role,
                                                                AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string>
            PortRoleDependency(const XAssetInfoGeneric& sourceDependency, const AssetRole& role, AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string> PortIsolatedDependency(const XAssetInfoGeneric& sourceDependency,
                                                                              asset_type_t destinationAssetType,
                                                                              const IsolationRule& rule,
                                                                              AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string>
            PortPrivateDependency(const XAssetInfoGeneric& sourceDependency, asset_type_t destinationAssetType, AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string> PortPrivateNamedDependency(asset_type_t sourceAssetType,
                                                                                  const std::string& sourceAssetName,
                                                                                  asset_type_t destinationAssetType,
                                                                                  AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string> PortIsolatedNamedDependency(asset_type_t sourceAssetType,
                                                                                   const std::string& sourceAssetName,
                                                                                   asset_type_t destinationAssetType,
                                                                                   const IsolationRule& rule,
                                                                                   AssetCreationContext& context);
        std::expected<std::string, std::string> PortNamedDependency(asset_type_t sourceAssetType,
                                                                    const std::string& sourceAssetName,
                                                                    asset_type_t destinationAssetType,
                                                                    const std::shared_ptr<const NameMapping>& names,
                                                                    AssetCreationContext& context,
                                                                    bool publicRequired = false);
        std::expected<std::vector<std::pair<std::string, std::string>>, std::string> PortPrivate(const SourceScope& sourceScope,
                                                                                                 const DestinationStock& destinationStock,
                                                                                                 asset_type_t sourceAssetType,
                                                                                                 const std::vector<std::string>& sourceAssetNames,
                                                                                                 AssetCreationContext& context);
        [[nodiscard]] std::optional<std::string> DestinationNameOf(asset_type_t sourceAssetType, const std::string& sourceAssetName) const;
        [[nodiscard]] std::optional<std::string> ReserveNames(const std::shared_ptr<const NameMapping>& names, AssetCreationContext& context);
        [[nodiscard]] std::optional<std::string> RenameMap(const std::string& sourceMapName, const std::string& destinationMapName);
        [[nodiscard]] std::string MapOwnedDestinationName(const std::string& sourceAssetName) const;
        [[nodiscard]] bool IsPermittedSingleton(const std::pair<asset_type_t, std::string>& destinationKey, const XAssetInfoGeneric& source) const;
        void ExpectDestinationNames(const XAssetInfoGeneric& source, const std::vector<std::string>& destinationNames);
        void RequirePlannedSources();
        [[nodiscard]] bool IsPortedUnderAnotherName(const XAssetInfoGeneric& source, const std::string& destinationName) const;
        [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> ReadSourceResource(const std::string& path) const;
        [[nodiscard]] std::expected<const XAssetInfoGeneric*, std::string> ResolveSource(const XAssetInfoGeneric& sourceAsset) const;
        [[nodiscard]] const XAssetInfoGeneric* FindSource(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] const std::vector<const Zone*>& GetSourceZones() const;
        [[nodiscard]] const DestinationStock& GetDestinationStock() const;
        [[nodiscard]] std::optional<std::pair<unsigned, std::string>>
            NarrowDestination(const std::string& property, unsigned allowed, const std::string& requirer);
        [[nodiscard]] std::optional<std::pair<unsigned, std::string>> DestinationProperty(const std::string& property) const;
        std::expected<XAssetInfoGeneric*, std::string>
            UseDestinationStock(asset_type_t assetType,
                                const std::string& assetName,
                                const std::function<std::optional<std::string>(const XAssetInfoGeneric&, const AssetLookup&)>& check,
                                AssetCreationContext& context,
                                StockUse use = StockUse::COPY);

        [[nodiscard]] std::optional<std::string> ReserveOutput(const XAssetInfoGeneric& source,
                                                               const std::string& destinationName,
                                                               asset_type_t assetType,
                                                               const std::string& assetName,
                                                               AssetCreationContext& context);
        std::expected<XAssetInfoGeneric*, std::string> AddOutput(const XAssetInfoGeneric& source,
                                                                 const std::string& destinationName,
                                                                 asset_type_t assetType,
                                                                 const std::string& assetName,
                                                                 GenericAssetRegistration registration,
                                                                 AssetCreationContext& context);

        [[nodiscard]] std::optional<std::string> RequireCapability(RuntimeCapability capability, asset_type_t assetType, const std::string& assetName);
        void PermitMapOwnedSingleton(asset_type_t destinationAssetType, const std::string& assetName);
        void RecordSourceUse(const XAssetInfoGeneric& source, const std::string& destinationName);
        [[nodiscard]] std::optional<SourceOutcome> OutcomeOf(const XAssetInfoGeneric& source) const;
        [[nodiscard]] std::vector<std::string> ConvertedDestinations(asset_type_t sourceAssetType) const;
        [[nodiscard]] const std::vector<RuntimeRequirement>& GetRuntimeRequirements() const;

        void Complete();
        [[nodiscard]] bool IsComplete() const;

    private:
        std::optional<std::string> BeginPort(const SourceScope& sourceScope, const DestinationStock& destinationStock);
        std::expected<XAssetInfoGeneric*, std::string> AddStockAsset(const XAssetInfoGeneric& stockAsset, AssetCreationContext& context);
        std::unexpected<std::string> Fail(std::string error);
        std::expected<XAssetInfoGeneric*, std::string> PortResolved(const XAssetInfoGeneric& source,
                                                                    const std::string& destinationName,
                                                                    const std::shared_ptr<const NameMapping>& names,
                                                                    AssetCreationContext& context,
                                                                    const IAssetConverter* roleConverter = nullptr);
        std::expected<XAssetInfoGeneric*, std::string> PortRoleResolved(const XAssetInfoGeneric& source, const AssetRole& role, AssetCreationContext& context);
        [[nodiscard]] Conversion* FindConversion(const XAssetInfoGeneric& source, const std::string& destinationName) const;
        [[nodiscard]] std::optional<std::string> FindNamespaceConflict(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] std::optional<std::string>
            CheckStockEquivalence(const XAssetInfoGeneric& source, const IAssetConverter& converter, const XAssetInfoGeneric& stock);
        std::expected<XAssetInfoGeneric*, std::string>
            UseEquivalentStock(const XAssetInfoGeneric& source, const IAssetConverter& converter, const std::string& conflict, AssetCreationContext& context);
        std::optional<std::string> AssignPrivateIdentities(const XAssetInfoGeneric& source,
                                                           const IAssetConverter& converter,
                                                           std::vector<const XAssetInfoGeneric*>& graph,
                                                           AssetCreationContext& context);
        [[nodiscard]] std::string DestinationNameOf(const XAssetInfoGeneric& source) const;
        [[nodiscard]] bool TakesPrivateIdentity(const XAssetInfoGeneric& source) const;

        Zone* m_zone;
        bool m_complete;
        std::optional<SourceScope> m_source_scope;
        std::optional<DestinationStock> m_destination_stock;
        std::map<std::pair<const XAssetInfoGeneric*, std::string>, Conversion*> m_conversions_by_source;
        std::vector<std::unique_ptr<Conversion>> m_conversions;
        std::map<std::pair<asset_type_t, std::string>, const Conversion*> m_destinations;
        std::map<std::pair<asset_type_t, std::string>, std::unique_ptr<ConversionOutput>> m_outputs;
        std::map<std::pair<asset_type_t, std::string>, std::shared_ptr<const NameMapping>> m_reserved_names;
        std::vector<std::unique_ptr<IAssetCreator>> m_name_reservations;
        std::map<std::string, std::pair<unsigned, std::string>> m_destination_properties;
        std::map<const XAssetInfoGeneric*, std::shared_ptr<const NameMapping>> m_private_identities;
        std::map<const XAssetInfoGeneric*, std::optional<std::string>> m_stock_equivalence;
        std::map<const XAssetInfoGeneric*, std::string> m_equivalent_stock_names;
        std::map<std::pair<asset_type_t, std::string>, std::string> m_graph_names;
        std::map<std::string, std::string> m_map_destination_names;
        std::vector<RuntimeRequirement> m_runtime_requirements;
        std::vector<const XAssetInfoGeneric*> m_compared_sources;
        std::vector<std::pair<asset_type_t, std::string>> m_map_singletons;
        std::map<const XAssetInfoGeneric*, std::string> m_source_uses;
        std::map<const XAssetInfoGeneric*, std::set<std::string>> m_expected_names;
        bool m_planned_sources_only = false;
    };
} // namespace porting
