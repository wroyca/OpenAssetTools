#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "Porting/NamespaceIsolation.h"
#include "PortingTestUtils.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sstream>
#include <string>

using namespace porting_test;
using namespace image_test;

namespace
{
    ImageSpec Falloff(const unsigned seed)
    {
        ImageSpec spec;
        spec.m_format = oat::D3DFMT_L8;
        spec.m_width = 32;
        spec.m_height = 1;
        spec.m_mip_maps = false;
        spec.m_semantic = 1;
        spec.m_seed = seed;
        return spec;
    }

    bool HasDependency(const XAssetInfoGeneric& asset, const XAssetInfoGeneric* dependency)
    {
        return std::ranges::find(asset.m_dependencies, dependency) != asset.m_dependencies.end();
    }

    TEST_CASE("IW3 light definitions sharing an image port to IW4 with one image", "[porting][iw3][iw4][lightdef]")
    {
        const auto imageOrder = GENERATE(0, 1, 2);
        CAPTURE(imageOrder);

        auto source = CreateSourceZone(GameId::IW3, "LightDefsIW3Source");
        auto* image = AddIW3Image(*source, "falloff_linear", Falloff(7));
        AddIW3LightDef(*source, "light_a", image, 1);
        AddIW3LightDef(*source, "light_b", image, 35);

        Destination destination(GameId::IW4, "LightDefsIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        XAssetInfoGeneric* portedImage = nullptr;
        if (imageOrder == 0)
            portedImage = *porter.Port<IW3::AssetImage>("falloff_linear");
        const auto lightA = porter.Port<IW3::AssetLightDef>("light_a");
        if (imageOrder == 1)
            portedImage = *porter.Port<IW3::AssetImage>("falloff_linear");
        const auto lightB = porter.Port<IW3::AssetLightDef>("light_b");
        if (imageOrder == 2)
            portedImage = *porter.Port<IW3::AssetImage>("falloff_linear");

        REQUIRE(lightA);
        REQUIRE(lightB);
        REQUIRE(portedImage);
        CHECK(portedImage == destination.m_zone->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "falloff_linear"));
        CHECK(static_cast<IW4::GfxLightDef*>((*lightA)->m_ptr)->attenuation.image == portedImage->m_ptr);
        CHECK(static_cast<IW4::GfxLightDef*>((*lightB)->m_ptr)->attenuation.image == portedImage->m_ptr);
        CHECK(HasDependency(**lightA, portedImage));
        CHECK(HasDependency(**lightB, portedImage));
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 3u);

        porter.Complete();
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW4::AssetImage>("falloff_linear");
        REQUIRE(loadedImage);
        CheckIW4Image(*loadedImage->Asset(), Falloff(7));

