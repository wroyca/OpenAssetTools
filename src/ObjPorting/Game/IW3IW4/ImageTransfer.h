#pragma once

#include "Naming.h"
#include "Porting/DependencyIdentity.h"

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/ConversionContext.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr int MAP_TYPE_2D = 3;
    constexpr int MAP_TYPE_3D = 4;
    constexpr int MAP_TYPE_CUBE = 5;
    constexpr int CATEGORY_WATER = 5;
    constexpr int SEMANTIC_DETAIL_MAP = 3;

    [[nodiscard]] std::optional<std::string> CheckMapType(int mapType);
    constexpr int SEMANTIC_COLOR_MAP = 2;

    [[nodiscard]] std::optional<std::string> CheckSemantic(int semantic);
    [[nodiscard]] int Iw3Semantic(int iw4Semantic);
    [[nodiscard]] std::optional<std::string> CheckMipChain(unsigned width, unsigned height, unsigned depth, bool hasMipMaps);

    [[nodiscard]] unsigned EngineMipCount(unsigned width, unsigned height, unsigned depth, bool hasMipMaps);

    [[nodiscard]] std::expected<size_t, std::string>
        EmbeddedDataSize(int d3dFormat, int mapType, unsigned width, unsigned height, unsigned depth, bool hasMipMaps);

    struct Iwi
    {
        int m_format;
        int m_map_type;
        unsigned m_width;
        unsigned m_height;
        unsigned m_depth;
        bool m_no_picmip;
        bool m_no_mip_maps;
        bool m_streaming;
        bool m_legacy_normals;
        bool m_clamp_u;
        bool m_clamp_v;
        std::array<std::optional<std::uint32_t>, 4> m_payload_size_for_picmip;
        std::vector<std::uint8_t> m_payload;
    };

    [[nodiscard]] int D3DFormatForIwiFormat(int iwiFormat);
    [[nodiscard]] std::string IwiFileName(const std::string& imageName);

    [[nodiscard]] std::expected<Iwi, std::string> ReadIwi(const std::vector<std::uint8_t>& data, int version);
    [[nodiscard]] std::vector<std::uint8_t> WriteIwi(const Iwi& iwi, int version);

    struct ExternalImage
    {
        int m_map_type;
        unsigned m_width;
        unsigned m_height;
        unsigned m_depth;
        int m_d3d_format;
        bool m_has_mip_maps;
    };

    [[nodiscard]] std::expected<int, std::string>
        RuntimeExternalFormat(const ConversionContext& conversion, const std::string& sourceName, int sourceVersion, int loadDefFormat);

    using IwiTransform = std::function<std::optional<std::string>(Iwi& iwi)>;

    [[nodiscard]] std::expected<size_t, std::string> PortExternalImage(const ConversionContext& conversion,
                                                                       const std::string& sourceName,
                                                                       int sourceVersion,
                                                                       int destinationVersion,
                                                                       const ExternalImage& image,
                                                                       const IwiTransform& transform = {});

    [[nodiscard]] std::expected<bool, std::string> PixelsOpaque(int d3dFormat, std::span<const std::uint8_t> pixels);
    [[nodiscard]] std::expected<bool, std::string> ExternalImageOpaque(const ConversionContext& conversion, const std::string& sourceName, int sourceVersion);

    template<typename GfxImage_t>
    std::expected<bool, std::string> ImageOpaque(const ConversionContext& conversion, const GfxImage_t& image, const int sourceVersion)
    {
        if (!image.texture.loadDef)
            return std::unexpected("it has no load definition");

        const auto& loadDef = *image.texture.loadDef;
        if (loadDef.resourceSize > 0)
            return PixelsOpaque(loadDef.format, std::span(reinterpret_cast<const std::uint8_t*>(loadDef.data), static_cast<size_t>(loadDef.resourceSize)));
        if (image.category == CATEGORY_WATER)
            return std::unexpected("its pixels are made by the engine");
        return ExternalImageOpaque(conversion, image.name, sourceVersion);
    }

    [[nodiscard]] std::optional<std::string> CheckStockIwi(
        const ConversionContext& conversion, const std::string& sourceName, int sourceVersion, const std::string& destinationName, int destinationVersion);
    [[nodiscard]] std::optional<std::string> CheckSameExternalPixels(
        const ConversionContext& conversion, const std::string& sourceName, int sourceVersion, const std::string& stockName, int destinationVersion);

    template<typename SourceImage_t, typename DestinationImage_t>
    std::optional<std::string> CheckSameDestinationImage(const ConversionContext& conversion,
                                                         const SourceImage_t& source,
                                                         const DestinationImage_t& stock,
                                                         const int destinationSemantic,
                                                         const int sourceVersion,
                                                         const int destinationVersion)
    {
        if (!source.texture.loadDef || !stock.texture.loadDef)
            return "it has no load definition";

        const auto& sourceDef = *source.texture.loadDef;
        const auto& stockDef = *stock.texture.loadDef;
        if (static_cast<int>(source.mapType) != static_cast<int>(stock.mapType) || source.width != stock.width || source.height != stock.height
            || source.depth != stock.depth || sourceDef.format != stockDef.format || sourceDef.levelCount != stockDef.levelCount)
            return "its description differs from the converted image's";
        if (static_cast<int>(stock.category) != static_cast<int>(source.category) || stock.noPicmip != source.noPicmip
            || stock.picmip.platform[0] != source.picmip.platform[0] || stock.picmip.platform[1] != source.picmip.platform[1] || stock.track != source.track)
            return "its sampling and picmip properties differ from the converted image's";
        if constexpr (requires { stock.useSrgbReads; })
        {
            if (stock.useSrgbReads)
                return "it is read as sRGB";
        }

        const auto sourceSize = static_cast<long long>(sourceDef.resourceSize);
        const auto stockSize = static_cast<long long>(stockDef.resourceSize);
        if (sourceSize != stockSize)
            return "one of the two has its pixels in the fastfile and the other doesn't";
        if (sourceSize > 0)
        {
            if (std::memcmp(sourceDef.data, stockDef.data, static_cast<size_t>(sourceSize)) != 0)
                return "its pixels differ from the converted image's";
            return std::nullopt;
        }
        if (static_cast<int>(source.category) == CATEGORY_WATER)
            return std::nullopt;
        if (static_cast<int>(stock.semantic) != destinationSemantic)
            return "it selects another picmip class and fallback image when its IWI loads";

        return CheckSameExternalPixels(conversion, source.name, sourceVersion, stock.name, destinationVersion);
    }

    constexpr std::size_t MAX_IMAGE_NAME = 63u - std::char_traits<char>::length("images/") - std::char_traits<char>::length(".iwi");

    template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t> IsolationRule ImageIsolation(const ConversionContext& conversion)
    {
        constexpr auto toIw3 = std::is_same_v<typename DestinationAsset_t::Type, IW3::GfxImage>;
        const auto naming = ImageNaming();
        return IsolationRule{
            .m_max_name_length = naming.m_max_name_length,
            .m_kept_prefixes = naming.m_kept_prefixes,
            .m_stock_equivalence =
                [&conversion](const XAssetInfoGeneric& source, const XAssetInfoGeneric& stock, const AssetLookup&) -> std::optional<std::string>
            {
                const auto& sourceImage = *static_cast<const typename SourceAsset_t::Type*>(source.m_ptr);
                const auto& stockImage = *static_cast<const typename DestinationAsset_t::Type*>(stock.m_ptr);
                const auto semantic = toIw3 ? Iw3Semantic(sourceImage.semantic) : static_cast<int>(sourceImage.semantic);
                return CheckSameDestinationImage(conversion, sourceImage, stockImage, semantic, toIw3 ? 8 : 6, toIw3 ? 6 : 8);
            },
            .m_resource_conflict = [&conversion](const XAssetInfoGeneric& source) -> std::optional<std::string>
            {
                const auto& sourceImage = *static_cast<const typename SourceAsset_t::Type*>(source.m_ptr);
                if (!sourceImage.texture.loadDef || static_cast<long long>(sourceImage.texture.loadDef->resourceSize) != 0
                    || static_cast<int>(sourceImage.category) == CATEGORY_WATER)
                    return std::nullopt;
                return CheckStockIwi(conversion, sourceImage.name, toIw3 ? 8 : 6, sourceImage.name, toIw3 ? 6 : 8);
            },
        };
    }

    [[nodiscard]] bool IsBuiltinImage(std::string_view name, GameId destinationGame);
    [[nodiscard]] DependencyIdentity TextureImageIdentity(std::string_view name, GameId destinationGame);

    template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
    std::expected<typename DestinationAsset_t::Type*, std::string>
        PortTextureImage(ConversionContext& conversion, const typename SourceAsset_t::Type* image, GenericAssetRegistration& registration)
    {
        const auto unprefixed = image && image->name ? std::string_view(image->name).substr(image->name[0] == ',' ? 1 : 0) : std::string_view();
        if (!image || !image->name || TextureImageIdentity(unprefixed, conversion.GetDestinationZone().m_game_id).m_kind != IdentityKind::STOCK)
            return conversion.PortIsolatedDependency<SourceAsset_t, DestinationAsset_t>(
                image, ImageIsolation<SourceAsset_t, DestinationAsset_t>(conversion), registration);

        const std::string name(std::string_view(image->name).substr(image->name[0] == ',' ? 1 : 0));
        const auto sourceAsset = conversion.ResolveSourceDependency(SourceAsset_t::EnumEntry, image);
        if (!sourceAsset)
            return std::unexpected(std::format(R"(the engine image "{}" could not be resolved: {})", name, sourceAsset.error()));
        if ((*sourceAsset)->IsReference())
            return std::unexpected(std::format(R"(the engine image "{}" is only a reference in the source scope)", name));

        const auto& source = *static_cast<const typename SourceAsset_t::Type*>((*sourceAsset)->m_ptr);
        return conversion.UseDestinationStock<DestinationAsset_t>(
            name,
            [&conversion, &source](const typename DestinationAsset_t::Type& stock, const AssetLookup&)
            {
                constexpr auto toIw3 = std::is_same_v<typename DestinationAsset_t::Type, IW3::GfxImage>;
                const auto semantic = toIw3 ? Iw3Semantic(source.semantic) : static_cast<int>(source.semantic);
                return CheckSameDestinationImage(conversion, source, stock, semantic, toIw3 ? 8 : 6, toIw3 ? 6 : 8);
            },
            registration,
            StockUse::REFER);
    }

    [[nodiscard]] std::optional<std::string>
        CheckIwiDescribes(const Iwi& iwi, int mapType, unsigned width, unsigned height, unsigned depth, int d3dFormat, bool hasMipMaps);
} // namespace porting::iw3_iw4
