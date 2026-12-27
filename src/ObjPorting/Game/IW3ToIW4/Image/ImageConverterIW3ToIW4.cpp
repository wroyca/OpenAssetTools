#include "ImageConverterIW3ToIW4.h"

#include "Game/IW3IW4/ImageTransfer.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr unsigned char IW3_FLAG_NOMIPMAPS = 1u << 1u;
        constexpr unsigned char IW3_FLAG_CUBEMAP = 1u << 2u;
        constexpr unsigned char IW3_FLAG_VOLMAP = 1u << 3u;
        constexpr int IW4_FLAG_NOMIPMAPS = 1 << 1;
        constexpr int IW4_FLAG_MAPTYPE_CUBE = 1 << 16;
        constexpr int IW4_FLAG_MAPTYPE_3D = 1 << 17;
    } // namespace

    std::vector<std::string> ImageConverterIW3ToIW4::ResourceDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        const auto& source = *static_cast<const IW3::GfxImage*>(sourceAsset.m_ptr);
        if (!source.texture.loadDef || source.texture.loadDef->resourceSize > 0 || source.category == iw3_iw4::CATEGORY_WATER || !source.name)
            return {};
        return {iw3_iw4::IwiFileName(source.name)};
    }

    std::expected<XAssetInfo<IW4::GfxImage>*, std::string> ImageConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::GfxImage>& sourceAsset,
                                                                                                ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        const auto mapType = static_cast<int>(source.mapType);

        if (auto error = iw3_iw4::CheckMapType(mapType))
            return std::unexpected(std::move(*error));
        if (auto error = iw3_iw4::CheckSemantic(source.semantic))
            return std::unexpected(std::move(*error));
        if (!source.texture.loadDef)
            return std::unexpected("it has no load definition");

        const auto& loadDef = *source.texture.loadDef;
        const auto flags = static_cast<unsigned char>(loadDef.flags);
        if (flags & ~(IW3_FLAG_NOMIPMAPS | IW3_FLAG_CUBEMAP | IW3_FLAG_VOLMAP))
            return std::unexpected(std::format("its load definition flags {:#x} have bits whose meaning is unknown", flags));

        const auto expectedMapFlags = mapType == iw3_iw4::MAP_TYPE_CUBE ? IW3_FLAG_CUBEMAP : mapType == iw3_iw4::MAP_TYPE_3D ? IW3_FLAG_VOLMAP : 0u;
        if ((flags & (IW3_FLAG_CUBEMAP | IW3_FLAG_VOLMAP)) != expectedMapFlags)
            return std::unexpected(std::format("its load definition flags {:#x} do not match mapType {}", flags, mapType));

        const auto hasMipMaps = !(flags & IW3_FLAG_NOMIPMAPS);
        if (loadDef.levelCount != (hasMipMaps ? 0 : 1))
            return std::unexpected(std::format("its load definition levelCount {} does not match its mip flag", static_cast<int>(loadDef.levelCount)));

        if (loadDef.dimensions[0] != source.width || loadDef.dimensions[1] != source.height || loadDef.dimensions[2] != source.depth)
        {
            return std::unexpected(std::format("its load definition dimensions {}x{}x{} differ from the image dimensions {}x{}x{}",
                                               loadDef.dimensions[0],
                                               loadDef.dimensions[1],
                                               loadDef.dimensions[2],
                                               source.width,
                                               source.height,
                                               source.depth));
        }

        if (auto error = iw3_iw4::CheckMipChain(source.width, source.height, source.depth, hasMipMaps))
            return std::unexpected(std::move(*error));

        auto dataSize = 0uz;
        auto cardMemory = 0uz;
        auto format = loadDef.format;
        if (loadDef.resourceSize > 0)
        {
            const auto expectedSize = iw3_iw4::EmbeddedDataSize(loadDef.format, mapType, source.width, source.height, source.depth, hasMipMaps);
            if (!expectedSize)
                return std::unexpected(std::move(expectedSize).error());
            if (*expectedSize != loadDef.resourceSize)
                return std::unexpected(
                    std::format("its {} bytes of pixel data differ from the {} bytes its description needs", loadDef.resourceSize, *expectedSize));

            dataSize = loadDef.resourceSize;
            cardMemory = dataSize;
        }
        else if (source.category == iw3_iw4::CATEGORY_WATER)
        {
            const auto engineSize = iw3_iw4::EmbeddedDataSize(loadDef.format, mapType, source.width, source.height, source.depth, hasMipMaps);
            if (!engineSize)
                return std::unexpected(std::move(engineSize).error());

            cardMemory = *engineSize;
        }
        else
        {
            const auto runtimeFormat = iw3_iw4::RuntimeExternalFormat(conversion, source.name, 6, loadDef.format);
            if (!runtimeFormat)
                return std::unexpected(std::move(runtimeFormat).error());
            format = *runtimeFormat;
            const iw3_iw4::ExternalImage external{
                .m_map_type = mapType,
                .m_width = source.width,
                .m_height = source.height,
                .m_depth = source.depth,
                .m_d3d_format = format,
                .m_has_mip_maps = hasMipMaps,
            };
            auto externalCardMemory = iw3_iw4::PortExternalImage(conversion, source.name, 6, 8, external);
            if (!externalCardMemory)
                return std::unexpected(std::move(externalCardMemory).error());

            cardMemory = *externalCardMemory;
        }

        auto& memory = conversion.GetMemory();
        auto* image = memory.Alloc<IW4::GfxImage>();
        image->name = memory.Dup(conversion.GetDestinationName().c_str());
        image->mapType = static_cast<unsigned char>(mapType);
        image->semantic = static_cast<unsigned char>(source.semantic);
        image->category = static_cast<unsigned char>(source.category);
        image->useSrgbReads = false;
        image->picmip.platform[0] = source.picmip.platform[0];
        image->picmip.platform[1] = source.picmip.platform[1];
        image->noPicmip = source.noPicmip;
        image->track = source.track;
        image->cardMemory.platform[0] = static_cast<int>(cardMemory);
        image->cardMemory.platform[1] = static_cast<int>(cardMemory);
        image->width = source.width;
        image->height = source.height;
        image->depth = source.depth;
        image->delayLoadPixels = source.delayLoadPixels;

        auto* destinationLoadDef = static_cast<IW4::GfxImageLoadDef*>(memory.AllocRaw(offsetof(IW4::GfxImageLoadDef, data) + std::max(dataSize, 1uz)));
        destinationLoadDef->levelCount = loadDef.levelCount;
        destinationLoadDef->flags = (flags & IW3_FLAG_NOMIPMAPS ? IW4_FLAG_NOMIPMAPS : 0) | (flags & IW3_FLAG_CUBEMAP ? IW4_FLAG_MAPTYPE_CUBE : 0)
                                    | (flags & IW3_FLAG_VOLMAP ? IW4_FLAG_MAPTYPE_3D : 0);
        destinationLoadDef->format = format;
        destinationLoadDef->resourceSize = static_cast<int>(dataSize);
        std::memcpy(destinationLoadDef->data, loadDef.data, dataSize);
        image->texture.loadDef = destinationLoadDef;

        return conversion.GetCreationContext().AddAsset<IW4::AssetImage>(conversion.GetDestinationName(), image);
    }
} // namespace porting::iw3_to_iw4
