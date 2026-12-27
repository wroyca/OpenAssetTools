#include "ImageTransfer.h"

#include "Image/D3DFormat.h"
#include "Image/ImageCommon.h"
#include "Image/ImageFormat.h"
#include "Image/IwiTypes.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::array ENGINE_SIZED_FORMATS{
            oat::D3DFMT_A8R8G8B8,
            oat::D3DFMT_X8R8G8B8,
            oat::D3DFMT_A8,
            oat::D3DFMT_L8,
            oat::D3DFMT_A8L8,
            oat::D3DFMT_DXT1,
            oat::D3DFMT_DXT3,
            oat::D3DFMT_DXT5,
        };

        constexpr size_t IWI6_HEADER_SIZE = sizeof(image::IwiVersionHeader) + sizeof(image::iwi6::IwiHeader);
        constexpr size_t IWI8_HEADER_SIZE = sizeof(image::IwiVersionHeader) + sizeof(image::iwi8::IwiHeader);

        constexpr std::uint32_t IWI8_METADATA_FLAGS = image::iwi8::IMG_FLAG_ALPHA_WEIGHTED_COLORS | image::iwi8::IMG_FLAG_DXTC_APPROX_WEIGHTS
                                                      | image::iwi8::IMG_FLAG_GAMMA_2 | image::iwi8::IMG_FLAG_NORMALMAP
                                                      | image::iwi8::IMG_FLAG_INTENSITY_TO_ALPHA;
        constexpr std::uint32_t IWI8_USAGE_FLAGS = image::iwi8::IMG_FLAG_DYNAMIC | image::iwi8::IMG_FLAG_RENDER_TARGET | image::iwi8::IMG_FLAG_SYSTEMMEM;
        constexpr std::uint32_t IWI8_KNOWN_FLAGS = image::iwi8::IMG_FLAG_NOPICMIP | image::iwi8::IMG_FLAG_NOMIPMAPS | image::iwi8::IMG_FLAG_STREAMING
                                                   | image::iwi8::IMG_FLAG_LEGACY_NORMALS | image::iwi8::IMG_FLAG_CLAMP_U | image::iwi8::IMG_FLAG_CLAMP_V
                                                   | image::iwi8::IMG_FLAG_MAPTYPE_MASK | IWI8_METADATA_FLAGS | IWI8_USAGE_FLAGS;

        bool IsWaveletFormat(const int iwiFormat)
        {
            return iwiFormat >= static_cast<int>(image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_RGBA)
                   && iwiFormat <= static_cast<int>(image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_ALPHA);
        }

        size_t IwiMipSize(const Iwi& iwi, const unsigned mipLevel)
        {
            const size_t width = std::max(1u, iwi.m_width >> mipLevel);
            const size_t height = std::max(1u, iwi.m_height >> mipLevel);
            const size_t depth = std::max(1u, iwi.m_depth >> mipLevel);
            const auto faceCount = iwi.m_map_type == MAP_TYPE_CUBE ? 6uz : 1uz;

            size_t size;
            switch (static_cast<image::iwi6::IwiFormat>(iwi.m_format))
            {
            case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_RGBA:
                size = width * height * depth * 4uz;
                break;
            case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_RGB:
                size = width * height * depth * 3uz;
                break;
            case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_LUMINANCE_ALPHA:
                size = width * height * depth * 2uz;
                break;
            case image::iwi6::IwiFormat::IMG_FORMAT_DXT1:
                size = ((width + 3uz) / 4uz) * ((height + 3uz) / 4uz) * depth * 8uz;
                break;
            case image::iwi6::IwiFormat::IMG_FORMAT_DXT3:
            case image::iwi6::IwiFormat::IMG_FORMAT_DXT5:
                size = ((width + 3uz) / 4uz) * ((height + 3uz) / 4uz) * depth * 16uz;
                break;
            default:
                size = width * height * depth;
                break;
            }

            return size * faceCount;
        }

        std::optional<std::string> CheckPayload(const Iwi& iwi, const size_t headerSize)
        {
            for (auto level = 0u; level < iwi.m_payload_size_for_picmip.size(); level++)
            {
                if (iwi.m_payload_size_for_picmip[level].value_or(0u) > iwi.m_payload.size())
                    return std::format("its file size for picmip {} lies beyond the end of the file", level);
            }

            if (iwi.m_payload_size_for_picmip[0] != iwi.m_payload.size())
                return std::format("its file size for picmip 0 is not the {} bytes of the file", iwi.m_payload.size() + headerSize);

            if (IsWaveletFormat(iwi.m_format))
            {
                for (auto level = 1u; level < iwi.m_payload_size_for_picmip.size(); level++)
                {
                    if (iwi.m_payload_size_for_picmip[level] && *iwi.m_payload_size_for_picmip[level] > *iwi.m_payload_size_for_picmip[0])
                        return std::format("its file size for picmip {} exceeds the one for picmip 0", level);
                }

                return std::nullopt;
            }

            const auto mipCount = EngineMipCount(iwi.m_width, iwi.m_height, iwi.m_depth, !iwi.m_no_mip_maps);
            auto remaining = 0uz;
            for (auto level = mipCount; level-- > 0u;)
            {
                remaining += IwiMipSize(iwi, level);
                if (level < iwi.m_payload_size_for_picmip.size() && iwi.m_payload_size_for_picmip[level] != remaining)
                    return std::format("its file size for picmip {} is {} while its mips up to that level take {} bytes",
                                       level,
                                       iwi.m_payload_size_for_picmip[level].value_or(0u) + headerSize,
                                       remaining + headerSize);
            }

            if (remaining != iwi.m_payload.size())
                return std::format("it has {} bytes of pixels while its description needs {}", iwi.m_payload.size(), remaining);

            return std::nullopt;
        }

        template<typename Header_t> std::optional<std::string> ReadHeader(const std::vector<std::uint8_t>& data, Header_t& header)
        {
            if (data.size() < sizeof(image::IwiVersionHeader) + sizeof(Header_t))
                return "it is shorter than an IWI header";

            std::memcpy(&header, data.data() + sizeof(image::IwiVersionHeader), sizeof(Header_t));
            return std::nullopt;
        }
    } // namespace

    std::optional<std::string> CheckMapType(const int mapType)
    {
        if (mapType == MAP_TYPE_2D || mapType == MAP_TYPE_3D || mapType == MAP_TYPE_CUBE)
            return std::nullopt;

        return std::format("mapType {} is not a 2D, 3D or cube texture", mapType);
    }

    std::optional<std::string> CheckSemantic(const int semantic)
    {
        if (semantic != SEMANTIC_DETAIL_MAP)
            return std::nullopt;

        return std::format("semantic {} is a detail map in IW4, which takes the colour map picmip, while IW3 gives that semantic no picmip", semantic);
    }

    bool IsBuiltinImage(const std::string_view name, const GameId destinationGame)
    {
        if (name == "$identitynormalmap" || name == "$white" || name == "$black" || name == "$black_3d" || name == "$black_cube" || name == "$gray")
            return true;
        return destinationGame == GameId::IW3 && (name == "$pixelcostcolorcode" || name == "$outdoor");
    }

    DependencyIdentity TextureImageIdentity(const std::string_view name, const GameId destinationGame)
    {
        return IsBuiltinImage(name, destinationGame) ? Stock() : Isolated(ImageNaming());
    }

    int Iw3Semantic(const int iw4Semantic)
    {
        return iw4Semantic == SEMANTIC_DETAIL_MAP ? SEMANTIC_COLOR_MAP : iw4Semantic;
    }

    std::optional<std::string> CheckMipChain(const unsigned width, const unsigned height, const unsigned depth, const bool hasMipMaps)
    {
        const auto largest = std::max({width, height, depth});
        if (!hasMipMaps || std::has_single_bit(largest))
            return std::nullopt;

        return std::format("it has mips while its largest dimension {} is not a power of two, and the engines upload one mip more than such a texture has",
                           largest);
    }

    unsigned EngineMipCount(const unsigned width, const unsigned height, const unsigned depth, const bool hasMipMaps)
    {
        if (!hasMipMaps)
            return 1u;

        auto count = 1u;
        for (auto size = 1u; size < width || size < height || size < depth; size *= 2u)
            count++;

        return count;
    }

    std::expected<size_t, std::string>
        EmbeddedDataSize(const int d3dFormat, const int mapType, const unsigned width, const unsigned height, const unsigned depth, const bool hasMipMaps)
    {
        if (!std::ranges::contains(ENGINE_SIZED_FORMATS, d3dFormat))
            return std::unexpected(std::format("its pixel format {} is not one whose layout is known", d3dFormat));

        const image::ImageFormat* format = nullptr;
        for (const auto* candidate : image::format::ALL)
        {
            if (candidate && static_cast<int>(candidate->GetD3DFormat()) == d3dFormat)
                format = candidate;
        }

        if (!format)
            return std::unexpected(std::format("its pixel format {} is not one whose layout is known", d3dFormat));

        const auto faceCount = mapType == MAP_TYPE_CUBE ? 6u : 1u;
        const auto mipCount = EngineMipCount(width, height, depth, hasMipMaps);

        auto size = 0uz;
        for (auto mipLevel = 0u; mipLevel < mipCount; mipLevel++)
            size += format->GetSizeOfMipLevel(mipLevel, width, height, depth) * faceCount;

        return size;
    }

    int D3DFormatForIwiFormat(const int iwiFormat)
    {
        switch (static_cast<image::iwi6::IwiFormat>(iwiFormat))
        {
        case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_RGBA:
        case image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_RGBA:
            return oat::D3DFMT_A8R8G8B8;
        case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_RGB:
        case image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_RGB:
            return oat::D3DFMT_X8R8G8B8;
        case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_LUMINANCE_ALPHA:
        case image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_LUMINANCE_ALPHA:
            return oat::D3DFMT_A8L8;
        case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_LUMINANCE:
        case image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_LUMINANCE:
            return oat::D3DFMT_L8;
        case image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_ALPHA:
        case image::iwi6::IwiFormat::IMG_FORMAT_WAVELET_ALPHA:
            return oat::D3DFMT_A8;
        case image::iwi6::IwiFormat::IMG_FORMAT_DXT1:
            return oat::D3DFMT_DXT1;
        case image::iwi6::IwiFormat::IMG_FORMAT_DXT3:
            return oat::D3DFMT_DXT3;
        case image::iwi6::IwiFormat::IMG_FORMAT_DXT5:
            return oat::D3DFMT_DXT5;
        default:
            return 0;
        }
    }

    std::string IwiFileName(const std::string& imageName)
    {
        return image::GetFileNameForAsset(imageName, ".iwi");
    }

    std::expected<Iwi, std::string> ReadIwi(const std::vector<std::uint8_t>& data, const int version)
    {
        if (data.size() < sizeof(image::IwiVersionHeader) || data[0] != 'I' || data[1] != 'W' || data[2] != 'i')
            return std::unexpected("it is not an IWI file");
        if (data[3] != version)
            return std::unexpected(std::format("it is IWI version {} where version {} is expected", static_cast<int>(data[3]), version));

        Iwi iwi{};
        size_t headerSize;
        std::array<std::uint32_t, 4> fileSizeForPicmip{};
        if (version == 6)
        {
            image::iwi6::IwiHeader header{};
            if (auto error = ReadHeader(data, header))
                return std::unexpected(std::move(*error));

            const auto flags = static_cast<std::uint8_t>(header.flags);
            if ((flags & image::iwi6::IMG_FLAG_CUBEMAP) && (flags & image::iwi6::IMG_FLAG_VOLMAP))
                return std::unexpected(std::format("its flags {:#x} make it both a cube and a volume", flags));

            headerSize = IWI6_HEADER_SIZE;
            iwi.m_format = header.format;
            iwi.m_map_type = flags & image::iwi6::IMG_FLAG_CUBEMAP ? MAP_TYPE_CUBE : flags & image::iwi6::IMG_FLAG_VOLMAP ? MAP_TYPE_3D : MAP_TYPE_2D;
            iwi.m_width = header.dimensions[0];
            iwi.m_height = header.dimensions[1];
            iwi.m_depth = header.dimensions[2];
            iwi.m_no_picmip = flags & image::iwi6::IMG_FLAG_NOPICMIP;
            iwi.m_no_mip_maps = flags & image::iwi6::IMG_FLAG_NOMIPMAPS;
            iwi.m_streaming = flags & image::iwi6::IMG_FLAG_STREAMING;
            iwi.m_legacy_normals = flags & image::iwi6::IMG_FLAG_LEGACY_NORMALS;
            iwi.m_clamp_u = flags & image::iwi6::IMG_FLAG_CLAMP_U;
            iwi.m_clamp_v = flags & image::iwi6::IMG_FLAG_CLAMP_V;
            std::ranges::copy(header.fileSizeForPicmip, fileSizeForPicmip.begin());
        }
        else if (version == 8)
        {
            image::iwi8::IwiHeader header{};
            if (auto error = ReadHeader(data, header))
                return std::unexpected(std::move(*error));

            const auto flags = header.flags;
            if (flags & ~IWI8_KNOWN_FLAGS)
                return std::unexpected(std::format("its flags {:#x} have bits whose meaning is unknown", flags));
            if (flags & IWI8_USAGE_FLAGS)
                return std::unexpected(
                    std::format("its flags {:#x} ask for a dynamic, render target or system memory texture, which IWI version 6 can't", flags));

            const auto mapType = flags & image::iwi8::IMG_FLAG_MAPTYPE_MASK;
            if (mapType == image::iwi8::IMG_FLAG_MAPTYPE_1D)
                return std::unexpected("it is a 1D texture");

            headerSize = IWI8_HEADER_SIZE;
            iwi.m_format = header.format;
            iwi.m_map_type = mapType == image::iwi8::IMG_FLAG_MAPTYPE_CUBE ? MAP_TYPE_CUBE
                             : mapType == image::iwi8::IMG_FLAG_MAPTYPE_3D ? MAP_TYPE_3D
                                                                           : MAP_TYPE_2D;
            iwi.m_width = header.dimensions[0];
            iwi.m_height = header.dimensions[1];
            iwi.m_depth = header.dimensions[2];
            iwi.m_no_picmip = flags & image::iwi8::IMG_FLAG_NOPICMIP;
            iwi.m_no_mip_maps = flags & image::iwi8::IMG_FLAG_NOMIPMAPS;
            iwi.m_streaming = flags & image::iwi8::IMG_FLAG_STREAMING;
            iwi.m_legacy_normals = flags & image::iwi8::IMG_FLAG_LEGACY_NORMALS;
            iwi.m_clamp_u = flags & image::iwi8::IMG_FLAG_CLAMP_U;
            iwi.m_clamp_v = flags & image::iwi8::IMG_FLAG_CLAMP_V;
            std::ranges::copy(header.fileSizeForPicmip, fileSizeForPicmip.begin());
        }
        else
        {
            return std::unexpected(std::format("IWI version {} is neither IW3's nor IW4's", version));
        }

        if (D3DFormatForIwiFormat(iwi.m_format) == 0)
            return std::unexpected(std::format("its IWI format {} is not one both engines load", iwi.m_format));

        for (const auto dimension : {iwi.m_width, iwi.m_height, iwi.m_depth})
        {
            if (dimension == 0u || dimension > 0x7FFFu)
                return std::unexpected(std::format("its dimensions {}x{}x{} are out of range", iwi.m_width, iwi.m_height, iwi.m_depth));
        }

        if (auto error = CheckMipChain(iwi.m_width, iwi.m_height, iwi.m_depth, !iwi.m_no_mip_maps))
            return std::unexpected(std::move(*error));

        for (auto level = 0u; level < fileSizeForPicmip.size(); level++)
        {
            if (fileSizeForPicmip[level] >= headerSize)
                iwi.m_payload_size_for_picmip[level] = static_cast<std::uint32_t>(fileSizeForPicmip[level] - headerSize);
        }

        iwi.m_payload.assign(data.begin() + static_cast<std::ptrdiff_t>(std::min(headerSize, data.size())), data.end());
        if (auto error = CheckPayload(iwi, headerSize))
            return std::unexpected(std::move(*error));

        return iwi;
    }

    std::vector<std::uint8_t> WriteIwi(const Iwi& iwi, const int version)
    {
        const auto headerSize = version == 6 ? IWI6_HEADER_SIZE : IWI8_HEADER_SIZE;
        std::vector<std::uint8_t> data(headerSize + iwi.m_payload.size());
        data[0] = 'I';
        data[1] = 'W';
        data[2] = 'i';
        data[3] = static_cast<std::uint8_t>(version);

        std::array<std::uint32_t, 4> fileSizeForPicmip{};
        for (auto level = 0u; level < fileSizeForPicmip.size(); level++)
            fileSizeForPicmip[level] =
                iwi.m_payload_size_for_picmip[level] ? static_cast<std::uint32_t>(*iwi.m_payload_size_for_picmip[level] + headerSize) : 0u;

        if (version == 6)
        {
            image::iwi6::IwiHeader header{};
            auto flags = 0u;
            flags |= iwi.m_no_picmip ? image::iwi6::IMG_FLAG_NOPICMIP : 0u;
            flags |= iwi.m_no_mip_maps ? image::iwi6::IMG_FLAG_NOMIPMAPS : 0u;
            flags |= iwi.m_map_type == MAP_TYPE_CUBE ? image::iwi6::IMG_FLAG_CUBEMAP : 0u;
            flags |= iwi.m_map_type == MAP_TYPE_3D ? image::iwi6::IMG_FLAG_VOLMAP : 0u;
            flags |= iwi.m_streaming ? image::iwi6::IMG_FLAG_STREAMING : 0u;
            flags |= iwi.m_legacy_normals ? image::iwi6::IMG_FLAG_LEGACY_NORMALS : 0u;
            flags |= iwi.m_clamp_u ? image::iwi6::IMG_FLAG_CLAMP_U : 0u;
            flags |= iwi.m_clamp_v ? image::iwi6::IMG_FLAG_CLAMP_V : 0u;
            header.format = static_cast<std::int8_t>(iwi.m_format);
            header.flags = static_cast<std::int8_t>(flags);
            header.dimensions[0] = static_cast<std::uint16_t>(iwi.m_width);
            header.dimensions[1] = static_cast<std::uint16_t>(iwi.m_height);
            header.dimensions[2] = static_cast<std::uint16_t>(iwi.m_depth);
            std::ranges::copy(fileSizeForPicmip, header.fileSizeForPicmip);
            std::memcpy(data.data() + sizeof(image::IwiVersionHeader), &header, sizeof(header));
        }
        else
        {
            image::iwi8::IwiHeader header{};
            auto flags = 0u;
            flags |= iwi.m_no_picmip ? image::iwi8::IMG_FLAG_NOPICMIP : 0u;
            flags |= iwi.m_no_mip_maps ? image::iwi8::IMG_FLAG_NOMIPMAPS : 0u;
            flags |= iwi.m_map_type == MAP_TYPE_CUBE ? image::iwi8::IMG_FLAG_MAPTYPE_CUBE : 0u;
            flags |= iwi.m_map_type == MAP_TYPE_3D ? image::iwi8::IMG_FLAG_MAPTYPE_3D : 0u;
            flags |= iwi.m_streaming ? image::iwi8::IMG_FLAG_STREAMING : 0u;
            flags |= iwi.m_legacy_normals ? image::iwi8::IMG_FLAG_LEGACY_NORMALS : 0u;
            flags |= iwi.m_clamp_u ? image::iwi8::IMG_FLAG_CLAMP_U : 0u;
            flags |= iwi.m_clamp_v ? image::iwi8::IMG_FLAG_CLAMP_V : 0u;
            header.flags = flags;
            header.format = static_cast<std::int8_t>(iwi.m_format);
            header.dimensions[0] = static_cast<std::uint16_t>(iwi.m_width);
            header.dimensions[1] = static_cast<std::uint16_t>(iwi.m_height);
            header.dimensions[2] = static_cast<std::uint16_t>(iwi.m_depth);
            std::ranges::copy(fileSizeForPicmip, header.fileSizeForPicmip);
            std::memcpy(data.data() + sizeof(image::IwiVersionHeader), &header, sizeof(header));
        }

        std::ranges::copy(iwi.m_payload, data.begin() + static_cast<std::ptrdiff_t>(headerSize));
        return data;
    }

    std::optional<std::string> CheckIwiDescribes(
        const Iwi& iwi, const int mapType, const unsigned width, const unsigned height, const unsigned depth, const int d3dFormat, const bool hasMipMaps)
    {
        if (iwi.m_width != width || iwi.m_height != height || iwi.m_depth != depth)
            return std::format("its IWI is {}x{}x{} while the image is {}x{}x{}", iwi.m_width, iwi.m_height, iwi.m_depth, width, height, depth);
        if (iwi.m_map_type != mapType)
            return std::format("its IWI has mapType {} while the image has {}", iwi.m_map_type, mapType);
        if (D3DFormatForIwiFormat(iwi.m_format) != d3dFormat)
            return std::format("its IWI format {} loads as pixel format {} while the image's load definition has {}",
                               iwi.m_format,
                               D3DFormatForIwiFormat(iwi.m_format),
                               d3dFormat);
        if (iwi.m_no_mip_maps == hasMipMaps)
            return std::format("its IWI has {} while the image's load definition has {}", hasMipMaps ? "no mips" : "mips", hasMipMaps ? "mips" : "none");

        return std::nullopt;
    }

    std::expected<int, std::string>
        RuntimeExternalFormat(const ConversionContext& conversion, const std::string& sourceName, const int sourceVersion, const int loadDefFormat)
    {
        const auto sourcePath = IwiFileName(sourceName);
        auto sourceData = conversion.ReadSourceResource(sourcePath);
        if (!sourceData)
            return std::unexpected(std::format("its pixels could not be read: {}", sourceData.error()));
        const auto iwi = ReadIwi(*sourceData, sourceVersion);
        if (!iwi)
            return std::unexpected(std::format(R"(its pixels in "{}" can't be ported: {})", sourcePath, iwi.error()));

        const auto runtime = D3DFormatForIwiFormat(iwi->m_format);
        const auto blockPair = [](const int a, const int b)
        {
            return (a == oat::D3DFMT_DXT3 && b == oat::D3DFMT_DXT5) || (a == oat::D3DFMT_DXT5 && b == oat::D3DFMT_DXT3);
        };
        if (blockPair(runtime, loadDefFormat))
            return runtime;
        return loadDefFormat;
    }

    std::expected<size_t, std::string> PortExternalImage(const ConversionContext& conversion,
                                                         const std::string& sourceName,
                                                         const int sourceVersion,
                                                         const int destinationVersion,
                                                         const ExternalImage& image,
                                                         const IwiTransform& transform)
    {
        const auto sourcePath = IwiFileName(sourceName);
        auto sourceData = conversion.ReadSourceResource(sourcePath);
        if (!sourceData)
            return std::unexpected(std::format("its pixels could not be read: {}", sourceData.error()));

        auto iwi = ReadIwi(*sourceData, sourceVersion);
        if (!iwi)
            return std::unexpected(std::format(R"(its pixels in "{}" can't be ported: {})", sourcePath, iwi.error()));

        if (auto error = CheckIwiDescribes(*iwi, image.m_map_type, image.m_width, image.m_height, image.m_depth, image.m_d3d_format, image.m_has_mip_maps))
            return std::unexpected(std::format(R"(it doesn't describe its pixels in "{}": {})", sourcePath, *error));

        const auto cardMemory = EmbeddedDataSize(image.m_d3d_format, image.m_map_type, image.m_width, image.m_height, image.m_depth, image.m_has_mip_maps);
        if (!cardMemory)
            return std::unexpected(cardMemory.error());

        if (transform)
        {
            if (auto error = transform(*iwi))
                return std::unexpected(std::move(*error));
        }

        const auto destinationPath = IwiFileName(conversion.GetDestinationName());
        auto destinationData = WriteIwi(*iwi, destinationVersion);
        if (const auto stock = conversion.ReadDestinationStockResource(destinationPath); stock && *stock != destinationData)
            return std::unexpected(std::format(R"(its pixels would replace the destination stock IWI "{}", which holds other pixels)", destinationPath));
        if (auto error = conversion.AddDestinationResource(destinationPath, std::move(destinationData)))
            return std::unexpected(std::format(R"(its pixels can't be written to "{}": {})", destinationPath, *error));

        return *cardMemory;
    }

    std::optional<std::string> CheckStockIwi(const ConversionContext& conversion,
                                             const std::string& sourceName,
                                             const int sourceVersion,
                                             const std::string& destinationName,
                                             const int destinationVersion)
    {
        const auto destinationPath = IwiFileName(destinationName);
        const auto stockData = conversion.ReadDestinationStockResource(destinationPath);
        if (!stockData)
            return std::nullopt;

        auto sourceData = conversion.ReadSourceResource(IwiFileName(sourceName));
        if (!sourceData)
            return std::nullopt;
        const auto iwi = ReadIwi(*sourceData, sourceVersion);
        if (!iwi || WriteIwi(*iwi, destinationVersion) == *stockData)
            return std::nullopt;

        return std::format(R"(the destination stock IWI "{}", which holds other pixels)", destinationPath);
    }

    std::optional<std::string> CheckSameExternalPixels(
        const ConversionContext& conversion, const std::string& sourceName, const int sourceVersion, const std::string& stockName, const int destinationVersion)
    {
        const auto stockPath = IwiFileName(stockName);
        const auto stockData = conversion.ReadDestinationStockResource(stockPath);
        if (!stockData)
            return std::format(R"(its pixels in "{}" aren't among the destination stock resources)", stockPath);

        auto sourceData = conversion.ReadSourceResource(IwiFileName(sourceName));
        if (!sourceData)
            return std::format("the converted image's pixels could not be read: {}", sourceData.error());

        const auto iwi = ReadIwi(*sourceData, sourceVersion);
        if (!iwi)
            return std::format("the converted image's pixels can't be read: {}", iwi.error());
        if (WriteIwi(*iwi, destinationVersion) != *stockData)
            return std::format(R"(its IWI "{}" differs from the converted image's)", stockPath);

        return std::nullopt;
    }

    std::expected<bool, std::string> PixelsOpaque(const int d3dFormat, const std::span<const std::uint8_t> pixels)
    {
        const auto stride = [d3dFormat]() -> size_t
        {
            switch (d3dFormat)
            {
            case oat::D3DFMT_A8R8G8B8:
                return 4;
            case oat::D3DFMT_A8L8:
                return 2;
            case oat::D3DFMT_A8:
                return 1;
            case oat::D3DFMT_DXT1:
                return 8;
            case oat::D3DFMT_DXT3:
            case oat::D3DFMT_DXT5:
                return 16;
            default:
                return 0;
            }
        }();

        if (d3dFormat == oat::D3DFMT_X8R8G8B8 || d3dFormat == oat::D3DFMT_L8)
            return true;
        if (stride == 0)
            return std::unexpected(std::format("its format {:#x} has no known alpha", d3dFormat));
        if (pixels.size() % stride != 0)
            return std::unexpected(std::format("its {} bytes of pixels are not whole {}-byte units of its format", pixels.size(), stride));

        for (auto offset = 0uz; offset < pixels.size(); offset += stride)
        {
            const auto unit = pixels.subspan(offset, stride);
            switch (d3dFormat)
            {
            case oat::D3DFMT_A8R8G8B8:
                if (unit[3] != 0xff)
                    return false;
                break;
            case oat::D3DFMT_A8L8:
                if (unit[1] != 0xff)
                    return false;
                break;
            case oat::D3DFMT_A8:
                if (unit[0] != 0xff)
                    return false;
                break;
            case oat::D3DFMT_DXT1:
            {
                const auto color0 = static_cast<unsigned>(unit[0] | (unit[1] << 8));
                const auto color1 = static_cast<unsigned>(unit[2] | (unit[3] << 8));
                if (color0 > color1)
                    break;
                for (auto texel = 0u; texel < 16u; texel++)
                {
                    if (((unit[4 + texel / 4] >> (2 * (texel % 4))) & 3u) == 3u)
                        return false;
                }
                break;
            }
            case oat::D3DFMT_DXT3:
                if (std::ranges::any_of(unit.first(8),
                                        [](const std::uint8_t alpha)
                                        {
                                            return alpha != 0xff;
                                        }))
                    return false;
                break;
            case oat::D3DFMT_DXT5:
            {
                const unsigned alpha0 = unit[0];
                const unsigned alpha1 = unit[1];
                std::array<unsigned, 8> table{alpha0, alpha1};
                if (alpha0 > alpha1)
                {
                    for (auto i = 1u; i < 7u; i++)
                        table[i + 1] = ((7u - i) * alpha0 + i * alpha1) / 7u;
                }
                else
                {
                    for (auto i = 1u; i < 5u; i++)
                        table[i + 1] = ((5u - i) * alpha0 + i * alpha1) / 5u;
                    table[6] = 0u;
                    table[7] = 0xffu;
                }

                std::uint64_t indices = 0;
                for (auto i = 0u; i < 6u; i++)
                    indices |= static_cast<std::uint64_t>(unit[2 + i]) << (8u * i);
                for (auto texel = 0u; texel < 16u; texel++)
                {
                    if (table[(indices >> (3u * texel)) & 7u] != 0xffu)
                        return false;
                }
                break;
            }
            default:
                break;
            }
        }

        return true;
    }

    std::expected<bool, std::string> ExternalImageOpaque(const ConversionContext& conversion, const std::string& sourceName, const int sourceVersion)
    {
        const auto sourcePath = IwiFileName(sourceName);
        auto sourceData = conversion.ReadSourceResource(sourcePath);
        if (!sourceData)
            return std::unexpected(std::format("its pixels could not be read: {}", sourceData.error()));

        auto iwi = ReadIwi(*sourceData, sourceVersion);
        if (!iwi)
            return std::unexpected(std::format(R"(its pixels in "{}" can't be read: {})", sourcePath, iwi.error()));

        const auto d3dFormat = D3DFormatForIwiFormat(iwi->m_format);
        if (iwi->m_format == static_cast<int>(image::iwi6::IwiFormat::IMG_FORMAT_BITMAP_RGB))
            return true;
        return PixelsOpaque(d3dFormat, iwi->m_payload);
    }
} // namespace porting::iw3_iw4
