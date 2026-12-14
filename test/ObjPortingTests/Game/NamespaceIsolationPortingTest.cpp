#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/ImageTransfer.h"
#include "Game/IW3IW4/StreamedSoundTransfer.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "Porting/NamespaceIsolation.h"
#include "PortingTestUtils.h"
#include "SearchPath/MockSearchPath.h"
#include "SoundTestUtils.h"
#include "XModelTestUtils.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <format>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace image_test;
using namespace material_test;
using namespace sound_test;

namespace
{
    std::set<std::string> IwdPaths(ISearchPath& iwd)
    {
        std::set<std::string> paths;
        iwd.Find(SearchPathSearchOptions().IncludeSubdirectories(true),
                 [&paths](const std::string& path)
                 {
                     paths.emplace(GeneratedResources::NormalizePath(path));
                 });
        return paths;
    }

    std::string RelocatedPath(const porting::iw3_iw4::StreamedLocation& location)
    {
        return std::format("sound/{}/{}", location.m_directory, location.m_name);
    }

    class StreamedSource
    {
    public:
        explicit StreamedSource(const std::string& zoneName)
            : m_builder(GameId::IW3, zoneName),
              m_curve(m_builder.Curve(zoneName + "_curve",
                                      {
                                          {0.0f, 1.0f},
                                          {1.0f, 0.0f}
        })),
              m_map(m_builder.Map("", true, DEFAULT_ROUTING))
        {
        }

        IW3::snd_alias_list_t* List(const std::string& name, const std::vector<std::pair<std::string, std::string>>& files)
        {
            std::vector<IW3::snd_alias_t> entries;
            for (const auto& [directory, file] : files)
            {
                auto entry = m_builder.Entry(name, nullptr, m_curve, m_map, Iw3Flags("ambient", 0u, 2u));
                m_builder.Stream(entry, directory.c_str(), file.c_str());
                entries.emplace_back(entry);
            }
            return m_builder.List(name, entries);
        }

        Zone& GetZone()
        {
            return *m_builder.m_zone;
        }

        SourceBuilder<IW3::snd_alias_list_t> m_builder;

    private:
        IW3::SndCurve* m_curve;
        IW3::SpeakerMap* m_map;
    };

    std::string StreamedPathOf(const Zone& zone, const std::string& alias, const int entry = 0)
    {
        const auto* list = zone.m_pools.GetAsset<IW4::AssetSound>(alias);
        REQUIRE(list);
        REQUIRE(list->Asset()->head[entry].soundFile->type == IW4::SAT_STREAMED);
        const auto& streamed = list->Asset()->head[entry].soundFile->u.streamSnd;
        return std::format("sound/{}/{}", streamed.dir, streamed.name);
    }

    TEST_CASE("Streamed files keep their path unless different destination contents hold it", "[porting][iw3][iw4][sound][streamed][namespace]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        const auto wind = MakeWave(1u, 22050u, 140u, false);
        const auto storm = MakeWave(2u, 44100u, 60u, false);
        const auto stockRain = MakeWave(1u, 22050u, 120u, false);
        const auto stockStorm = MakeWave(2u, 44100u, 61u, false);

        MockSearchPath stockFiles;
        stockFiles.AddFileData("sound/Ambient/RAIN.wav", AsText(stockRain));
        stockFiles.AddFileData("sound/ambient/wind.wav", AsText(wind));
        stockFiles.AddFileData("sound/ambient/storm.wav", AsText(stockStorm));

        const auto order = GENERATE(0, 1);
        CAPTURE(order);
        Destination destination(GameId::IW4, "StreamedNamespace", true);
        {
            StreamedSource source("StreamedNamespaceSource");
            source.List("rain_a",
                        {
                            {"ambient", "rain.wav"}
            });
            source.List("rain_b",
                        {
                            {"AMBIENT", "Rain.WAV"}
            });
            source.List("wind",
                        {
                            {"ambient", "wind.wav"}
            });
            source.List("storm",
                        {
                            {"ambient", "storm.wav"},
                            {"ambient", "rain.wav" }
            });
            MockSearchPath files;
            files.AddFileData("sound/ambient/rain.wav", AsText(rain));
            files.AddFileData("sound/ambient/wind.wav", AsText(wind));
            files.AddFileData("sound/ambient/storm.wav", AsText(storm));

            porting::AssetPorter porter(porting::SourceScope(source.GetZone(), {}, &files), destination.m_context, porting::DestinationStock({}, &stockFiles));
            auto names = std::vector<std::string>{"rain_a", "rain_b", "wind", "storm"};
            if (order == 1)
                std::ranges::reverse(names);
            for (const auto& name : names)
            {
                const auto ported = porter.Port<IW3::AssetSound>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }

        const auto relocatedRain = RelocatedPath(porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "rain.wav", rain));
        const auto relocatedStorm = RelocatedPath(porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "storm.wav", storm));
        CHECK(relocatedRain != relocatedStorm);
        CHECK(relocatedRain.starts_with("sound/porting_iw3/"));
        CHECK(relocatedRain.ends_with(".wav"));
        CHECK(relocatedRain.size() - std::string("sound/").size() <= porting::iw3_iw4::MaxStreamedLocation(GameId::IW4));

