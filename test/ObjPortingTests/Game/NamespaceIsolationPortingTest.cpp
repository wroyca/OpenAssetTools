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
#include <map>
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

    TEST_CASE("Streamed locations keep their path up to the destination limit and relocate past it", "[porting][iw3][iw4][sound][streamed][namespace]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        const auto overLimit = GENERATE(false, true);
        CAPTURE(overLimit);
        const std::string directory = "ambient";
        const auto name = std::string(porting::iw3_iw4::MaxStreamedLocation(GameId::IW4) - directory.size() - 1u - 4u + (overLimit ? 1u : 0u), 'r') + ".wav";
        REQUIRE(directory.size() + 1u + name.size() == porting::iw3_iw4::MaxStreamedLocation(GameId::IW4) + (overLimit ? 1u : 0u));
        REQUIRE(porting::iw3_iw4::MaxStreamedLocation(GameId::IW4) == 63u);
        REQUIRE(porting::iw3_iw4::MaxStreamedLocation(GameId::IW3) == 127u);

        StreamedSource source("StreamedBoundarySource");
        source.List("boundary",
                    {
                        {directory, name}
        });
        MockSearchPath files;
        files.AddFileData(std::format("sound/{}/{}", directory, name), AsText(rain));

        Destination destination(GameId::IW4, "StreamedBoundary", true);
        porting::AssetPorter porter(porting::SourceScope(source.GetZone(), {}, &files), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetSound>("boundary"));
        const auto relocated = porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, name, rain);
        CHECK(StreamedPathOf(*destination.m_zone, "boundary") == (overLimit ? RelocatedPath(relocated) : std::format("sound/{}/{}", directory, name)));
    }

    TEST_CASE("Relocated streamed locators fit the destination streamer with their directory and extension", "[porting][iw3][iw4][sound][streamed][namespace]")
    {
        const auto data = MakeWave(1u, 22050u, 10u, false);
        for (const auto game : {GameId::IW3, GameId::IW4})
        {
            for (const auto* name : {"a.wav", "a.mp3", "A_Very_Long_Original_File_Name_That_Is_Not_Kept.WAV"})
            {
                const auto location = porting::iw3_iw4::RelocatedStreamedSound(game, name, data);
                const auto locator = location.m_directory + "\\" + location.m_name;
                CAPTURE(locator);
                CHECK(locator.size() == 48u);
                CHECK(locator.size() <= porting::iw3_iw4::MaxStreamedLocation(GameId::IW4));
            }
        }
        CHECK(porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "a.mp3", data).m_name.ends_with(".mp3"));
        CHECK(porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "a.WAV", data).m_name.ends_with(".wav"));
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
        CHECK(ported.error().contains(R"(IW4 image "$gray" of zone "EngineDifferentStock" can't be used: its pixels differ from the converted image's)"));
    }

    TEST_CASE("Only the images an engine resolves by name keep their name", "[porting][iw3][iw4][image][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "EngineNamesStock");
        AddIW4Techset2d(*stock);
        AddIW4Image(*stock, "$outdoor", ImageSpec{.m_seed = 5});
        AddIW4Image(*stock, "$pixelcostcolorcode", ImageSpec{.m_seed = 6});
        AddIW4Image(*stock, "*lightmap0_primary", ImageSpec{.m_seed = 7});

        auto source = CreateSourceZone(GameId::IW3, "EngineNamesSource");
        auto* techset = AddIW3Techset2d(*source);
        std::vector<std::string> privateNames;
        for (const auto* name : {"$outdoor", "$pixelcostcolorcode", "*lightmap0_primary"})
        {
            auto* image = AddIW3Image(*source, name, ImageSpec{.m_seed = 1});
            AddIW3Material2d(*source, std::format("uses_{}", name + 1), image, techset);
            privateNames.emplace_back(porting::PrivateAssetName(*image, {"~"}));
        }

        Destination destination(GameId::IW4, "EngineNames");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        auto index = 0u;
        for (const auto* name : {"uses_outdoor", "uses_pixelcostcolorcode", "uses_lightmap0_primary"})
        {
            CAPTURE(name);
            const auto ported = porter.Port<IW3::AssetMaterial>(name);
            if (!ported)
                FAIL(ported.error());
            const auto* material = static_cast<const IW4::Material*>((*ported)->m_ptr);
            CHECK(std::string(material->textureTable[0].u.image->name) == privateNames[index++]);
        }
    }

    TEST_CASE("Engine images need the full destination equivalence before a stock reference", "[porting][iw3][iw4][image][namespace]")
    {
        const auto difference = GENERATE(0, 1, 2);
        CAPTURE(difference);
        auto stock = CreateSourceZone(GameId::IW4, "EngineEquivalenceStock");
        AddIW4Techset2d(*stock);
        auto* stockImage = AddIW4Image(*stock, "$identitynormalmap", ImageSpec{.m_semantic = 0, .m_seed = 3});
        static_cast<IW4::GfxImage*>(stockImage->m_ptr)->noPicmip = false;

        auto source = CreateSourceZone(GameId::IW3, "EngineEquivalenceSource");
        auto* techset = AddIW3Techset2d(*source);
        auto* image = AddIW3Image(*source, "$identitynormalmap", ImageSpec{.m_semantic = 5, .m_seed = 3});
        auto& sourceImage = *static_cast<IW3::GfxImage*>(image->m_ptr);
        sourceImage.noPicmip = difference == 1;
        if (difference == 2)
            sourceImage.category = 2;
        AddIW3Material2d(*source, "normal_mtl", image, techset);

        Destination destination(GameId::IW4, "EngineEquivalence");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto ported = porter.Port<IW3::AssetMaterial>("normal_mtl");
        if (difference == 0)
        {
            if (!ported)
                FAIL(ported.error());
            const auto* reference = destination.m_zone->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_IMAGE, "$identitynormalmap");
            REQUIRE(reference);
            CHECK(reference->IsReference());
        }
        else
        {
            REQUIRE(!ported);
            CHECK(ported.error().contains("its sampling and picmip properties differ from the converted image's"));
        }
    }

    TEST_CASE("Look-alike assets whose dependencies resolve to different contents don't share a conversion", "[porting][iw3][iw4][material][namespace]")
    {
        auto stock = CreateSourceZone(GameId::IW4, "LookAlikeStock");
        AddIW4Techset2d(*stock);

        auto primary = CreateSourceZone(GameId::IW3, "LookAlikeA");
        AddIW3Material2d(*primary, "shared_mtl", AddIW3Image(*primary, "img", ImageSpec{.m_seed = 1}), AddIW3Techset2d(*primary));
        auto dependency = CreateSourceZone(GameId::IW3, "LookAlikeB");
        auto* other = AddIW3Material2d(*dependency, "shared_mtl", AddIW3Image(*dependency, "img", ImageSpec{.m_seed = 2}), AddIW3Techset2d(*dependency));

        Destination destination(GameId::IW4, "LookAlike");
        porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto first = porter.Port<IW3::AssetMaterial>("shared_mtl");
        if (!first)
            FAIL(first.error());
        const auto* image = static_cast<const IW4::Material*>((*first)->m_ptr)->textureTable[0].u.image;
        CHECK(std::vector<std::uint8_t>(image->texture.loadDef->data, image->texture.loadDef->data + image->texture.loadDef->resourceSize)
              == MakePixels(ImageSpec{.m_seed = 1}));

        const auto second = porter.Port(*other);
        REQUIRE(!second);
        CHECK(second.error().contains(R"(IW4 material "shared_mtl" is already the port of IW3 material "shared_mtl" of zone "LookAlikeA")"));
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

    TEST_CASE("A secondary alias the destination namespace holds takes a private name its primary refers to", "[porting][iw3][iw4][sound][namespace]")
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
        if (!ported)
            FAIL(ported.error());
        const auto layerName = porter.DestinationNameOf(IW3::ASSET_TYPE_SOUND, "explosion_layer");
        REQUIRE(layerName);
        CHECK(layerName->starts_with("porting_iw3_"));
        porter.Complete();

        const auto loaded = WriteAndLoad(destination);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetSound>("explosion_layer"));
        const auto* explosion = loaded->m_pools.GetAsset<IW4::AssetSound>("explosion");
        REQUIRE(explosion);
        REQUIRE(explosion->Asset()->count == 1u);
        CHECK(std::string(explosion->Asset()->head[0].secondaryAliasName) == *layerName);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>(*layerName));
        CHECK(std::string(stockBuilder.m_zone->m_pools.GetAsset<IW4::AssetSound>("explosion_layer")->Asset()->aliasName) == "explosion_layer");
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

    struct PrivateAliasSource
    {
        PrivateAliasSource()
            : m_source(GameId::IW3, "PrivateAliasSource"),
              m_stock(GameId::IW4, "PrivateAliasStock")
        {
            m_curve = m_source.Curve("curve",
                                     {
                                         {0.0f, 1.0f},
                                         {1.0f, 0.0f}
            });
            m_map = m_source.Map("", true, DEFAULT_ROUTING);
            auto* stockCurve = m_stock.Curve("stock_curve",
                                             {
                                                 {0.0f, 1.0f},
                                                 {1.0f, 0.0f}
            });
            m_stock_map = m_stock.Map("", true, DEFAULT_ROUTING);
            m_stock_curve = stockCurve;
        }

        void Alias(const std::string& name, const std::vector<std::string>& files, const char* secondary = nullptr)
        {
            std::vector<IW3::snd_alias_t> entries;
            for (const auto& file : files)
            {
                auto entry = m_source.Entry(name, m_source.Sound(file), m_curve, m_map, Iw3Flags("physics", 0u, 1u));
                if (secondary)
                    entry.secondaryAliasName = m_source.m_zone->Memory().Dup(secondary);
                entries.emplace_back(entry);
            }
            m_source.List(name, entries);
        }

        void StockAlias(const std::string& name)
        {
            m_stock.List(name,
                         std::vector<IW4::snd_alias_t>{
                             m_stock.Entry(name, m_stock.Sound(name + "_stock.wav"), m_stock_curve, m_stock_map, Iw4Flags("physics", 0u, 1u))});
        }

        porting::DestinationStock Stock() const
        {
            return porting::DestinationStock({m_stock.m_zone.get()});
        }

        SourceBuilder<IW3::snd_alias_list_t> m_source;
        SourceBuilder<IW4::snd_alias_list_t> m_stock;
        IW3::SndCurve* m_curve;
        IW3::SpeakerMap* m_map;
        IW4::SndCurve* m_stock_curve;
        IW4::SpeakerMap* m_stock_map;
    };

    std::string SecondaryOf(const Zone& zone, const std::string& alias)
    {
        const auto* list = zone.m_pools.GetAsset<IW4::AssetSound>(alias);
        REQUIRE(list);
        REQUIRE(list->Asset()->head[0].secondaryAliasName);
        return list->Asset()->head[0].secondaryAliasName;
    }

    TEST_CASE("A secondary alias the namespace loads takes a private name inside a private graph", "[porting][iw3][iw4][sound][namespace][private]")
    {
        PrivateAliasSource source;
        source.Alias("weap_raise", {"raise.wav"}, "weap_raise_layer");
        source.Alias("weap_raise_layer", {"layer1.wav", "layer2.wav", "layer3.wav"});
        source.StockAlias("weap_raise_layer");

        Destination destination(GameId::IW4, "PrivateAlias");
        std::map<std::string, std::string> names;
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_source.m_zone), destination.m_context, source.Stock());
            const auto mapping = porter.PortPrivate<IW3::AssetSound>({"weap_raise"});
            if (!mapping)
                FAIL(mapping.error());
            names.insert(mapping->begin(), mapping->end());
            porter.Complete();
        }
        source.m_source.m_zone.reset();

        REQUIRE(names.at("weap_raise") == "weap_raise");
        const auto layer = names.at("weap_raise_layer");
        CHECK(layer.starts_with("porting_iw3_"));
        const auto loaded = WriteAndLoad(destination);
        CHECK(SecondaryOf(*loaded, "weap_raise") == layer);
        const auto* privateLayer = loaded->m_pools.GetAsset<IW4::AssetSound>(layer);
        REQUIRE(privateLayer);
        CHECK(privateLayer->Asset()->count == 3);
        for (auto i = 0; i < privateLayer->Asset()->count; i++)
            CHECK(std::string(privateLayer->Asset()->head[i].aliasName) == layer);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetSound>("weap_raise_layer"));
    }

    TEST_CASE("Roots sharing a secondary alias share its private copy in every order", "[porting][iw3][iw4][sound][namespace][private]")
    {
        PrivateAliasSource source;
        source.Alias("weap_raise", {"raise.wav"}, "weap_raise_layer");
        source.Alias("weap_drop", {"drop.wav"}, "weap_raise_layer");
        source.Alias("weap_raise_layer", {"layer1.wav", "layer2.wav", "layer3.wav"});
        source.StockAlias("weap_raise_layer");

        std::vector<std::map<std::string, std::string>> results;
        for (const auto& roots : {
                 std::vector<std::string>{"weap_raise", "weap_drop" },
                 std::vector<std::string>{"weap_drop",  "weap_raise"}
        })
        {
            Destination destination(GameId::IW4, "SharedLayer");
            porting::AssetPorter porter(porting::SourceScope(*source.m_source.m_zone), destination.m_context, source.Stock());
            const auto mapping = porter.PortPrivate<IW3::AssetSound>(roots);
            if (!mapping)
                FAIL(mapping.error());
            const auto again = porter.PortPrivate<IW3::AssetSound>({"weap_raise"});
            REQUIRE(again);
            porter.Complete();

            std::map<std::string, std::string> names(mapping->begin(), mapping->end());
            CHECK(std::map<std::string, std::string>(again->begin(), again->end()).at("weap_raise_layer") == names.at("weap_raise_layer"));
            const auto loaded = WriteAndLoad(destination);
            CHECK(SecondaryOf(*loaded, "weap_raise") == names.at("weap_raise_layer"));
            CHECK(SecondaryOf(*loaded, "weap_drop") == names.at("weap_raise_layer"));
            auto lists = 0u;
            for ([[maybe_unused]] const auto* list : loaded->m_pools.PoolAssets<IW4::AssetSound>())
                lists++;
            CHECK(lists == 3u);
            results.emplace_back(std::move(names));
        }
        CHECK(results[0] == results[1]);
    }

    TEST_CASE("Secondary alias cycles keep their private names on both sides", "[porting][iw3][iw4][sound][namespace][private]")
    {
        PrivateAliasSource source;
        source.Alias("loop_a", {"a.wav"}, "loop_b");
        source.Alias("loop_b", {"b.wav"}, "loop_a");
        source.StockAlias("loop_a");
        source.StockAlias("loop_b");

        Destination destination(GameId::IW4, "PrivateCycle");
        std::map<std::string, std::string> names;
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_source.m_zone), destination.m_context, source.Stock());
            const auto mapping = porter.PortPrivate<IW3::AssetSound>({"loop_a"});
            if (!mapping)
                FAIL(mapping.error());
            names.insert(mapping->begin(), mapping->end());
            porter.Complete();
        }
        const auto a = names.at("loop_a");
        const auto b = names.at("loop_b");
        CHECK(a.starts_with("porting_iw3_"));
        CHECK(b.starts_with("porting_iw3_"));
        const auto loaded = WriteAndLoad(destination);
        CHECK(SecondaryOf(*loaded, a) == b);
        CHECK(SecondaryOf(*loaded, b) == a);
    }

    TEST_CASE("A secondary alias that fails inside a private graph invalidates the destination", "[porting][iw3][iw4][sound][namespace][private]")
    {
        PrivateAliasSource source;
        source.Alias("weap_raise", {"raise.wav"}, "weap_raise_layer");
        source.Alias("weap_raise_layer", {"layer.wav"});
        source.StockAlias("weap_raise_layer");
        auto* layer = source.m_source.m_zone->m_pools.GetAsset<IW3::AssetSound>("weap_raise_layer");
        layer->Asset()->head[0].chainAliasName = source.m_source.m_zone->Memory().Dup("elsewhere");

        Destination destination(GameId::IW4, "PrivateFailure");
        porting::AssetPorter porter(porting::SourceScope(*source.m_source.m_zone), destination.m_context, source.Stock());
        const auto mapping = porter.PortPrivate<IW3::AssetSound>({"weap_raise"});
        REQUIRE(!mapping);
        CHECK(mapping.error().contains("chains to"));
        CHECK(destination.m_zone->InvalidationReason().contains(R"(IW3 sound "weap_raise_layer")"));
    }

    TEST_CASE("A secondary alias a physics preset also needs keeps the selection state rule", "[porting][iw3][iw4][sound][physpreset][namespace][private]")
    {
        for (const auto entries : {1u, 3u})
        {
            CAPTURE(entries);
            PrivateAliasSource source;
            std::vector<std::string> files;
            for (auto i = 0u; i < entries; i++)
                files.emplace_back(std::format("tire{}.wav", i));
            source.Alias("weap_tire", {"weap.wav"}, "physics_tire_default");
            source.Alias("physics_tire_default", files);
            AddIW3PhysPreset(*source.m_source.m_zone, "tire", 8.0f, "physics_tire", false);
            source.StockAlias("physics_tire_default");

            Destination destination(GameId::IW4, "PrivatePhysics");
            porting::AssetPorter porter(porting::SourceScope(*source.m_source.m_zone), destination.m_context, source.Stock());
            const auto preset = porter.Port<IW3::AssetPhysPreset>("tire");
            REQUIRE(preset);
            CHECK(std::string(static_cast<const IW4::PhysPreset*>((*preset)->m_ptr)->sndAliasPrefix) == "porting_iw3_physics_tire");
            const auto mapping = porter.PortPrivate<IW3::AssetSound>({"weap_tire"});
            if (entries == 1u)
            {
                if (!mapping)
                    FAIL(mapping.error());
                const std::map<std::string, std::string> names(mapping->begin(), mapping->end());
                CHECK(names.at("physics_tire_default").starts_with("porting_iw3_"));
                CHECK(names.at("physics_tire_default") != "porting_iw3_physics_tire_default");
            }
            else
            {
                REQUIRE(!mapping);
                CHECK(mapping.error().contains("a second port of it under another name"));
            }
        }
    }
} // namespace
