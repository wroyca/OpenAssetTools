#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Image/D3DFormat.h"
#include "Image/IwiLoader.h"
#include "Image/IwiWriter6.h"
#include "Image/IwiWriter8.h"
#include "Image/Texture.h"
#include "SearchPath/ISearchPath.h"
#include "Zone/Zone.h"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace image_test
{
    constexpr int MAP_2D = 3;
    constexpr int MAP_3D = 4;
    constexpr int MAP_CUBE = 5;

    struct ImageSpec
    {
        int m_map_type = MAP_2D;
        int m_format = oat::D3DFMT_A8R8G8B8;
        unsigned m_width = 4;
        unsigned m_height = 4;
        unsigned m_depth = 1;
        bool m_mip_maps = true;
        int m_semantic = 2;
        int m_category = 1;
        unsigned m_seed = 1;
        bool m_external = false;
        std::vector<uint8_t> m_unit;
    };

    inline size_t MipSize(const int format, const unsigned width, const unsigned height, const unsigned depth)
    {
        switch (format)
        {
        case oat::D3DFMT_A8R8G8B8:
        case oat::D3DFMT_X8R8G8B8:
            return width * height * depth * 4u;
        case oat::D3DFMT_A8:
        case oat::D3DFMT_L8:
            return width * height * depth;
        case oat::D3DFMT_A8L8:
            return width * height * depth * 2u;
        case oat::D3DFMT_DXT1:
            return ((width + 3u) / 4u) * ((height + 3u) / 4u) * depth * 8u;
        default:
            return ((width + 3u) / 4u) * ((height + 3u) / 4u) * depth * 16u;
        }
    }

    inline std::vector<uint8_t> MakePixels(const ImageSpec& spec)
    {
        if (spec.m_external)
            return {};

        auto mipCount = 1u;
        if (spec.m_mip_maps)
        {
            for (auto size = 1u; size < spec.m_width || size < spec.m_height || size < spec.m_depth; size *= 2u)
                mipCount++;
        }

        const auto faces = spec.m_map_type == MAP_CUBE ? 6u : 1u;
        auto total = 0uz;
        for (auto mip = 0u; mip < mipCount; mip++)
        {
            const auto w = std::max(1u, spec.m_width >> mip);
            const auto h = std::max(1u, spec.m_height >> mip);
            const auto d = std::max(1u, spec.m_depth >> mip);
            total += MipSize(spec.m_format, w, h, d) * faces;
        }

        std::vector<uint8_t> pixels(total);
        for (auto i = 0uz; i < total; i++)
            pixels[i] = spec.m_unit.empty() ? static_cast<uint8_t>(spec.m_seed * 31u + i * 7u + (i >> 8u)) : spec.m_unit[i % spec.m_unit.size()];

        return pixels;
    }

    inline XAssetInfoGeneric* AddIW3Image(Zone& zone, const std::string& name, const ImageSpec& spec)
    {
        auto& memory = zone.Memory();
        const auto pixels = MakePixels(spec);

        auto* image = memory.Alloc<IW3::GfxImage>();
        image->name = memory.Dup(name.c_str());
        image->mapType = static_cast<IW3::MapType>(spec.m_map_type);
        image->semantic = static_cast<char>(spec.m_semantic);
        image->category = static_cast<char>(spec.m_category);
        image->noPicmip = true;
        image->cardMemory.platform[1] = static_cast<int>(pixels.size());
        image->width = static_cast<uint16_t>(spec.m_width);
        image->height = static_cast<uint16_t>(spec.m_height);
        image->depth = static_cast<uint16_t>(spec.m_depth);
        image->delayLoadPixels = spec.m_external;

        auto* loadDef = static_cast<IW3::GfxImageLoadDef*>(memory.AllocRaw(offsetof(IW3::GfxImageLoadDef, data) + std::max(pixels.size(), 1uz)));
        loadDef->levelCount = spec.m_mip_maps ? 0 : 1;
        loadDef->flags = static_cast<char>((spec.m_mip_maps ? 0 : 2) | (spec.m_map_type == MAP_CUBE ? 4 : 0) | (spec.m_map_type == MAP_3D ? 8 : 0));
        loadDef->dimensions[0] = image->width;
        loadDef->dimensions[1] = image->height;
        loadDef->dimensions[2] = image->depth;
        loadDef->format = spec.m_format;
        loadDef->resourceSize = static_cast<unsigned>(pixels.size());
        if (!pixels.empty())
            std::memcpy(loadDef->data, pixels.data(), pixels.size());
        image->texture.loadDef = loadDef;

        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_IMAGE, name, image, {}, {}, {});
    }

    inline XAssetInfoGeneric* AddIW4Image(Zone& zone, const std::string& name, const ImageSpec& spec)
    {
        auto& memory = zone.Memory();
        const auto pixels = MakePixels(spec);

        auto* image = memory.Alloc<IW4::GfxImage>();
        image->name = memory.Dup(name.c_str());
        image->mapType = static_cast<unsigned char>(spec.m_map_type);
        image->semantic = static_cast<unsigned char>(spec.m_semantic);
        image->category = static_cast<unsigned char>(spec.m_category);
        image->noPicmip = true;
        image->cardMemory.platform[0] = static_cast<int>(pixels.size());
        image->cardMemory.platform[1] = static_cast<int>(pixels.size());
        image->width = static_cast<uint16_t>(spec.m_width);
        image->height = static_cast<uint16_t>(spec.m_height);
        image->depth = static_cast<uint16_t>(spec.m_depth);
        image->delayLoadPixels = spec.m_external;

        auto* loadDef = static_cast<IW4::GfxImageLoadDef*>(memory.AllocRaw(offsetof(IW4::GfxImageLoadDef, data) + std::max(pixels.size(), 1uz)));
        loadDef->levelCount = spec.m_mip_maps ? 0 : 1;
        loadDef->flags = (spec.m_mip_maps ? 0 : 2) | (spec.m_map_type == MAP_CUBE ? 0x10000 : 0) | (spec.m_map_type == MAP_3D ? 0x20000 : 0);
        loadDef->format = spec.m_format;
        loadDef->resourceSize = static_cast<int>(pixels.size());
        if (!pixels.empty())
            std::memcpy(loadDef->data, pixels.data(), pixels.size());
        image->texture.loadDef = loadDef;

        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_IMAGE, name, image, {}, {}, {});
    }

    template<typename Image_t> XAssetInfoGeneric* AddImageReference(Zone& zone, const asset_type_t type, const std::string& name)
    {
        auto& memory = zone.Memory();
        const auto referenceName = "," + name;
        auto* stub = memory.Alloc<Image_t>();
        stub->name = memory.Dup(referenceName.c_str());

        return zone.m_pools.AddAsset(type, referenceName, stub, {}, {}, {});
    }

    template<typename LightDef_t, typename Image_t>
    XAssetInfoGeneric* AddLightDef(Zone& zone, const asset_type_t type, const std::string& name, XAssetInfoGeneric* image, const int lmapLookupStart)
    {
        auto& memory = zone.Memory();
        auto* lightDef = memory.Alloc<LightDef_t>();
        lightDef->name = memory.Dup(name.c_str());
        lightDef->attenuation.image = static_cast<Image_t*>(image->m_ptr);
        lightDef->attenuation.samplerState = 0x62;
        lightDef->lmapLookupStart = lmapLookupStart;

        return zone.m_pools.AddAsset(type, name, lightDef, {image}, {}, {});
    }

    inline XAssetInfoGeneric* AddIW3LightDef(Zone& zone, const std::string& name, XAssetInfoGeneric* image, const int lmapLookupStart = 35)
    {
        return AddLightDef<IW3::GfxLightDef, IW3::GfxImage>(zone, IW3::ASSET_TYPE_LIGHT_DEF, name, image, lmapLookupStart);
    }

    inline XAssetInfoGeneric* AddIW4LightDef(Zone& zone, const std::string& name, XAssetInfoGeneric* image, const int lmapLookupStart = 35)
    {
        return AddLightDef<IW4::GfxLightDef, IW4::GfxImage>(zone, IW4::ASSET_TYPE_LIGHT_DEF, name, image, lmapLookupStart);
    }

    inline std::vector<uint8_t> LoadDefBytes(const char* data, const size_t size)
    {
        return {reinterpret_cast<const uint8_t*>(data), reinterpret_cast<const uint8_t*>(data) + size};
    }

    inline void CheckIW4Image(const IW4::GfxImage& image, const ImageSpec& spec)
    {
        const auto pixels = MakePixels(spec);
        CHECK(image.mapType == spec.m_map_type);
        CHECK(image.semantic == spec.m_semantic);
        CHECK(image.category == spec.m_category);
        CHECK(!image.useSrgbReads);
        CHECK(image.noPicmip);
        CHECK(image.width == spec.m_width);
        CHECK(image.height == spec.m_height);
        CHECK(image.depth == spec.m_depth);
        CHECK(image.cardMemory.platform[0] == static_cast<int>(pixels.size()));
        CHECK(image.cardMemory.platform[1] == static_cast<int>(pixels.size()));
        REQUIRE(image.texture.loadDef);
        const auto& loadDef = *image.texture.loadDef;
        CHECK(loadDef.levelCount == (spec.m_mip_maps ? 0 : 1));
        CHECK(loadDef.flags == ((spec.m_mip_maps ? 0 : 2) | (spec.m_map_type == MAP_CUBE ? 0x10000 : 0) | (spec.m_map_type == MAP_3D ? 0x20000 : 0)));
        CHECK(loadDef.format == spec.m_format);
        REQUIRE(loadDef.resourceSize == static_cast<int>(pixels.size()));
        CHECK(LoadDefBytes(loadDef.data, pixels.size()) == pixels);
    }

    inline void CheckIW3Image(const IW3::GfxImage& image, const ImageSpec& spec)
    {
        const auto pixels = MakePixels(spec);
        CHECK(image.mapType == spec.m_map_type);
        CHECK(image.semantic == spec.m_semantic);
        CHECK(image.category == spec.m_category);
        CHECK(image.noPicmip);
        CHECK(image.width == spec.m_width);
        CHECK(image.height == spec.m_height);
        CHECK(image.depth == spec.m_depth);
        CHECK(image.cardMemory.platform[1] == static_cast<int>(pixels.size()));
        REQUIRE(image.texture.loadDef);
        const auto& loadDef = *image.texture.loadDef;
        CHECK(loadDef.levelCount == (spec.m_mip_maps ? 0 : 1));
        CHECK(static_cast<unsigned char>(loadDef.flags)
              == ((spec.m_mip_maps ? 0 : 2) | (spec.m_map_type == MAP_CUBE ? 4 : 0) | (spec.m_map_type == MAP_3D ? 8 : 0)));
        CHECK(loadDef.dimensions[0] == spec.m_width);
        CHECK(loadDef.dimensions[1] == spec.m_height);
        CHECK(loadDef.dimensions[2] == spec.m_depth);
        CHECK(loadDef.format == spec.m_format);
        REQUIRE(loadDef.resourceSize == pixels.size());
        CHECK(LoadDefBytes(loadDef.data, pixels.size()) == pixels);
    }

    inline const image::ImageFormat* IwiTextureFormat(const int d3dFormat)
    {
        switch (d3dFormat)
        {
        case oat::D3DFMT_A8R8G8B8:
            return &image::format::B8_G8_R8_A8;
        case oat::D3DFMT_X8R8G8B8:
            return &image::format::B8_G8_R8;
        case oat::D3DFMT_A8L8:
            return &image::format::R8_A8;
        case oat::D3DFMT_L8:
            return &image::format::R8;
        case oat::D3DFMT_A8:
            return &image::format::A8;
        case oat::D3DFMT_DXT1:
            return &image::format::BC1;
        case oat::D3DFMT_DXT3:
            return &image::format::BC2;
        default:
            return &image::format::BC3;
        }
    }

    inline ImageSpec ExternalSpec(const int mapType, const int format, const unsigned width, const unsigned height, const unsigned depth, const bool mipMaps)
    {
        ImageSpec spec;
        spec.m_map_type = mapType;
        spec.m_format = format;
        spec.m_width = width;
        spec.m_height = height;
        spec.m_depth = depth;
        spec.m_mip_maps = mipMaps;
        spec.m_category = 3;
        spec.m_external = true;
        return spec;
    }

    inline std::unique_ptr<image::Texture> MakeTexture(const ImageSpec& spec)
    {
        const auto type = spec.m_map_type == MAP_CUBE ? image::TextureType::T_CUBE
                          : spec.m_map_type == MAP_3D ? image::TextureType::T_3D
                                                      : image::TextureType::T_2D;
        auto texture = image::Texture::CreateForType(type, IwiTextureFormat(spec.m_format), spec.m_width, spec.m_height, spec.m_depth, spec.m_mip_maps);
        texture->Allocate();

        auto value = spec.m_seed * 37u;
        const auto mipCount = spec.m_mip_maps ? texture->GetMipMapCount() : 1;
        for (auto mip = 0; mip < mipCount; mip++)
        {
            for (auto face = 0; face < texture->GetFaceCount(); face++)
            {
                auto* buffer = texture->GetBufferForMipLevel(mip, face);
                for (auto i = 0uz; i < texture->GetSizeOfMipLevel(mip); i++)
                    buffer[i] = static_cast<uint8_t>(value++ * 13u + (value >> 5u));
            }
        }

        return texture;
    }

    inline std::vector<uint8_t> MakeIwi(const ImageSpec& spec, const int version, const bool noPicmip = false)
    {
        const auto texture = MakeTexture(spec);
        image::CommonIwiMetaData meta{};
        meta.m_no_picmip = noPicmip;

        std::ostringstream stream;
        if (version == 6)
            image::iwi6::IwiWriter().DumpImage(stream, texture.get(), meta);
        else
            image::iwi8::IwiWriter().DumpImage(stream, texture.get(), meta);

        const auto data = stream.str();
        return {data.begin(), data.end()};
    }

    inline std::string AsString(const std::vector<uint8_t>& data)
    {
        return {data.begin(), data.end()};
    }

    inline std::vector<uint8_t> ReadAll(ISearchPath& searchPath, const std::string& path)
    {
        const auto file = searchPath.Open(path);
        REQUIRE(file.IsOpen());
        std::vector<uint8_t> data(static_cast<size_t>(file.m_length));
        file.m_stream->read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return data;
    }

    inline void CheckIwiHoldsTexture(const std::vector<uint8_t>& iwiData, const int version, const ImageSpec& spec)
    {
        REQUIRE(iwiData.size() > 4u);
        CHECK(iwiData[3] == version);

        std::istringstream stream(AsString(iwiData));
        auto loaded = image::LoadIwi(stream);
        REQUIRE(loaded);
        const auto& actual = *loaded->m_texture;
        const auto expected = MakeTexture(spec);

        REQUIRE(actual.GetFormat()->GetId() == expected->GetFormat()->GetId());
        REQUIRE(actual.GetTextureType() == expected->GetTextureType());
        REQUIRE(actual.GetWidth() == expected->GetWidth());
        REQUIRE(actual.GetHeight() == expected->GetHeight());
        REQUIRE(actual.GetDepth() == expected->GetDepth());
        REQUIRE(actual.HasMipMaps() == expected->HasMipMaps());

        const auto mipCount = spec.m_mip_maps ? expected->GetMipMapCount() : 1;
        for (auto mip = 0; mip < mipCount; mip++)
        {
            for (auto face = 0; face < expected->GetFaceCount(); face++)
            {
                CAPTURE(mip, face);
                const auto size = expected->GetSizeOfMipLevel(mip);
                CHECK(std::memcmp(actual.GetBufferForMipLevel(mip, face), expected->GetBufferForMipLevel(mip, face), size) == 0);
            }
        }
    }
} // namespace image_test
