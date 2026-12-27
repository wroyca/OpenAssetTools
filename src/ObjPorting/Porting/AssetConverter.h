#pragma once

#include "ConversionContext.h"
#include "DependencyIdentity.h"
#include "Game/IAsset.h"
#include "Pool/XAssetInfo.h"

#include <cassert>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace porting
{
    class IAssetConverter
    {
    public:
        IAssetConverter() = default;
        virtual ~IAssetConverter() = default;
        IAssetConverter(const IAssetConverter& other) = default;
        IAssetConverter(IAssetConverter&& other) noexcept = default;
        IAssetConverter& operator=(const IAssetConverter& other) = default;
        IAssetConverter& operator=(IAssetConverter&& other) noexcept = default;

        [[nodiscard]] virtual asset_type_t GetDestinationAssetType() const = 0;

        [[nodiscard]] virtual std::expected<XAssetInfoGeneric*, std::string> Convert(const XAssetInfoGeneric& sourceAsset,
                                                                                     ConversionContext& conversion) const = 0;

        [[nodiscard]] virtual std::vector<std::pair<asset_type_t, std::string>> NamedDependencies([[maybe_unused]] const XAssetInfoGeneric& sourceAsset) const
        {
            return {};
        }

        [[nodiscard]] virtual std::vector<std::pair<asset_type_t, std::string>> ScopedNamedDependencies(const XAssetInfoGeneric& sourceAsset,
                                                                                                        [[maybe_unused]] const IdentityQuery& query) const
        {
            return NamedDependencies(sourceAsset);
        }

        [[nodiscard]] virtual std::vector<DependencyIdentity> IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                                           [[maybe_unused]] asset_type_t dependencyType,
                                                                           [[maybe_unused]] const std::string& dependencyName,
                                                                           [[maybe_unused]] const IdentityQuery& query) const
        {
            return {Dependency()};
        }

        [[nodiscard]] virtual std::vector<std::string> ResourceDependencies([[maybe_unused]] const XAssetInfoGeneric& sourceAsset) const
        {
            return {};
        }

        [[nodiscard]] virtual std::string PrivateNameSuffix() const
        {
            return {};
        }

        [[nodiscard]] virtual std::string PublicDestinationName(const std::string& sourceName) const
        {
            return sourceName;
        }

        [[nodiscard]] virtual bool ComparesWithStock() const
        {
            return false;
        }

        [[nodiscard]] virtual bool IsMapOwned() const
        {
            return false;
        }

        [[nodiscard]] virtual std::optional<std::string> CompareWithStock([[maybe_unused]] const XAssetInfoGeneric& converted,
                                                                          [[maybe_unused]] const AssetLookup& convertedLookup,
                                                                          [[maybe_unused]] const XAssetInfoGeneric& stock,
                                                                          [[maybe_unused]] const AssetLookup& stockLookup) const
        {
            return "its equivalence to destination stock is not established";
        }
    };

    template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t> class AssetConverter : public IAssetConverter
    {
    public:
        [[nodiscard]] asset_type_t GetDestinationAssetType() const override
        {
            return DestinationAsset_t::EnumEntry;
        }

        [[nodiscard]] std::expected<XAssetInfoGeneric*, std::string> Convert(const XAssetInfoGeneric& sourceAsset, ConversionContext& conversion) const override
        {
            assert(sourceAsset.m_type == SourceAsset_t::EnumEntry);

            return ConvertAsset(static_cast<const XAssetInfo<typename SourceAsset_t::Type>&>(sourceAsset), conversion)
                .transform(
                    [](XAssetInfo<typename DestinationAsset_t::Type>* convertedAsset) -> XAssetInfoGeneric*
                    {
                        return convertedAsset;
                    });
        }

    protected:
        [[nodiscard]] virtual std::expected<XAssetInfo<typename DestinationAsset_t::Type>*, std::string>
            ConvertAsset(const XAssetInfo<typename SourceAsset_t::Type>& source, ConversionContext& conversion) const = 0;
    };

    [[nodiscard]] const IAssetConverter* FindAssetConverter(GameId sourceGame, GameId destinationGame, asset_type_t sourceAssetType);
    [[nodiscard]] const IAssetConverter* FindAssetConverter(GameId sourceGame, GameId destinationGame, const XAssetInfoGeneric& sourceAsset);
} // namespace porting
