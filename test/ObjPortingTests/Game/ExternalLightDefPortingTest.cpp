#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/MockSearchPath.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <string>
#include <vector>

using namespace porting_test;
using namespace image_test;

namespace
{
    ImageSpec Falloff(const unsigned seed)
    {
        auto spec = ExternalSpec(MAP_2D, oat::D3DFMT_L8, 32, 1, 1, false);
        spec.m_semantic = 1;
        spec.m_seed = seed;
        return spec;
    }

    std::vector<std::string> IwdEntries(ISearchPath& iwd)
    {
        std::vector<std::string> entries;
        iwd.Find(SearchPathSearchOptions().IncludeSubdirectories(true),
                 [&entries](const std::string& entry)
                 {
                     entries.emplace_back(entry);
                 });
        return entries;
    }

    TEST_CASE("IW3 light definitions sharing an external image port to IW4 with one image and one IWI", "[porting][iw3][iw4][lightdef][iwi]")
    {
        const auto imageOrder = GENERATE(0, 1, 2);
        CAPTURE(imageOrder);

        Destination destination(GameId::IW4, "SharedIwiIW4", true);
        {
            auto source = CreateSourceZone(GameId::IW3, "SharedIwiSource");
            auto* image = AddIW3Image(*source, "falloff_linear", Falloff(4));
            AddIW3LightDef(*source, "light_a", image, 1);
            AddIW3LightDef(*source, "light_b", image, 35);
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/falloff_linear.iwi", AsString(MakeIwi(Falloff(4), 6, true)));

            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources.get()), destination.m_context);
            if (imageOrder == 0)
                REQUIRE(porter.Port<IW3::AssetImage>("falloff_linear"));
            REQUIRE(porter.Port<IW3::AssetLightDef>("light_a"));
            if (imageOrder == 1)
                REQUIRE(porter.Port<IW3::AssetImage>("falloff_linear"));
            REQUIRE(porter.Port<IW3::AssetLightDef>("light_b"));
            REQUIRE(porter.Port<IW3::AssetImage>("falloff_linear"));

            CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 3u);
            CHECK(destination.m_context.GetZoneAssetCreationState<GeneratedResources>().GetPaths() == std::vector<std::string>{"images/falloff_linear.iwi"});

            porter.Complete();
            resources.reset();
            source.reset();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW4::AssetImage>("falloff_linear");
        REQUIRE(loadedImage);
        CHECK(loadedImage->Asset()->category == 3);
        CHECK(loadedImage->Asset()->width == 32);

        for (const auto& [name, lmapLookupStart] : {
                 std::pair{"light_a", 1 },
                 std::pair{"light_b", 35}
        })
        {
            CAPTURE(name);
            const auto* loadedLight = loadedZone->m_pools.GetAsset<IW4::AssetLightDef>(name);
            REQUIRE(loadedLight);
            CHECK(loadedLight->Asset()->attenuation.image == loadedImage->Asset());
            CHECK(loadedLight->Asset()->lmapLookupStart == lmapLookupStart);
        }

        const auto iwd = LoadWrittenIwd(destination);
        CHECK(IwdEntries(*iwd) == std::vector<std::string>{"images/falloff_linear.iwi"});
        const auto iwi = ReadAll(*iwd, "images/falloff_linear.iwi");
        CheckIwiHoldsTexture(iwi, 8, Falloff(4));
        CHECK((iwi[4] & 1) == 1);
    }

    TEST_CASE("IW4 light definitions with an external image from another zone port to IW3", "[porting][iw4][iw3][lightdef][iwi]")
    {
        Destination destination(GameId::IW3, "StubIwiIW3", true);
        {
            auto primary = CreateSourceZone(GameId::IW4, "StubIwiPrimary");
            auto* stub = AddImageReference<IW4::GfxImage>(*primary, IW4::ASSET_TYPE_IMAGE, "falloff_quadratic");
            AddIW4LightDef(*primary, "light", stub, 69);

            auto dependency = CreateSourceZone(GameId::IW4, "StubIwiDependency");
            AddIW4Image(*dependency, "falloff_quadratic", Falloff(6));

            auto unrelated = CreateSourceZone(GameId::IW4, "StubIwiUnrelated");
            AddIW4Image(*unrelated, "falloff_quadratic", Falloff(7));

            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/falloff_quadratic.iwi", AsString(MakeIwi(Falloff(6), 8)));

            porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}, resources.get()), destination.m_context);
            REQUIRE(porter.Port<IW4::AssetLightDef>("light"));
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW3::AssetImage>("falloff_quadratic");
        const auto* loadedLight = loadedZone->m_pools.GetAsset<IW3::AssetLightDef>("light");
        REQUIRE(loadedImage);
        REQUIRE(loadedLight);
        CHECK(loadedLight->Asset()->attenuation.image == loadedImage->Asset());
        CHECK(loadedLight->Asset()->lmapLookupStart == 69);
        CheckIwiHoldsTexture(ReadAll(*LoadWrittenIwd(destination), "images/falloff_quadratic.iwi"), 6, Falloff(6));
    }

    TEST_CASE("A light definition whose attenuation IWI is missing fails with the image's diagnostic", "[porting][iw3][iw4][lightdef][iwi]")
    {
        auto source = CreateSourceZone(GameId::IW3, "MissingIwiSource");
        auto* image = AddIW3Image(*source, "falloff_linear", Falloff(1));
        AddIW3LightDef(*source, "light", image);
        MockSearchPath resources;

        Destination destination(GameId::IW4, "MissingIwiIW4", true);
        porting::AssetPorter porter(porting::SourceScope(*source, {}, &resources), destination.m_context);
        const auto light = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(!light);

        const auto& reason = destination.m_zone->InvalidationReason();
        CHECK(
            reason
            == R"(Could not port IW3 image "falloff_linear" of zone "MissingIwiSource": its pixels could not be read: "images/falloff_linear.iwi" is not among the resources of the source scope)");
        CHECK(light.error().ends_with(reason));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);

        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(destination.m_out.GetMockedFileList().empty());
    }

    TEST_CASE("lmapLookupStart must place the attenuation image inside the lookup row", "[porting][iw3][iw4][lightdef]")
    {
        const auto lmapLookupStart = GENERATE(0, -5, 480, 1000);
        CAPTURE(lmapLookupStart);

        auto source = CreateSourceZone(GameId::IW3, "LookupSource");
        auto spec = Falloff(1);
        spec.m_external = false;
        spec.m_category = 1;
        auto* image = AddIW3Image(*source, "falloff_linear", spec);
        AddIW3LightDef(*source, "light", image, lmapLookupStart);

        Destination destination(GameId::IW4, "LookupIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto light = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(!light);
        CHECK(light.error().find(std::format(
                  "its lmapLookupStart {} does not place its 32 texel wide attenuation image and its borders inside the 512 texel lookup row", lmapLookupStart))
              != std::string::npos);
    }

    TEST_CASE("lmapLookupStart at the edges of the lookup row is kept", "[porting][iw3][iw4][lightdef]")
    {
        const auto lmapLookupStart = GENERATE(1, 479);
        CAPTURE(lmapLookupStart);

        auto source = CreateSourceZone(GameId::IW3, "LookupEdgeSource");
        auto spec = Falloff(1);
        spec.m_external = false;
        spec.m_category = 1;
        auto* image = AddIW3Image(*source, "falloff_linear", spec);
        AddIW3LightDef(*source, "light", image, lmapLookupStart);

        Destination destination(GameId::IW4, "LookupEdgeIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto light = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(light);
        CHECK(static_cast<IW4::GfxLightDef*>((*light)->m_ptr)->lmapLookupStart == lmapLookupStart);
    }
} // namespace