        const auto loaded = WriteAndLoad(destination);
        CHECK(StreamedPathOf(*loaded, "rain_a") == relocatedRain);
        CHECK(StreamedPathOf(*loaded, "rain_b") == relocatedRain);
        CHECK(StreamedPathOf(*loaded, "wind") == "sound/ambient/wind.wav");
        CHECK(StreamedPathOf(*loaded, "storm", 0) == relocatedStorm);
        CHECK(StreamedPathOf(*loaded, "storm", 1) == relocatedRain);

        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        CHECK(IwdPaths(*iwd) == std::set<std::string>{relocatedRain, relocatedStorm, "sound/ambient/wind.wav"});
        CHECK(ReadResource(*iwd, relocatedRain) == rain);
        CHECK(ReadResource(*iwd, relocatedStorm) == storm);
        CHECK(ReadResource(*iwd, "sound/ambient/wind.wav") == wind);
    }

    TEST_CASE("A streamed file whose path another generated resource holds keeps both contents", "[porting][iw3][iw4][sound][streamed][namespace]")
    {
        const auto first = MakeWave(1u, 22050u, 100u, false);
        const auto second = MakeWave(1u, 22050u, 101u, false);

        Destination destination(GameId::IW4, "StreamedGenerated", true);
        REQUIRE(!destination.m_context.GetZoneAssetCreationState<GeneratedResources>().Add("sound/Ambient/Rain.wav", first));
        {
            StreamedSource source("StreamedGeneratedSource");
            source.List("rain",
                        {
                            {"ambient", "rain.wav"}
            });
            MockSearchPath files;
            files.AddFileData("sound/ambient/rain.wav", AsText(second));
            porting::AssetPorter porter(porting::SourceScope(source.GetZone(), {}, &files), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSound>("rain");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        CHECK(*destination.m_context.GetZoneAssetCreationState<GeneratedResources>().Get("sound/ambient/rain.wav") == first);
        CHECK(StreamedPathOf(*loaded, "rain") == RelocatedPath(porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "rain.wav", second)));
        CHECK(ReadResource(*iwd, StreamedPathOf(*loaded, "rain")) == second);
    }

    TEST_CASE("Streamed paths longer than the destination streamer keeps are relocated", "[porting][iw3][iw4][sound][streamed][namespace]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        const std::string directory = "ambient/very/long/directory/for/the/destination";
        const std::string name = "rain_falling_on_metal.wav";
        REQUIRE(directory.size() + 1u + name.size() > 63u);
        REQUIRE(directory.size() + 1u + name.size() <= 127u);

        StreamedSource source("StreamedLongSource");
        source.List("long_rain",
                    {
                        {directory, name}
        });
        MockSearchPath files;
        files.AddFileData(std::format("sound/{}/{}", directory, name), AsText(rain));

        Destination destination(GameId::IW4, "StreamedLong", true);
        porting::AssetPorter porter(porting::SourceScope(source.GetZone(), {}, &files), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetSound>("long_rain"));
        CHECK(StreamedPathOf(*destination.m_zone, "long_rain") == RelocatedPath(porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, name, rain)));
    }

    struct ImageScene
    {
        std::unique_ptr<Zone> m_stock;
        MockSearchPath m_stock_files;
    };

    ImageSpec ColorSpec(const unsigned seed, const bool external)
    {
        auto spec = external ? ExternalSpec(MAP_2D, oat::D3DFMT_A8R8G8B8, 8, 8, 1, true) : ImageSpec{};
        spec.m_seed = seed;
        return spec;
    }

    TEST_CASE("A converted image that would replace a different stock image takes a private name", "[porting][iw3][iw4][image][namespace]")
    {
        const auto external = GENERATE(false, true);
        CAPTURE(external);

        auto stock = CreateSourceZone(GameId::IW4, "ImageStock");
        AddIW4Techset2d(*stock);
        AddIW4Image(*stock, "wall_col", ColorSpec(9, external));
        MockSearchPath stockFiles;
        if (external)
            stockFiles.AddFileData("images/wall_col.iwi", AsString(MakeIwi(ColorSpec(9, true), 8)));

        const auto sourceSpec = ColorSpec(1, external);
        const auto sourceIwi = MakeIwi(sourceSpec, 6);
        Destination destination(GameId::IW4, "ImagePrivate", true);
        std::string privateName;
        {
            auto source = CreateSourceZone(GameId::IW3, "ImageSource");
            auto* techset = AddIW3Techset2d(*source);
            auto* image = AddIW3Image(*source, "wall_col", sourceSpec);
            AddIW3Material2d(*source, "wall_a", image, techset);
            AddIW3Material2d(*source, "wall_b", image, techset);
            privateName = porting::PrivateAssetName(*image, {"~"});
            MockSearchPath files;
            files.AddFileData("images/wall_col.iwi", AsString(sourceIwi));

            const auto order = GENERATE(0, 1);
            porting::AssetPorter porter(
                porting::SourceScope(*source, {}, &files), destination.m_context, porting::DestinationStock({stock.get()}, &stockFiles));
            for (const auto* name : order == 0 ? std::vector<const char*>{"wall_a", "wall_b"} : std::vector<const char*>{"wall_b", "wall_a"})
            {
                const auto ported = porter.Port<IW3::AssetMaterial>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }
        REQUIRE(privateName.size() <= porting::iw3_iw4::MAX_IMAGE_NAME);

        const auto loaded = WriteAndLoad(destination);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetImage>("wall_col"));
        const auto* image = loaded->m_pools.GetAsset<IW4::AssetImage>(privateName);
        REQUIRE(image);
        CHECK(std::string(image->Asset()->name) == privateName);
        for (const auto* name : {"wall_a", "wall_b"})
        {
            const auto* material = loaded->m_pools.GetAsset<IW4::AssetMaterial>(name);
            REQUIRE(material);
            CHECK(material->Asset()->textureTable[0].u.image == image->Asset());
        }

        const auto iwd = LoadWrittenIwd(destination);
        if (external)
        {
            REQUIRE(iwd);
            CHECK(IwdPaths(*iwd) == std::set<std::string>{std::format("images/{}.iwi", privateName)});
            const auto written = ReadAll(*iwd, std::format("images/{}.iwi", privateName));
            CheckIwiHoldsTexture(written, 8, sourceSpec);
        }
        else
        {
            CHECK(image->Asset()->texture.loadDef->resourceSize > 0);
            CHECK((!iwd || IwdPaths(*iwd).empty()));
        }
    }

    TEST_CASE("A converted image equivalent to the stock image refers to it", "[porting][iw3][iw4][image][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "ImageSameStock");
        AddIW4Techset2d(*stock);
        auto stockSpec = ColorSpec(4, true);
        stockSpec.m_category = 3;
        AddIW4Image(*stock, "wall_col", stockSpec);
        MockSearchPath stockFiles;
        stockFiles.AddFileData("images/wall_col.iwi", AsString(MakeIwi(stockSpec, 8)));

        auto source = CreateSourceZone(GameId::IW3, "ImageSameSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "wall_col", stockSpec);
        AddIW3Material2d(*source, "wall", image, techset);
        MockSearchPath files;
        files.AddFileData("images/wall_col.iwi", AsString(MakeIwi(stockSpec, 6)));

        Destination destination(GameId::IW4, "ImageSame", true);
        porting::AssetPorter porter(porting::SourceScope(*source, {}, &files), destination.m_context, porting::DestinationStock({stock.get()}, &stockFiles));
        const auto ported = porter.Port<IW3::AssetMaterial>("wall");
        if (!ported)
            FAIL(ported.error());
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetImage>("wall_col"));
        const auto* added = destination.m_zone->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_IMAGE, "wall_col");
        REQUIRE(added);
        CHECK(added->IsReference());
        CHECK(destination.m_context.GetZoneAssetCreationState<GeneratedResources>().GetPaths().empty());
    }

    TEST_CASE("Two source images with one name keep their own pixels in one destination", "[porting][iw3][iw4][image][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "ImageTwinStock");
        AddIW4Techset2d(*stock);

        const auto firstSpec = ColorSpec(1u, false);
        const auto secondSpec = ColorSpec(2u, false);
        Destination destination(GameId::IW4, "ImageTwins", true);
        std::string privateName;
        {
            auto primary = CreateSourceZone(GameId::IW3, "ImageTwinA");
            auto* techset = AddIW3Techset2d(*primary);
            AddIW3Material2d(*primary, "twin_a", AddIW3Image(*primary, "shared_col", firstSpec), techset);
            auto dependency = CreateSourceZone(GameId::IW3, "ImageTwinB");
            auto* otherTechset = AddIW3Techset2d(*dependency);
            auto* other = AddIW3Image(*dependency, "shared_col", secondSpec);
            AddIW3Material2d(*dependency, "twin_b", other, otherTechset);
            privateName = porting::PrivateAssetName(*other, {"~"});

            porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context, porting::DestinationStock({stock.get()}));
            for (const auto* name : {"twin_a", "twin_b"})
            {
                const auto ported = porter.Port<IW3::AssetMaterial>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        for (const auto& [name, spec, imageName] :
             {std::tuple(std::string("twin_a"), firstSpec, std::string("shared_col")), std::tuple(std::string("twin_b"), secondSpec, privateName)})
        {
            CAPTURE(name);
            const auto* material = loaded->m_pools.GetAsset<IW4::AssetMaterial>(name);
            REQUIRE(material);
            const auto* image = material->Asset()->textureTable[0].u.image;
            CHECK(std::string(image->name) == imageName);
            const auto& loadDef = *image->texture.loadDef;
            CHECK(std::vector<std::uint8_t>(loadDef.data, loadDef.data + loadDef.resourceSize) == MakePixels(spec));
        }
    }

    TEST_CASE("Light definitions and cube maps follow a relocated image", "[porting][iw4][iw3][image][lightdef][namespace]")
    {
        auto spec = ExternalSpec(MAP_CUBE, oat::D3DFMT_A8R8G8B8, 4, 4, 1, false);
        spec.m_seed = 5;
        auto stockSpec = spec;
        stockSpec.m_seed = 6;

        auto stock = CreateSourceZone(GameId::IW3, "LightStock");
        AddIW3Image(*stock, "light_falloff", stockSpec);
        MockSearchPath stockFiles;
        stockFiles.AddFileData("images/light_falloff.iwi", AsString(MakeIwi(stockSpec, 6)));

        const auto sourceIwi = MakeIwi(spec, 8);
        Destination destination(GameId::IW3, "LightPrivate", true);
        std::string privateName;
        {
            auto source = CreateSourceZone(GameId::IW4, "LightSource");
            auto* image = AddIW4Image(*source, "light_falloff", spec);
            AddIW4LightDef(*source, "light", image);
            privateName = porting::PrivateAssetName(*image, {"~"});
            MockSearchPath files;
            files.AddFileData("images/light_falloff.iwi", AsString(sourceIwi));
            porting::AssetPorter porter(
                porting::SourceScope(*source, {}, &files), destination.m_context, porting::DestinationStock({stock.get()}, &stockFiles));
            const auto ported = porter.Port<IW4::AssetLightDef>("light");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* light = loaded->m_pools.GetAsset<IW3::AssetLightDef>("light");
        REQUIRE(light);
        CHECK(std::string(light->Asset()->attenuation.image->name) == privateName);
        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        const auto written = ReadAll(*iwd, std::format("images/{}.iwi", privateName));
        CheckIwiHoldsTexture(written, 6, spec);
        CHECK(std::vector<std::uint8_t>(written.begin() + 28, written.end()) == std::vector<std::uint8_t>(sourceIwi.begin() + 32, sourceIwi.end()));
    }

    TEST_CASE("Engine images keep their stock references", "[porting][iw3][iw4][image][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "EngineStock");
        AddIW4Techset2d(*stock);
        AddIW4Image(*stock, "$gray", ImageSpec{.m_seed = 3});

        auto source = CreateSourceZone(GameId::IW3, "EngineSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "$gray", ImageSpec{.m_seed = 3});
        AddIW3Material2d(*source, "gray_mtl", image, techset);

        Destination destination(GameId::IW4, "Engine");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(porter.Port<IW3::AssetMaterial>("gray_mtl"));
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetImage>("$gray"));
        const auto* added = destination.m_zone->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_IMAGE, "$gray");
        REQUIRE(added);
        CHECK(added->IsReference());

        auto differentStock = CreateSourceZone(GameId::IW4, "EngineDifferentStock");
        AddIW4Techset2d(*differentStock);
        AddIW4Image(*differentStock, "$gray", ImageSpec{.m_seed = 4});
        Destination refused(GameId::IW4, "EngineRefused");
        porting::AssetPorter refusedPorter(porting::SourceScope(*source), refused.m_context, porting::DestinationStock({differentStock.get()}));
        const auto ported = refusedPorter.Port<IW3::AssetMaterial>("gray_mtl");
        REQUIRE(!ported);
        CHECK(ported.error().contains(R"(IW4 image "$gray" of zone "EngineDifferentStock" can't be used: its pixels differ from the source image's)"));
    }

    TEST_CASE("Assets requested by name never replace different destination assets", "[porting][iw3][iw4][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "NamedStock");
        AddIW4Image(*stock, "Poster_Col", ImageSpec{.m_seed = 7});

        auto source = CreateSourceZone(GameId::IW3, "NamedSource");
        AddIW3Image(*source, "poster_col", ImageSpec{.m_seed = 1});
        AddIW3Image(*source, "other_col", ImageSpec{.m_seed = 2});

        Destination destination(GameId::IW4, "Named");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        REQUIRE(porter.Port<IW3::AssetImage>("other_col"));
        const auto ported = porter.Port<IW3::AssetImage>("poster_col");
        REQUIRE(!ported);
        CHECK(ported.error().contains(R"(it would replace IW4 image "Poster_Col" of zone "NamedStock")"));
        CHECK(destination.m_zone->InvalidationReason() == ported.error());
        CHECK(!porter.Port<IW3::AssetImage>("other_col"));
        CHECK(destination.m_zone->InvalidationReason() == ported.error());
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));

        Destination outside(GameId::IW4, "NamedOutside");
        porting::AssetPorter outsidePorter(
            porting::SourceScope(*source), outside.m_context, porting::DestinationStock({}, nullptr, std::vector<const Zone*>{stock.get()}));
        CHECK(!outsidePorter.Port<IW3::AssetImage>("poster_col"));
        CHECK(!outside.m_zone->m_pools.GetAsset<IW4::AssetImage>("Poster_Col"));
    }

    TEST_CASE("A conflict found below an asset already built invalidates the destination with the first diagnostic", "[porting][iw3][iw4][sound][namespace]")
    {
        SourceBuilder<IW4::snd_alias_list_t> stockBuilder(GameId::IW4, "SecondaryStock");
        auto* stockCurve = stockBuilder.Curve("stock_curve",
                                              {
                                                  {0.0f, 1.0f},
                                                  {1.0f, 0.0f}
        });
        auto* stockMap = stockBuilder.Map("", true, DEFAULT_ROUTING);
        stockBuilder.List("explosion_layer",
                          std::vector<IW4::snd_alias_t>{
                              stockBuilder.Entry("explosion_layer", stockBuilder.Sound("stock.wav"), stockCurve, stockMap, Iw4Flags("physics", 0u, 1u))});

        SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "SecondarySource");
        auto* curve = source.Curve("curve",
                                   {
                                       {0.0f, 1.0f},
                                       {1.0f, 0.0f}
        });
        auto* map = source.Map("", true, DEFAULT_ROUTING);
        auto entry = source.Entry("explosion", source.Sound("explosion.wav"), curve, map, Iw3Flags("physics", 0u, 1u));
        entry.secondaryAliasName = source.m_zone->Memory().Dup("explosion_layer");
        source.List("explosion", std::vector<IW3::snd_alias_t>{entry});
        source.List("explosion_layer",
                    std::vector<IW3::snd_alias_t>{source.Entry("explosion_layer", source.Sound("layer.wav"), curve, map, Iw3Flags("physics", 0u, 1u))});

        Destination destination(GameId::IW4, "Secondary");
        porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context, porting::DestinationStock({stockBuilder.m_zone.get()}));
        REQUIRE(porter.Port<IW3::AssetSoundCurve>("curve"));
        const auto ported = porter.Port<IW3::AssetSound>("explosion");
        REQUIRE(!ported);
        CHECK(ported.error().contains(R"(its secondary alias "explosion_layer")"));
        const auto reason = destination.m_zone->InvalidationReason();
        CHECK(reason.starts_with(R"(Could not port IW3 sound "explosion_layer")"));
        CHECK(reason.contains(R"(it would replace IW4 sound "explosion_layer" of zone "SecondaryStock")"));
    }

    TEST_CASE("Sound curves of one name share a destination when their falloff is the same", "[porting][iw3][iw4][sound][namespace]")
    {
        const auto differ = GENERATE(false, true);
        CAPTURE(differ);

        SourceBuilder<IW3::snd_alias_list_t> common(GameId::IW3, "CurveCommon");
        auto* commonCurve = common.Curve("",
                                         {
                                             {0.0f, 1.0f},
                                             {1.0f, 0.0f}
        });
        auto* commonMap = common.Map("", true, DEFAULT_ROUTING);
        common.List(
            "explo_tree_layer",
            std::vector<IW3::snd_alias_t>{common.Entry("explo_tree_layer", common.Sound("layer.wav"), commonCurve, commonMap, Iw3Flags("physics", 0u, 1u))});

        SourceBuilder<IW3::snd_alias_list_t> map(GameId::IW3, "CurveMap");
        auto* mapCurve = differ ? map.Curve("",
                                            {
                                                {0.0f, 1.0f},
                                                {0.5f, 0.2f},
                                                {1.0f, 0.0f}
        })
                                : map.Curve("", {{0.0f, 1.0f}, {1.0f, 0.0f}});
        auto* mapSpeakers = map.Map("", true, DEFAULT_ROUTING);
        auto entry = map.Entry("explo_tree", map.Sound("tree.wav"), mapCurve, mapSpeakers, Iw3Flags("physics", 0u, 1u));
        entry.secondaryAliasName = map.m_zone->Memory().Dup("explo_tree_layer");
        map.List("explo_tree", std::vector<IW3::snd_alias_t>{entry});

        Destination destination(GameId::IW4, "Curves");
        {
            porting::AssetPorter porter(porting::SourceScope(*map.m_zone, {common.m_zone.get()}), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSound>("explo_tree");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* tree = loaded->m_pools.GetAsset<IW4::AssetSound>("explo_tree");
        const auto* layer = loaded->m_pools.GetAsset<IW4::AssetSound>("explo_tree_layer");
        REQUIRE(tree);
        REQUIRE(layer);
        const auto* treeCurve = tree->Asset()->head[0].volumeFalloffCurve;
        const auto* layerCurve = layer->Asset()->head[0].volumeFalloffCurve;
        CHECK((treeCurve == layerCurve) == !differ);
        CHECK(treeCurve->knotCount == (differ ? 3 : 2));
        CHECK(layerCurve->knotCount == 2);
    }

    TEST_CASE("Physics prefixes are kept or generated against the configured namespace", "[porting][iw3][iw4][physpreset][namespace]")
    {
        auto source = CreateSourceZone(GameId::IW3, "TireSource");
        AddIW3PhysPreset(*source, "tire", 8.0f, "physics_tire");

        auto map = CreateSourceZone(GameId::IW4, "mp_rust_like");
        AddDefaultSoundList<IW4::snd_alias_list_t>(*map, "physics_tire_default");

        for (const auto withMap : {false, true})
        {
            CAPTURE(withMap);
            Destination destination(GameId::IW4, "Tire");
            porting::AssetPorter porter(porting::SourceScope(*source),
                                        destination.m_context,
                                        porting::DestinationStock({}, nullptr, withMap ? std::vector<const Zone*>{map.get()} : std::vector<const Zone*>{}));
            const auto ported = porter.Port<IW3::AssetPhysPreset>("tire");
            REQUIRE(ported);
            const auto* preset = static_cast<const IW4::PhysPreset*>((*ported)->m_ptr);
            CHECK(std::string(preset->sndAliasPrefix) == (withMap ? "porting_iw3_physics_tire" : "physics_tire"));
        }
    }

    TEST_CASE("Physics prefixes stay distinct under the 63 characters the engines compare", "[porting][iw3][iw4][physpreset][namespace]")
    {
        const std::string head(51, 'p');
        auto source = CreateSourceZone(GameId::IW3, "LongSource");
        AddIW3PhysPreset(*source, "long", 8.0f, head.c_str());

        SECTION("a namespace preset whose first 63 characters equal the generated prefix")
        {
            auto stock = CreateSourceZone(GameId::IW4, "LongStock");
            AddDefaultSoundList<IW4::snd_alias_list_t>(*stock, head + "_default");
            const auto stored = std::format("PORTING_IW3_{}_and_more_after_the_limit", std::string(head));
            AddIW4PhysPreset(*stock, "stock_long", 8.0f, stored.c_str(), false, false);
            Destination destination(GameId::IW4, "LongShared");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto ported = porter.Port<IW3::AssetPhysPreset>("long");
            REQUIRE(!ported);
            CHECK(ported.error().contains(R"(which shares its sound set with the destination namespace's preset "stock_long")"));
        }

        SECTION("a kept prefix equal to the first 63 characters of a namespace prefix")
        {
            const std::string kept(63, 'k');
            auto keptSource = CreateSourceZone(GameId::IW3, "KeptSource");
            AddIW3PhysPreset(*keptSource, "kept", 8.0f, kept.c_str());
            auto stock = CreateSourceZone(GameId::IW4, "KeptStock");
            const auto longer = kept + "_longer";
            AddIW4PhysPreset(*stock, "stock_longer", 8.0f, longer.c_str(), false, false);
            Destination destination(GameId::IW4, "KeptShared");
            porting::AssetPorter porter(porting::SourceScope(*keptSource), destination.m_context, porting::DestinationStock({stock.get()}));
            const auto ported = porter.Port<IW3::AssetPhysPreset>("kept");
            REQUIRE(!ported);
            CHECK(ported.error().contains("longer than the 63 characters"));
        }
    }
} // namespace
