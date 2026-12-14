#pragma once

#include "ConversionContext.h"
#include "Game/IAsset.h"
#include "Pool/XAssetInfo.h"

#include <cassert>
#include <expected>
#include <string>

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
} // namespace porting
