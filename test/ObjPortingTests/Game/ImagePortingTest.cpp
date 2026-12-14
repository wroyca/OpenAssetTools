#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "ZoneWriting.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <format>
#include <sstream>
#include <string>

using namespace porting_test;
using namespace image_test;

namespace
{
    std::string Describe(const ImageSpec& spec)
    {
        return std::format("mapType {} format {} {}x{}x{} mips {}", spec.m_map_type, spec.m_format, spec.m_width, spec.m_height, spec.m_depth, spec.m_mip_maps);
    }

    ImageSpec Spec(const int mapType, const int format, const unsigned width, const unsigned height, const unsigned depth, const bool mipMaps)
    {
        ImageSpec spec;
        spec.m_map_type = mapType;
        spec.m_format = format;
        spec.m_width = width;
        spec.m_height = height;
        spec.m_depth = depth;
        spec.m_mip_maps = mipMaps;
        return spec;
    }

    ImageSpec GenerateSpec()
    {
        return GENERATE(Spec(MAP_2D, oat::D3DFMT_A8R8G8B8, 4, 4, 1, true),
                        Spec(MAP_2D, oat::D3DFMT_X8R8G8B8, 16, 8, 1, true),
                        Spec(MAP_2D, oat::D3DFMT_A8, 8, 2, 1, false),
                        Spec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, true),
                        Spec(MAP_2D, oat::D3DFMT_A8L8, 5, 3, 1, false),
                        Spec(MAP_2D, oat::D3DFMT_DXT1, 1, 1, 1, false),
                        Spec(MAP_2D, oat::D3DFMT_DXT1, 16, 10, 1, true),
                        Spec(MAP_2D, oat::D3DFMT_DXT3, 300, 4, 1, false),
                        Spec(MAP_2D, oat::D3DFMT_DXT5, 64, 64, 1, true),
                        Spec(MAP_2D, oat::D3DFMT_DXT3, 512, 300, 1, true),
                        Spec(MAP_CUBE, oat::D3DFMT_A8R8G8B8, 8, 8, 1, true),
                        Spec(MAP_CUBE, oat::D3DFMT_DXT5, 16, 16, 1, false),
                        Spec(MAP_3D, oat::D3DFMT_A8R8G8B8, 4, 4, 8, true),
                        Spec(MAP_3D, oat::D3DFMT_L8, 3, 5, 2, false));
    }

    void CheckRefused(Destination& destination, const std::expected<XAssetInfoGeneric*, std::string>& ported, const std::string& expectedError)
    {
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->InvalidationReason() == ported.error());
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);

        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("IW3 images with pixels in the zone port to IW4", "[porting][iw3][iw4][image]")
    {
        auto spec = GenerateSpec();
        spec.m_semantic = GENERATE(0, 2, 5);
        CAPTURE(Describe(spec), spec.m_semantic);

        auto source = CreateSourceZone(GameId::IW3, "ImageIW3ToIW4Source");
        AddIW3Image(*source, "picture", spec);

        Destination destination(GameId::IW4, "ImageIW3ToIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetImage>("picture"));
        porter.Complete();
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetImage>("picture");
        REQUIRE(loaded);
        CheckIW4Image(*loaded->Asset(), spec);
    }

    TEST_CASE("IW4 images with pixels in the zone port to IW3", "[porting][iw4][iw3][image]")
    {
        auto spec = GenerateSpec();
        spec.m_semantic = GENERATE(0, 8, 11);
        CAPTURE(Describe(spec), spec.m_semantic);

        auto source = CreateSourceZone(GameId::IW4, "ImageIW4ToIW3Source");
        AddIW4Image(*source, "picture", spec);

        Destination destination(GameId::IW3, "ImageIW4ToIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(porter.Port<IW4::AssetImage>("picture"));
        porter.Complete();
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetImage>("picture");
        REQUIRE(loaded);
        CheckIW3Image(*loaded->Asset(), spec);
    }

    TEST_CASE("IW4 detail map images port to IW3 with the color map semantic", "[porting][iw4][iw3][image]")
    {
        ImageSpec spec;
        spec.m_semantic = 3;

        auto source = CreateSourceZone(GameId::IW4, "ImageDetailIW4ToIW3Source");
        AddIW4Image(*source, "detail", spec);

        Destination destination(GameId::IW3, "ImageDetailIW4ToIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(porter.Port<IW4::AssetImage>("detail"));
        porter.Complete();
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetImage>("detail");
        REQUIRE(loaded);
        CHECK(loaded->Asset()->semantic == 2);
        spec.m_semantic = 2;
        CheckIW3Image(*loaded->Asset(), spec);
    }

    TEST_CASE("Water images port without pixel data", "[porting][iw3][iw4][image]")
    {
        ImageSpec spec;
        spec.m_external = true;
        spec.m_category = 5;
        spec.m_semantic = 11;
        spec.m_width = 64;
        spec.m_height = 64;

        auto iw3Source = CreateSourceZone(GameId::IW3, "WaterIW3Source");
        AddIW3Image(*iw3Source, "water", spec);

        Destination toIW4(GameId::IW4, "WaterIW4");
        porting::AssetPorter porterToIW4(porting::SourceScope(*iw3Source), toIW4.m_context);
        REQUIRE(porterToIW4.Port<IW3::AssetImage>("water"));
        porterToIW4.Complete();
        iw3Source.reset();
        const auto iw4Zone = WriteAndLoad(toIW4);

        Destination toIW3(GameId::IW3, "WaterIW3");
        porting::AssetPorter porterToIW3(porting::SourceScope(*iw4Zone), toIW3.m_context);
        REQUIRE(porterToIW3.Port<IW4::AssetImage>("water"));
        const auto iw3Zone = WriteAndLoad(toIW3);

        const auto* loaded = iw3Zone->m_pools.GetAsset<IW3::AssetImage>("water");
        REQUIRE(loaded);
        const auto& image = *loaded->Asset();
        CHECK(image.category == 5);
        CHECK(image.width == 64);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->resourceSize == 0u);
        CHECK(image.texture.loadDef->format == spec.m_format);
    }

    TEST_CASE("IW3 images that cannot be ported exactly are refused", "[porting][iw3][iw4][image]")
    {
        auto source = CreateSourceZone(GameId::IW3, "ImageRefusedIW3Source");

        ImageSpec spec;
        std::string expectedError;
        SECTION("external pixels")
        {
            spec.m_external = true;
            spec.m_category = 3;
            expectedError = R"("images/picture.iwi" is needed, but the source scope has no resources)";
        }

        SECTION("detail map semantic")
        {
            spec.m_semantic = 3;
            expectedError = "semantic 3";
        }

        SECTION("format without a known layout")
        {
            const auto format = GENERATE(oat::D3DFMT_G16R16F, oat::D3DFMT_R8G8B8, oat::D3DFMT_A8B8G8R8, oat::D3DFMT_A16B16G16R16F);
            AddIW3Image(*source, "picture", spec);
            static_cast<IW3::GfxImage*>(source->m_pools.GetAsset(IW3::ASSET_TYPE_IMAGE, "picture")->m_ptr)->texture.loadDef->format = format;
            expectedError = std::format("pixel format {} ", static_cast<int>(format));
        }

        SECTION("mips under a largest dimension that is not a power of two")
        {
            spec.m_width = GENERATE(300u, 6u, 3u);
            spec.m_height = 2;
            expectedError = std::format("it has mips while its largest dimension {} is not a power of two", spec.m_width);
        }

        SECTION("pixel data of the wrong size")
        {
            AddIW3Image(*source, "picture", spec);
            static_cast<IW3::GfxImage*>(source->m_pools.GetAsset(IW3::ASSET_TYPE_IMAGE, "picture")->m_ptr)->texture.loadDef->resourceSize -= 4u;
            expectedError = "bytes of pixel data differ";
        }

        SECTION("load definition dimensions that differ from the image")
        {
            AddIW3Image(*source, "picture", spec);
            static_cast<IW3::GfxImage*>(source->m_pools.GetAsset(IW3::ASSET_TYPE_IMAGE, "picture")->m_ptr)->texture.loadDef->dimensions[0] = 8;
            expectedError = "load definition dimensions 8x4x1";
        }

        SECTION("map flags that differ from mapType")
        {
            AddIW3Image(*source, "picture", spec);
            static_cast<IW3::GfxImage*>(source->m_pools.GetAsset(IW3::ASSET_TYPE_IMAGE, "picture")->m_ptr)->texture.loadDef->flags = 4;
            expectedError = "do not match mapType 3";
        }

        if (!source->m_pools.GetAsset(IW3::ASSET_TYPE_IMAGE, "picture"))
            AddIW3Image(*source, "picture", spec);

        Destination destination(GameId::IW4, "ImageRefusedIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        CheckRefused(destination, porter.Port<IW3::AssetImage>("picture"), expectedError);
    }

    TEST_CASE("IW4 images that cannot be ported exactly are refused", "[porting][iw4][iw3][image]")
    {
        auto source = CreateSourceZone(GameId::IW4, "ImageRefusedIW4Source");

        ImageSpec spec;
        std::string expectedError;
        SECTION("sRGB reads")
        {
            AddIW4Image(*source, "picture", spec);
            static_cast<IW4::GfxImage*>(source->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "picture")->m_ptr)->useSrgbReads = true;
            expectedError = "useSrgbReads is set";
        }

        SECTION("external pixels")
        {
            spec.m_external = true;
            spec.m_category = 3;
            expectedError = R"("images/picture.iwi" is needed, but the source scope has no resources)";
        }

        SECTION("unknown load definition flags")
        {
            AddIW4Image(*source, "picture", spec);
            static_cast<IW4::GfxImage*>(source->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "picture")->m_ptr)->texture.loadDef->flags = 0x100;
            expectedError = "flags 0x100 have bits whose meaning is unknown";
        }

        SECTION("1D map type")
        {
            spec.m_map_type = 2;
            expectedError = "mapType 2";
        }

        if (!source->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "picture"))
            AddIW4Image(*source, "picture", spec);

        Destination destination(GameId::IW3, "ImageRefusedIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        CheckRefused(destination, porter.Port<IW4::AssetImage>("picture"), expectedError);
    }
} // namespace