        for (const auto& [name, lmapLookupStart] : {
                 std::pair{"light_a", 1 },
                 std::pair{"light_b", 35}
        })
        {
            CAPTURE(name);
            const auto* loadedLight = loadedZone->m_pools.GetAsset<IW4::AssetLightDef>(name);
            REQUIRE(loadedLight);
            CHECK(loadedLight->Asset()->attenuation.image == loadedImage->Asset());
            CHECK(loadedLight->Asset()->attenuation.samplerState == 0x62);
            CHECK(loadedLight->Asset()->lmapLookupStart == lmapLookupStart);
            CHECK(HasDependency(*loadedLight, loadedImage));
        }
    }

    TEST_CASE("IW4 light definitions sharing an image port to IW3 with one image", "[porting][iw4][iw3][lightdef]")
    {
        const auto imageOrder = GENERATE(0, 1, 2);
        CAPTURE(imageOrder);

        auto source = CreateSourceZone(GameId::IW4, "LightDefsIW4Source");
        auto* image = AddIW4Image(*source, "falloff_quadratic", Falloff(9));
        AddIW4LightDef(*source, "light_a", image, 69);
        AddIW4LightDef(*source, "light_b", image, 103);

        Destination destination(GameId::IW3, "LightDefsIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        XAssetInfoGeneric* portedImage = nullptr;
        if (imageOrder == 0)
            portedImage = *porter.Port<IW4::AssetImage>("falloff_quadratic");
        const auto lightA = porter.Port<IW4::AssetLightDef>("light_a");
        if (imageOrder == 1)
            portedImage = *porter.Port<IW4::AssetImage>("falloff_quadratic");
        const auto lightB = porter.Port<IW4::AssetLightDef>("light_b");
        if (imageOrder == 2)
            portedImage = *porter.Port<IW4::AssetImage>("falloff_quadratic");

        REQUIRE(lightA);
        REQUIRE(lightB);
        REQUIRE(portedImage);
        CHECK(static_cast<IW3::GfxLightDef*>((*lightA)->m_ptr)->attenuation.image == portedImage->m_ptr);
        CHECK(static_cast<IW3::GfxLightDef*>((*lightB)->m_ptr)->attenuation.image == portedImage->m_ptr);
        CHECK(HasDependency(**lightA, portedImage));
        CHECK(HasDependency(**lightB, portedImage));

        porter.Complete();
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW3::AssetImage>("falloff_quadratic");
        REQUIRE(loadedImage);
        CheckIW3Image(*loadedImage->Asset(), Falloff(9));

        for (const auto& [name, lmapLookupStart] : {
                 std::pair{"light_a", 69 },
                 std::pair{"light_b", 103}
        })
        {
            CAPTURE(name);
            const auto* loadedLight = loadedZone->m_pools.GetAsset<IW3::AssetLightDef>(name);
            REQUIRE(loadedLight);
            CHECK(loadedLight->Asset()->attenuation.image == loadedImage->Asset());
            CHECK(loadedLight->Asset()->attenuation.samplerState == 0x62);
            CHECK(loadedLight->Asset()->lmapLookupStart == lmapLookupStart);
            CHECK(HasDependency(*loadedLight, loadedImage));
        }
    }

    TEST_CASE("A light definition's image is taken from the source scope through its reference", "[porting][iw3][iw4][lightdef]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "ScopePrimary");
        auto* stub = AddImageReference<IW3::GfxImage>(*primary, IW3::ASSET_TYPE_IMAGE, "falloff_linear");
        AddIW3LightDef(*primary, "light", stub);

        auto dependency = CreateSourceZone(GameId::IW3, "ScopeDependency");
        AddIW3Image(*dependency, "falloff_linear", Falloff(3));

        auto unrelated = CreateSourceZone(GameId::IW3, "Unrelated");
        AddIW3Image(*unrelated, "falloff_linear", Falloff(99));

        Destination destination(GameId::IW4, "ScopeIW4");
        porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context);
        const auto light = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(light);
        CHECK(*porter.Port<IW3::AssetImage>("falloff_linear") == destination.m_zone->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "falloff_linear"));

        porter.Complete();
        primary.reset();
        dependency.reset();
        unrelated.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loadedImage = loadedZone->m_pools.GetAsset<IW4::AssetImage>("falloff_linear");
        REQUIRE(loadedImage);
        CheckIW4Image(*loadedImage->Asset(), Falloff(3));
        const auto* loadedLight = loadedZone->m_pools.GetAsset<IW4::AssetLightDef>("light");
        REQUIRE(loadedLight);
        CHECK(loadedLight->Asset()->attenuation.image == loadedImage->Asset());
    }

    TEST_CASE("A reference with no full asset in the source scope fails the light definition", "[porting][iw3][iw4][lightdef]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "MissingPrimary");
        auto* stub = AddImageReference<IW3::GfxImage>(*primary, IW3::ASSET_TYPE_IMAGE, "falloff_linear");
        AddIW3LightDef(*primary, "light", stub);

        auto unrelated = CreateSourceZone(GameId::IW3, "MissingUnrelated");
        AddIW3Image(*unrelated, "falloff_linear", Falloff(99));

        Destination destination(GameId::IW4, "MissingIW4");
        porting::AssetPorter porter(porting::SourceScope(*primary), destination.m_context);
        const auto light = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(!light);
        CHECK(light.error().find("attenuation image") != std::string::npos);
        CHECK(destination.m_zone->InvalidationReason().find("no zone of the source scope contains") != std::string::npos);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }

    TEST_CASE("A dependency whose destination name belongs to another conversion takes a private name", "[porting][iw3][iw4][lightdef]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "CollisionPrimary");
        AddIW3Image(*primary, "falloff_linear", Falloff(1));

        auto dependency = CreateSourceZone(GameId::IW3, "CollisionDependency");
        auto* otherImage = AddIW3Image(*dependency, "falloff_linear", Falloff(2));
        AddIW3LightDef(*dependency, "light", otherImage);

        Destination destination(GameId::IW4, "CollisionIW4");
        porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetImage>("falloff_linear"));

        const auto light = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(light);
        const auto privateName = porting::PrivateAssetName(*dependency->m_pools.GetAsset<IW3::AssetImage>("falloff_linear"));
        const auto* converted = static_cast<const IW4::GfxLightDef*>((*light)->m_ptr);
        CHECK(std::string(converted->attenuation.image->name) == privateName);
        CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetImage>("falloff_linear"));
        CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetImage>(privateName));
        CHECK(destination.m_zone->IsValid());
    }

    TEST_CASE("A failing image conversion fails the light definition and keeps its diagnostic", "[porting][iw4][iw3][lightdef]")
    {
        auto source = CreateSourceZone(GameId::IW4, "FailingSource");
        auto spec = Falloff(1);
        spec.m_external = true;
        spec.m_category = 3;
        auto* image = AddIW4Image(*source, "falloff_linear", spec);
        AddIW4LightDef(*source, "light", image);

        Destination destination(GameId::IW3, "FailingIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto light = porter.Port<IW4::AssetLightDef>("light");
        REQUIRE(!light);
        CAPTURE(light.error());

        const auto& reason = destination.m_zone->InvalidationReason();
        CHECK(reason.starts_with(R"(Could not port IW4 image "falloff_linear" of zone "FailingSource")"));
        CHECK(reason.find(R"("images/falloff_linear.iwi" is needed, but the source scope has no resources)") != std::string::npos);
        CHECK(light.error().starts_with(R"(Could not port IW4 lightdef "light" of zone "FailingSource": its attenuation image could not be ported: )"));
        CHECK(light.error().ends_with(reason));

        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
        CHECK(destination.m_context.LoadDependency<IW3::AssetLightDef>("light") == nullptr);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
        CHECK(!porter.Port<IW4::AssetImage>("falloff_linear"));

        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("A light definition refers only to dependencies recorded for it", "[porting][iw3][iw4][lightdef]")
    {
        auto source = CreateSourceZone(GameId::IW3, "UnrecordedSource");
        auto* image = AddIW3Image(*source, "falloff_linear", Falloff(1));
        auto* other = AddIW3Image(*source, "falloff_other", Falloff(2));
        auto* light = AddIW3LightDef(*source, "light", image);
        static_cast<IW3::GfxLightDef*>(light->m_ptr)->attenuation.image = static_cast<IW3::GfxImage*>(other->m_ptr);

        Destination destination(GameId::IW4, "UnrecordedIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto result = porter.Port<IW3::AssetLightDef>("light");
        REQUIRE(!result);
        CHECK(result.error().find("not among the dependencies recorded") != std::string::npos);
    }

    TEST_CASE("Completed ports stay usable after the source zones are gone", "[porting][lifetime][lightdef]")
    {
        auto source = CreateSourceZone(GameId::IW3, "CompleteSource");
        auto* image = AddIW3Image(*source, "falloff_linear", Falloff(1));
        AddIW3LightDef(*source, "light", image);

        Destination destination(GameId::IW4, "CompleteIW4");
        const XAssetInfoGeneric* light;
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            light = *porter.Port<IW3::AssetLightDef>("light");
            porter.Complete();
        }

        source.reset();
        auto replacement = CreateSourceZone(GameId::IW3, "CompleteSource");
        AddIW3Image(*replacement, "falloff_linear", Falloff(5));

        CHECK(destination.m_context.LoadDependency<IW4::AssetLightDef>("light") == light);
        CHECK(destination.m_context.LoadReferenceDependency<IW4::AssetImage>(",falloff_linear")
              == destination.m_zone->m_pools.GetAsset(IW4::ASSET_TYPE_IMAGE, "falloff_linear"));

        porting::AssetPorter laterPorter(porting::SourceScope(*replacement), destination.m_context);
        const auto later = laterPorter.Port<IW3::AssetImage>("falloff_linear");
        REQUIRE(!later);
        CHECK(later.error().find("already complete") != std::string::npos);
        CHECK(destination.m_zone->IsValid());
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 2u);
    }
} // namespace
