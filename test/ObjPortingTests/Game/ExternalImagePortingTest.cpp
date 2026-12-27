#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/MockSearchPath.h"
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
    constexpr auto DXT1 = oat::D3DFMT_DXT1;
    constexpr auto DXT3 = oat::D3DFMT_DXT3;
    constexpr auto DXT5 = oat::D3DFMT_DXT5;

    ImageSpec GenerateExternalSpec()
    {
        return GENERATE(ExternalSpec(MAP_2D, oat::D3DFMT_A8R8G8B8, 8, 8, 1, true),
                        ExternalSpec(MAP_2D, oat::D3DFMT_X8R8G8B8, 16, 4, 1, true),
                        ExternalSpec(MAP_2D, oat::D3DFMT_A8L8, 4, 4, 1, true),
                        ExternalSpec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, false),
                        ExternalSpec(MAP_2D, oat::D3DFMT_A8, 8, 8, 1, true),
                        ExternalSpec(MAP_2D, DXT1, 1, 1, 1, false),
                        ExternalSpec(MAP_2D, DXT1, 64, 64, 1, true),
                        ExternalSpec(MAP_2D, DXT1, 16, 6, 1, true),
                        ExternalSpec(MAP_2D, DXT3, 300, 4, 1, false),
                        ExternalSpec(MAP_2D, DXT5, 32, 8, 1, true),
                        ExternalSpec(MAP_2D, oat::D3DFMT_L8, 5, 3, 1, false),
                        ExternalSpec(MAP_CUBE, DXT1, 8, 8, 1, true),
                        ExternalSpec(MAP_CUBE, oat::D3DFMT_A8R8G8B8, 4, 4, 1, false),
                        ExternalSpec(MAP_3D, oat::D3DFMT_A8R8G8B8, 4, 4, 8, true));
    }

    std::string Describe(const ImageSpec& spec)
    {
        return std::format("mapType {} format {} {}x{}x{} mips {}", spec.m_map_type, spec.m_format, spec.m_width, spec.m_height, spec.m_depth, spec.m_mip_maps);
    }

    std::vector<uint8_t> Payload(const std::vector<uint8_t>& iwi, const size_t headerSize)
    {
        return {iwi.begin() + static_cast<std::ptrdiff_t>(headerSize), iwi.end()};
    }

    TEST_CASE("IW3 images with pixels in an IWI port to IW4 with an IWI in the destination iwd", "[porting][iw3][iw4][image][iwi]")
    {
        const auto spec = GenerateExternalSpec();
        const auto noPicmip = GENERATE(false, true);
        CAPTURE(Describe(spec), noPicmip);

        const auto sourceIwi = MakeIwi(spec, 6, noPicmip);
        Destination destination(GameId::IW4, "ExternalIW4", true);
        {
            auto source = CreateSourceZone(GameId::IW3, "ExternalIW3Source");
            AddIW3Image(*source, "picture", spec);
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/picture.iwi", AsString(sourceIwi));

            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources.get()), destination.m_context);
            const auto ported = porter.Port<IW3::AssetImage>("picture");
            REQUIRE(ported);
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetImage>("picture");
        REQUIRE(loaded);
        const auto& image = *loaded->Asset();
        CHECK(image.mapType == spec.m_map_type);
        CHECK(image.category == 3);
        CHECK(image.width == spec.m_width);
        CHECK(image.height == spec.m_height);
        CHECK(image.depth == spec.m_depth);
        CHECK(!image.useSrgbReads);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->resourceSize == 0);
        CHECK(image.texture.loadDef->format == spec.m_format);
        CHECK(image.texture.loadDef->levelCount == (spec.m_mip_maps ? 0 : 1));
        CHECK(image.texture.loadDef->flags
              == ((spec.m_mip_maps ? 0 : 2) | (spec.m_map_type == MAP_CUBE ? 0x10000 : 0) | (spec.m_map_type == MAP_3D ? 0x20000 : 0)));
        const auto cardMemory = static_cast<int>(MakePixels(ImageSpec{.m_map_type = spec.m_map_type,
                                                                      .m_format = spec.m_format,
                                                                      .m_width = spec.m_width,
                                                                      .m_height = spec.m_height,
                                                                      .m_depth = spec.m_depth,
                                                                      .m_mip_maps = spec.m_mip_maps})
                                                     .size());
        CHECK(image.cardMemory.platform[0] == cardMemory);
        CHECK(image.cardMemory.platform[1] == cardMemory);

        const auto iwd = LoadWrittenIwd(destination);
        const auto destinationIwi = ReadAll(*iwd, "images/picture.iwi");
        CheckIwiHoldsTexture(destinationIwi, 8, spec);
        CHECK(Payload(destinationIwi, 32) == Payload(sourceIwi, 28));
        CHECK(((destinationIwi[4] & 1) != 0) == noPicmip);
    }

    TEST_CASE("An IW3 image whose load definition names the other block format than its IWI takes the IWI's format", "[porting][iw3][iw4][image][iwi]")
    {
        const auto iwiFormat = GENERATE(DXT3, DXT5);
        const auto loadDefFormat = iwiFormat == DXT3 ? DXT5 : DXT3;
        CAPTURE(static_cast<int>(iwiFormat), static_cast<int>(loadDefFormat));

        const auto iwiSpec = ExternalSpec(MAP_2D, iwiFormat, 16, 16, 1, true);
        const auto sourceIwi = MakeIwi(iwiSpec, 6);
        Destination destination(GameId::IW4, "ConflictingFormatIW4", true);
        {
            auto source = CreateSourceZone(GameId::IW3, "ConflictingFormatIW3Source");
            AddIW3Image(*source, "picture", ExternalSpec(MAP_2D, loadDefFormat, 16, 16, 1, true));
            MockSearchPath resources;
            resources.AddFileData("images/picture.iwi", AsString(sourceIwi));
            porting::AssetPorter porter(porting::SourceScope(*source, {}, &resources), destination.m_context);
            const auto ported = porter.Port<IW3::AssetImage>("picture");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetImage>("picture");
        REQUIRE(loaded);
        REQUIRE(loaded->Asset()->texture.loadDef);
        CHECK(loaded->Asset()->texture.loadDef->format == iwiFormat);
        CHECK(loaded->Asset()->texture.loadDef->resourceSize == 0);

        const auto destinationIwi = ReadAll(*LoadWrittenIwd(destination), "images/picture.iwi");
        CheckIwiHoldsTexture(destinationIwi, 8, iwiSpec);
        CHECK(Payload(destinationIwi, 32) == Payload(sourceIwi, 28));
    }

    TEST_CASE("IW4 images with pixels in an IWI port to IW3 with an IWI in the destination iwd", "[porting][iw4][iw3][image][iwi]")
    {
        const auto spec = GenerateExternalSpec();
        const auto noPicmip = GENERATE(false, true);
        CAPTURE(Describe(spec), noPicmip);

        const auto sourceIwi = MakeIwi(spec, 8, noPicmip);
        Destination destination(GameId::IW3, "ExternalIW3", true);
        {
            auto source = CreateSourceZone(GameId::IW4, "ExternalIW4Source");
            AddIW4Image(*source, "picture", spec);
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/picture.iwi", AsString(sourceIwi));

            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources.get()), destination.m_context);
            REQUIRE(porter.Port<IW4::AssetImage>("picture"));
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetImage>("picture");
        REQUIRE(loaded);
        const auto& image = *loaded->Asset();
        CHECK(image.mapType == spec.m_map_type);
        CHECK(image.category == 3);
        CHECK(image.width == spec.m_width);
        CHECK(image.height == spec.m_height);
        CHECK(image.depth == spec.m_depth);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->resourceSize == 0u);
        CHECK(image.texture.loadDef->format == spec.m_format);
        CHECK(image.texture.loadDef->dimensions[0] == spec.m_width);
        CHECK(static_cast<unsigned char>(image.texture.loadDef->flags)
              == ((spec.m_mip_maps ? 0 : 2) | (spec.m_map_type == MAP_CUBE ? 4 : 0) | (spec.m_map_type == MAP_3D ? 8 : 0)));

        const auto iwd = LoadWrittenIwd(destination);
        const auto destinationIwi = ReadAll(*iwd, "images/picture.iwi");
        CheckIwiHoldsTexture(destinationIwi, 6, spec);
        CHECK(Payload(destinationIwi, 28) == Payload(sourceIwi, 32));
        CHECK(((destinationIwi[5] & 1) != 0) == noPicmip);
    }

    TEST_CASE("IWI flags that only tools read are translated or dropped", "[porting][iw4][iw3][image][iwi]")
    {
        auto spec = ExternalSpec(MAP_2D, DXT5, 8, 8, 1, true);
        auto iw4Iwi = MakeIwi(spec, 8);
        const std::uint32_t iw4Flags = 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x300 | 0x40000 | 0x80000;
        std::memcpy(iw4Iwi.data() + 4, &iw4Flags, sizeof(iw4Flags));

        Destination toIW3(GameId::IW3, "FlagsIW3", true);
        {
            auto source = CreateSourceZone(GameId::IW4, "FlagsIW4Source");
            AddIW4Image(*source, "picture", spec);
            MockSearchPath resources;
            resources.AddFileData("images/picture.iwi", AsString(iw4Iwi));
            porting::AssetPorter porter(porting::SourceScope(*source, {}, &resources), toIW3.m_context);
            REQUIRE(porter.Port<IW4::AssetImage>("picture"));
            porter.Complete();
        }

        WriteAndLoad(toIW3);
        const auto iw3Iwi = ReadAll(*LoadWrittenIwd(toIW3), "images/picture.iwi");
        CHECK(iw3Iwi[5] == static_cast<uint8_t>(0x10 | 0x20 | 0x40 | 0x80));

        Destination toIW4(GameId::IW4, "FlagsIW4", true);
        {
            auto source = CreateSourceZone(GameId::IW3, "FlagsIW3Source");
            AddIW3Image(*source, "picture", spec);
            MockSearchPath resources;
            resources.AddFileData("images/picture.iwi", AsString(iw3Iwi));
            porting::AssetPorter porter(porting::SourceScope(*source, {}, &resources), toIW4.m_context);
            REQUIRE(porter.Port<IW3::AssetImage>("picture"));
            porter.Complete();
        }

        WriteAndLoad(toIW4);
        const auto roundTrip = ReadAll(*LoadWrittenIwd(toIW4), "images/picture.iwi");
        std::uint32_t roundTripFlags;
        std::memcpy(&roundTripFlags, roundTrip.data() + 4, sizeof(roundTripFlags));
        CHECK(roundTripFlags == (0x4u | 0x8u | 0x10u | 0x20u));
        CHECK(Payload(roundTrip, 32) == Payload(iw4Iwi, 32));
    }

    TEST_CASE("IW3 images whose IWI can't be ported exactly are refused", "[porting][iw3][iw4][image][iwi]")
    {
        auto source = CreateSourceZone(GameId::IW3, "RefusedIwiSource");
        auto spec = ExternalSpec(MAP_2D, DXT5, 16, 16, 1, true);
        auto iwi = MakeIwi(spec, 6);
        auto withResources = true;
        std::string expectedError;

        SECTION("no resources in the source scope")
        {
            withResources = false;
            expectedError = R"("images/picture.iwi" is needed, but the source scope has no resources)";
        }

        SECTION("missing IWI")
        {
            iwi.clear();
            expectedError = R"("images/picture.iwi" is not among the resources of the source scope)";
        }

        SECTION("IWI of the other game")
        {
            iwi = MakeIwi(spec, 8);
            expectedError = "it is IWI version 8 where version 6 is expected";
        }

        SECTION("dimensions that differ from the image")
        {
            auto other = spec;
            other.m_width = 32;
            iwi = MakeIwi(other, 6);
            expectedError = "its IWI is 32x16x1 while the image is 16x16x1";
        }

        SECTION("format that differs from the load definition in more than its alpha block")
        {
            auto other = spec;
            other.m_format = DXT1;
            iwi = MakeIwi(other, 6);
            expectedError = std::format(
                "its IWI format 11 loads as pixel format {} while the image's load definition has {}", static_cast<int>(DXT1), static_cast<int>(DXT5));
        }

        SECTION("mips that differ from the load definition")
        {
            auto other = spec;
            other.m_mip_maps = false;
            iwi = MakeIwi(other, 6);
            expectedError = "its IWI has no mips while the image's load definition has mips";
        }

        SECTION("truncated pixels")
        {
            iwi.resize(iwi.size() - 16u);
            expectedError = "its file size for picmip 0 lies beyond the end of the file";
        }

        SECTION("format neither engine loads")
        {
            iwi[4] = 14;
            expectedError = "its IWI format 14 is not one both engines load";
        }

        SECTION("mips under a largest dimension that is not a power of two")
        {
            spec = ExternalSpec(MAP_2D, DXT5, 300, 4, 1, true);
            iwi = MakeIwi(spec, 6);
            expectedError = "it has mips while its largest dimension 300 is not a power of two";
        }

        AddIW3Image(*source, "picture", spec);
        MockSearchPath resources;
        if (!iwi.empty())
            resources.AddFileData("images/picture.iwi", AsString(iwi));

        Destination destination(GameId::IW4, "RefusedIwiIW4", true);
        porting::AssetPorter porter(porting::SourceScope(*source, {}, withResources ? &resources : nullptr), destination.m_context);
        const auto result = porter.Port<IW3::AssetImage>("picture");
        REQUIRE(!result);
        CAPTURE(result.error());
        CHECK(result.error().starts_with(R"(Could not port IW3 image "picture" of zone "RefusedIwiSource": )"));
        CHECK(result.error().find(expectedError) != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_context.GetZoneAssetCreationState<GeneratedResources>().GetPaths().empty());

        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(destination.m_out.GetMockedFileList().empty());
    }

    TEST_CASE("IW4 images whose IWI can't be ported exactly are refused", "[porting][iw4][iw3][image][iwi]")
    {
        auto source = CreateSourceZone(GameId::IW4, "RefusedIwi8Source");
        const auto spec = ExternalSpec(MAP_2D, DXT1, 16, 16, 1, true);
        auto iwi = MakeIwi(spec, 8);
        std::string expectedError;

        const auto setFlags = [&iwi](const std::uint32_t flags)
        {
            std::memcpy(iwi.data() + 4, &flags, sizeof(flags));
        };

        SECTION("unknown flags")
        {
            setFlags(0x100000);
            expectedError = "its flags 0x100000 have bits whose meaning is unknown";
        }

        SECTION("render target")
        {
            setFlags(0x2000000);
            expectedError = "ask for a dynamic, render target or system memory texture";
        }

        SECTION("1D map type")
        {
            setFlags(0x30000);
            expectedError = "it is a 1D texture";
        }

        SECTION("wrong file size for a picmip")
        {
            std::uint32_t size;
            std::memcpy(&size, iwi.data() + 20, sizeof(size));
            size += 8u;
            std::memcpy(iwi.data() + 20, &size, sizeof(size));
            expectedError = "its file size for picmip 1";
        }

        AddIW4Image(*source, "picture", spec);
        MockSearchPath resources;
        resources.AddFileData("images/picture.iwi", AsString(iwi));

        Destination destination(GameId::IW3, "RefusedIwi8IW3");
        porting::AssetPorter porter(porting::SourceScope(*source, {}, &resources), destination.m_context);
        const auto result = porter.Port<IW4::AssetImage>("picture");
        REQUIRE(!result);
        CAPTURE(result.error());
        CHECK(result.error().find(expectedError) != std::string::npos);
    }

    TEST_CASE("Source IWIs are taken from the source scope's resources only", "[porting][iw3][iw4][image][iwi]")
    {
        const auto spec = ExternalSpec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, false);
        auto firstSpec = spec;
        firstSpec.m_seed = 1;
        auto secondSpec = spec;
        secondSpec.m_seed = 2;

        MockSearchPath firstResources;
        firstResources.AddFileData("images/falloff_linear.iwi", AsString(MakeIwi(firstSpec, 6)));
        MockSearchPath secondResources;
        secondResources.AddFileData("images/falloff_linear.iwi", AsString(MakeIwi(secondSpec, 6)));

        for (const auto& [resources, expected] : {
                 std::pair{&firstResources,  &firstSpec },
                 std::pair{&secondResources, &secondSpec}
        })
        {
            auto source = CreateSourceZone(GameId::IW3, "ResolutionSource");
            AddIW3Image(*source, "falloff_linear", spec);

            Destination destination(GameId::IW4, "ResolutionIW4", true);
            destination.m_search_path.AddFileData("images/unrelated.iwi", AsString(MakeIwi(firstSpec, 8)));
            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetImage>("falloff_linear"));
            porter.Complete();
            source.reset();

            WriteAndLoad(destination);
            CheckIwiHoldsTexture(ReadAll(*LoadWrittenIwd(destination), "images/falloff_linear.iwi"), 8, *expected);
        }
    }

    TEST_CASE("A destination file never stands in for a missing source IWI", "[porting][iw3][iw4][image][iwi]")
    {
        const auto spec = ExternalSpec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, false);
        auto source = CreateSourceZone(GameId::IW3, "DestinationOnlySource");
        AddIW3Image(*source, "falloff_linear", spec);
        MockSearchPath sourceResources;

        Destination destination(GameId::IW4, "DestinationOnlyIW4", true);
        destination.m_search_path.AddFileData("images/falloff_linear.iwi", AsString(MakeIwi(spec, 8)));

        porting::AssetPorter porter(porting::SourceScope(*source, {}, &sourceResources), destination.m_context);
        const auto result = porter.Port<IW3::AssetImage>("falloff_linear");
        REQUIRE(!result);
        CHECK(result.error().find(R"("images/falloff_linear.iwi" is not among the resources of the source scope)") != std::string::npos);
    }

    TEST_CASE("A generated IWI never replaces a destination file of the same name", "[porting][iw3][iw4][image][iwi]")
    {
        const std::string destinationFile =
            GENERATE("images/falloff_linear.iwi", "Images/Falloff_Linear.IWI", "IMAGES/FALLOFF_LINEAR.iwi", "images\\falloff_linear.iwi");
        CAPTURE(destinationFile);

        const auto spec = ExternalSpec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, false);
        auto source = CreateSourceZone(GameId::IW3, "ReplaceSource");
        AddIW3Image(*source, "falloff_linear", spec);
        MockSearchPath sourceResources;
        sourceResources.AddFileData("images/falloff_linear.iwi", AsString(MakeIwi(spec, 6)));

        Destination destination(GameId::IW4, "ReplaceIW4", true);
        destination.m_search_path.AddFileData(destinationFile, "unrelated");

        porting::AssetPorter porter(porting::SourceScope(*source, {}, &sourceResources), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetImage>("falloff_linear"));
        porter.Complete();
        CHECK(destination.m_zone->IsValid());

        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->InvalidationReason()
              == std::format(R"(Generated resource "images/falloff_linear.iwi" of zone "ReplaceIW4" would replace the file "{}")", destinationFile));
        CHECK(destination.m_out.GetMockedFileList().empty());

        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("Generated resources are identified by their normalized path", "[porting][image][iwi]")
    {
        GeneratedResources generated;
        REQUIRE(generated.Add("images/Falloff_Linear.iwi", {1, 2, 3}) == std::nullopt);
        CHECK(generated.Add("images\\falloff_linear.IWI", {1, 2, 3}) == std::nullopt);
        CHECK(generated.Add("IMAGES/falloff_linear.iwi", {4}).has_value());
        CHECK(generated.GetPaths() == std::vector<std::string>{"images/Falloff_Linear.iwi"});
        REQUIRE(generated.Get("images/FALLOFF_linear.iwi"));
        CHECK(*generated.Get("images/FALLOFF_linear.iwi") == std::vector<uint8_t>{1, 2, 3});
        CHECK(generated.Open("images/falloff_linear.iwi").IsOpen());
        CHECK(!generated.Open("images/other.iwi").IsOpen());
    }

    TEST_CASE("An IWI that would replace other generated data fails the image and its light definition", "[porting][iw4][iw3][image][lightdef][iwi]")
    {
        const auto spec = ExternalSpec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, false);
        auto source = CreateSourceZone(GameId::IW4, "GeneratedCollisionSource");
        auto* image = AddIW4Image(*source, "falloff_linear", spec);
        AddIW4LightDef(*source, "light", image);
        MockSearchPath resources;
        resources.AddFileData("images/falloff_linear.iwi", AsString(MakeIwi(spec, 8)));

        Destination destination(GameId::IW3, "GeneratedCollisionIW3", true);
        REQUIRE(destination.m_context.GetZoneAssetCreationState<GeneratedResources>().Add("images/Falloff_Linear.iwi", {1, 2, 3}) == std::nullopt);

        porting::AssetPorter porter(porting::SourceScope(*source, {}, &resources), destination.m_context);
        const auto light = porter.Port<IW4::AssetLightDef>("light");
        REQUIRE(!light);
        CAPTURE(light.error());
        const auto& reason = destination.m_zone->InvalidationReason();
        CHECK(reason.starts_with(R"(Could not port IW4 image "falloff_linear" of zone "GeneratedCollisionSource": )"));
        CHECK(reason.find(
                  R"(its pixels can't be written to "images/falloff_linear.iwi": the generated resource "images/Falloff_Linear.iwi" already holds other data)")
              != std::string::npos);
        CHECK(light.error().starts_with(
            R"(Could not port IW4 lightdef "light" of zone "GeneratedCollisionSource": its attenuation image could not be ported: )"));
        CHECK(light.error().ends_with(reason));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);

        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(destination.m_out.GetMockedFileList().empty());
    }
} // namespace
