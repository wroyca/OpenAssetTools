#pragma once

#include "Asset/AssetCreationContext.h"
#include "Asset/AssetRegistration.h"
#include "AssetLookup.h"
#include "AssetRole.h"
#include "DestinationStock.h"
#include "Game/IAsset.h"
#include "NamespaceIsolation.h"
#include "Pool/XAssetInfo.h"
#include "Zone/Zone.h"

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace porting
{
    class PortingState;
    struct NameMapping;

    class ConversionContext
    {
    public:
        ConversionContext(PortingState& state,
                          const XAssetInfoGeneric& source,
                          const std::string& destinationName,
                          const std::shared_ptr<const NameMapping>& names,
                          AssetCreationContext& context,
                          Zone& destinationZone);

        [[nodiscard]] const std::string& GetDestinationName() const;
        [[nodiscard]] AssetCreationContext& GetCreationContext() const;
        [[nodiscard]] Zone& GetDestinationZone() const;
        [[nodiscard]] MemoryManager& GetMemory() const;

        [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> ReadSourceResource(const std::string& path) const;
        [[nodiscard]] std::optional<std::vector<std::uint8_t>> ReadDestinationStockResource(const std::string& path) const;
        [[nodiscard]] std::optional<std::string> AddDestinationResource(const std::string& path, std::vector<std::uint8_t> data) const;
        [[nodiscard]] const std::vector<std::uint8_t>* FindDestinationResource(const std::string& path) const;

        [[nodiscard]] AssetLookup SourceLookup() const;
        [[nodiscard]] std::string MapOwnedDestinationName(const std::string& sourceAssetName) const;
        [[nodiscard]] bool IsMapOwnedSingleton(asset_type_t destinationAssetType) const;
        void RecordSourceUse(const XAssetInfoGeneric& source, const std::string& destinationName) const;
        [[nodiscard]] const std::vector<const Zone*>& SourceZones() const;
        [[nodiscard]] const std::vector<const Zone*>& DestinationStockZones() const;
        [[nodiscard]] std::vector<const XAssetInfoGeneric*> FindDestinationStock(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] const std::vector<const Zone*>& DestinationNamespaceZones() const;
        [[nodiscard]] std::vector<const XAssetInfoGeneric*> FindDestinationNamespace(asset_type_t assetType, const std::string& assetName) const;
        [[nodiscard]] AssetLookup DestinationStockLookup() const;
        [[nodiscard]] std::optional<std::pair<unsigned, std::string>> NarrowDestination(const std::string& property, unsigned allowed) const;
        [[nodiscard]] std::optional<std::pair<unsigned, std::string>> DestinationProperty(const std::string& property) const;

        [[nodiscard]] std::expected<const XAssetInfoGeneric*, std::string> ResolveSourceDependency(asset_type_t sourceAssetType, const void* sourceAsset) const;

        std::expected<XAssetInfoGeneric*, std::string>
            UseDestinationStock(asset_type_t assetType,
                                const std::string& assetName,
                                const std::function<std::optional<std::string>(const XAssetInfoGeneric&, const AssetLookup&)>& check,
                                GenericAssetRegistration& registration,
                                StockUse use = StockUse::COPY);

        template<AssetDefinition DestinationAsset_t>
        std::expected<typename DestinationAsset_t::Type*, std::string>
            UseDestinationStock(const std::string& assetName,
                                const std::function<std::optional<std::string>(const typename DestinationAsset_t::Type&, const AssetLookup&)>& check,
                                GenericAssetRegistration& registration,
                                const StockUse use = StockUse::COPY)
        {
            return UseDestinationStock(
                       DestinationAsset_t::EnumEntry,
                       assetName,
                       [&check](const XAssetInfoGeneric& stockAsset, const AssetLookup& lookup)
                       {
                           return check(*static_cast<const typename DestinationAsset_t::Type*>(stockAsset.m_ptr), lookup);
                       },
                       registration,
                       use)
                .transform(
                    [](XAssetInfoGeneric* stockAsset)
                    {
                        return static_cast<typename DestinationAsset_t::Type*>(stockAsset->m_ptr);
                    });
        }

        std::expected<XAssetInfoGeneric*, std::string>
            PortDependency(asset_type_t sourceAssetType, const void* sourceAsset, asset_type_t destinationAssetType, GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<typename DestinationAsset_t::Type*, std::string> PortDependency(const typename SourceAsset_t::Type* sourceAsset,
                                                                                      GenericAssetRegistration& registration)
        {
            return PortDependency(SourceAsset_t::EnumEntry, sourceAsset, DestinationAsset_t::EnumEntry, registration)
                .transform(
                    [](XAssetInfoGeneric* dependency) -> typename DestinationAsset_t::Type*
                    {
                        return dependency ? static_cast<typename DestinationAsset_t::Type*>(dependency->m_ptr) : nullptr;
                    });
        }

        std::expected<std::string, std::string> PortNamedDependency(asset_type_t sourceAssetType,
                                                                    const std::string& sourceAssetName,
                                                                    asset_type_t destinationAssetType,
                                                                    GenericAssetRegistration& registration);
        std::expected<std::string, std::string> PortPublicNamedDependency(asset_type_t sourceAssetType,
                                                                          const std::string& sourceAssetName,
                                                                          asset_type_t destinationAssetType,
                                                                          GenericAssetRegistration& registration);
        std::expected<XAssetInfoGeneric*, std::string>
            PortPublicDependency(asset_type_t sourceAssetType, const void* sourceAsset, asset_type_t destinationAssetType, GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<std::string, std::string> PortNamedDependency(const std::string& sourceAssetName, GenericAssetRegistration& registration)
        {
            return PortNamedDependency(SourceAsset_t::EnumEntry, sourceAssetName, DestinationAsset_t::EnumEntry, registration);
        }

        [[nodiscard]] std::optional<std::string> ReserveNames(const std::shared_ptr<const NameMapping>& names) const;
        std::expected<XAssetInfoGeneric*, std::string> PortPrivateDependency(asset_type_t sourceAssetType,
                                                                             const void* sourceAsset,
                                                                             asset_type_t destinationAssetType,
                                                                             GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<typename DestinationAsset_t::Type*, std::string> PortPrivateDependency(const typename SourceAsset_t::Type* sourceAsset,
                                                                                             GenericAssetRegistration& registration)
        {
            return PortPrivateDependency(SourceAsset_t::EnumEntry, sourceAsset, DestinationAsset_t::EnumEntry, registration)
                .transform(
                    [](XAssetInfoGeneric* asset)
                    {
                        return asset ? static_cast<typename DestinationAsset_t::Type*>(asset->m_ptr) : nullptr;
                    });
        }

        std::expected<XAssetInfoGeneric*, std::string> PortIsolatedDependency(asset_type_t sourceAssetType,
                                                                              const void* sourceAsset,
                                                                              asset_type_t destinationAssetType,
                                                                              const IsolationRule& rule,
                                                                              GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<typename DestinationAsset_t::Type*, std::string>
            PortIsolatedDependency(const typename SourceAsset_t::Type* sourceAsset, const IsolationRule& rule, GenericAssetRegistration& registration)
        {
            return PortIsolatedDependency(SourceAsset_t::EnumEntry, sourceAsset, DestinationAsset_t::EnumEntry, rule, registration)
                .transform(
                    [](XAssetInfoGeneric* asset)
                    {
                        return asset ? static_cast<typename DestinationAsset_t::Type*>(asset->m_ptr) : nullptr;
                    });
        }

        std::expected<std::string, std::string> PortNamedDependency(asset_type_t sourceAssetType,
                                                                    const std::string& sourceAssetName,
                                                                    asset_type_t destinationAssetType,
                                                                    const std::shared_ptr<const NameMapping>& names,
                                                                    GenericAssetRegistration& registration);
        std::expected<std::string, std::string> PortPrivateNamedDependency(asset_type_t sourceAssetType,
                                                                           const std::string& sourceAssetName,
                                                                           asset_type_t destinationAssetType,
                                                                           GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<std::string, std::string> PortPrivateNamedDependency(const std::string& sourceAssetName, GenericAssetRegistration& registration)
        {
            return PortPrivateNamedDependency(SourceAsset_t::EnumEntry, sourceAssetName, DestinationAsset_t::EnumEntry, registration);
        }

        std::expected<std::string, std::string> PortIsolatedNamedDependency(asset_type_t sourceAssetType,
                                                                            const std::string& sourceAssetName,
                                                                            asset_type_t destinationAssetType,
                                                                            const IsolationRule& rule,
                                                                            GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<std::string, std::string>
            PortIsolatedNamedDependency(const std::string& sourceAssetName, const IsolationRule& rule, GenericAssetRegistration& registration)
        {
            return PortIsolatedNamedDependency(SourceAsset_t::EnumEntry, sourceAssetName, DestinationAsset_t::EnumEntry, rule, registration);
        }

        std::expected<XAssetInfoGeneric*, std::string>
            PortRoleDependency(const void* sourceAsset, const AssetRole& role, asset_type_t destinationAssetType, GenericAssetRegistration& registration);

        template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
        std::expected<typename DestinationAsset_t::Type*, std::string>
            PortRoleDependency(const typename SourceAsset_t::Type* sourceAsset, const AssetRole& role, GenericAssetRegistration& registration)
        {
            return PortRoleDependency(sourceAsset, role, DestinationAsset_t::EnumEntry, registration)
                .transform(
                    [](XAssetInfoGeneric* dependency) -> typename DestinationAsset_t::Type*
                    {
                        return dependency ? static_cast<typename DestinationAsset_t::Type*>(dependency->m_ptr) : nullptr;
                    });
        }

        [[nodiscard]] bool IsPortedUnderAnotherName() const;
        [[nodiscard]] std::optional<std::string> RequireCapability(RuntimeCapability capability, asset_type_t destinationAssetType) const;
        [[nodiscard]] bool HasCapability(RuntimeCapability capability) const;

        [[nodiscard]] std::optional<std::string> ReserveOutput(asset_type_t assetType, const std::string& assetName) const;
        std::expected<XAssetInfoGeneric*, std::string>
            AddOutput(asset_type_t assetType, const std::string& assetName, GenericAssetRegistration registration) const;

        template<AssetDefinition Asset_t>
        std::expected<XAssetInfo<typename Asset_t::Type>*, std::string> AddOutput(const std::string& assetName, AssetRegistration<Asset_t> registration) const
        {
            return AddOutput(Asset_t::EnumEntry, assetName, std::move(registration))
                .transform(
                    [](XAssetInfoGeneric* output)
                    {
                        return static_cast<XAssetInfo<typename Asset_t::Type>*>(output);
                    });
        }

    private:
        PortingState& m_state;
        const XAssetInfoGeneric& m_source;
        const std::string& m_destination_name;
        const std::shared_ptr<const NameMapping>& m_names;
        AssetCreationContext& m_context;
        Zone& m_destination_zone;
    };
} // namespace porting
