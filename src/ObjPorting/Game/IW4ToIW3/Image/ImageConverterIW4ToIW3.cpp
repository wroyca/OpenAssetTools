#include "ImageConverterIW4ToIW3.h"

#include "Game/IW3IW4/ImageTransfer.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace porting::iw4_to_iw3
{
    namespace
    {
        constexpr char IW3_FLAG_NOMIPMAPS = 1 << 1;
        constexpr char IW3_FLAG_CUBEMAP = 1 << 2;
        constexpr char IW3_FLAG_VOLMAP = 1 << 3;
        constexpr int IW4_FLAG_NOMIPMAPS = 1 << 1;
        constexpr int IW4_FLAG_MAPTYPE_CUBE = 1 << 16;
        constexpr int IW4_FLAG_MAPTYPE_3D = 1 << 17;
    } // namespace

    std::expected<XAssetInfo<IW3::GfxImage>*, std::string> ImageConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::GfxImage>& sourceAsset,
                                                                                                ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        const auto mapType = static_cast<int>(source.mapType);

        if (auto error = iw3_iw4::CheckMapType(mapType))
            return std::unexpected(std::move(*error));
        if (source.useSrgbReads)
            return std::unexpected("useSrgbReads is set: IW4 decodes its texels from sRGB when sampling it, and IW3 never does");
        if (!source.texture.loadDef)
            return std::unexpected("it has no load definition");

        const auto& loadDef = *source.texture.loadDef;
        const auto flags = loadDef.flags;
        if (flags & ~(IW4_FLAG_NOMIPMAPS | IW4_FLAG_MAPTYPE_CUBE | IW4_FLAG_MAPTYPE_3D))
            return std::unexpected(std::format("its load definition flags {:#x} have bits whose meaning is unknown", flags));

        const auto expectedMapFlags = mapType == iw3_iw4::MAP_TYPE_CUBE ? IW4_FLAG_MAPTYPE_CUBE : mapType == iw3_iw4::MAP_TYPE_3D ? IW4_FLAG_MAPTYPE_3D : 0;
        if ((flags & (IW4_FLAG_MAPTYPE_CUBE | IW4_FLAG_MAPTYPE_3D)) != expectedMapFlags)
            return std::unexpected(std::format("its load definition flags {:#x} do not match mapType {}", flags, mapType));

        const auto hasMipMaps = !(flags & IW4_FLAG_NOMIPMAPS);
        if (loadDef.levelCount != (hasMipMaps ? 0 : 1))
            return std::unexpected(std::format("its load definition levelCount {} does not match its mip flag", static_cast<int>(loadDef.levelCount)));

        if (auto error = iw3_iw4::CheckMipChain(source.width, source.height, source.depth, hasMipMaps))
            return std::unexpected(std::move(*error));

        auto dataSize = 0uz;
        auto cardMemory = 0uz;
        if (loadDef.resourceSize > 0)
        {
            const auto expectedSize = iw3_iw4::EmbeddedDataSize(loadDef.format, mapType, source.width, source.height, source.depth, hasMipMaps);
            if (!expectedSize)
                return std::unexpected(std::move(expectedSize).error());
            if (*expectedSize != static_cast<size_t>(loadDef.resourceSize))
                return std::unexpected(
                    std::format("its {} bytes of pixel data differ from the {} bytes its description needs", loadDef.resourceSize, *expectedSize));

            dataSize = static_cast<size_t>(loadDef.resourceSize);
            cardMemory = dataSize;
        }
        else if (loadDef.resourceSize < 0)
        {
            return std::unexpected(std::format("its load definition resourceSize {} is negative", loadDef.resourceSize));
        }
        else if (source.category != iw3_iw4::CATEGORY_WATER)
        {
            const iw3_iw4::ExternalImage external{
                .m_map_type = mapType,
                .m_width = source.width,
                .m_height = source.height,
                .m_depth = source.depth,
                .m_d3d_format = loadDef.format,
                .m_has_mip_maps = hasMipMaps,
            };
            auto externalCardMemory = iw3_iw4::PortExternalImage(conversion, source.name, 8, 6, external);
            if (!externalCardMemory)
                return std::unexpected(std::move(externalCardMemory).error());

            cardMemory = *externalCardMemory;
        }

        auto& memory = conversion.GetMemory();
        auto* image = memory.Alloc<IW3::GfxImage>();
        image->name = memory.Dup(conversion.GetDestinationName().c_str());
        image->mapType = static_cast<IW3::MapType>(mapType);
        image->semantic = static_cast<char>(iw3_iw4::Iw3Semantic(source.semantic));
        image->category = static_cast<char>(source.category);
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

        auto* destinationLoadDef = static_cast<IW3::GfxImageLoadDef*>(memory.AllocRaw(offsetof(IW3::GfxImageLoadDef, data) + std::max(dataSize, 1uz)));
        destinationLoadDef->levelCount = loadDef.levelCount;
        destinationLoadDef->flags =
            static_cast<char>((flags & IW4_FLAG_NOMIPMAPS ? IW3_FLAG_NOMIPMAPS : 0) | (flags & IW4_FLAG_MAPTYPE_CUBE ? IW3_FLAG_CUBEMAP : 0)
                              | (flags & IW4_FLAG_MAPTYPE_3D ? IW3_FLAG_VOLMAP : 0));
        destinationLoadDef->dimensions[0] = source.width;
        destinationLoadDef->dimensions[1] = source.height;
        destinationLoadDef->dimensions[2] = source.depth;
        destinationLoadDef->format = loadDef.format;
        destinationLoadDef->resourceSize = static_cast<unsigned>(dataSize);
        std::memcpy(destinationLoadDef->data, loadDef.data, dataSize);
        image->texture.loadDef = destinationLoadDef;

        return conversion.GetCreationContext().AddAsset<IW3::AssetImage>(conversion.GetDestinationName(), image);
    }
} // namespace porting::iw4_to_iw3
