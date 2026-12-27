#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/SoundAliasTransfer.h"
#include "Game/IW3IW4/SoundCompatibility.h"
#include "Game/IW3IW4/SoundCurveTransfer.h"
#include "Game/IW3IW4/SpeakerMapTransfer.h"
#include "Game/IW3IW4/StreamedSoundTransfer.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "OatTestPaths.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/SearchPaths.h"
#include "SoundTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockTestUtils.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace sound_test;

namespace
{
    template<typename Curve_t> porting::iw3_iw4::FalloffCurve CurveOf(const Curve_t& curve)
    {
        auto recovered = porting::iw3_iw4::RecoverFalloffCurve(curve);
        REQUIRE(recovered);
        return *recovered;
    }

    std::vector<double> ProbeFractions(const Knots& knots)
    {
        std::vector<double> fractions{-0.75, -0.01, 0.0001, 0.5, 0.9999};
        for (auto i = 0uz; i < knots.size(); i++)
        {
            fractions.emplace_back(knots[i].first);
            if (i + 1u < knots.size())
            {
                fractions.emplace_back((static_cast<double>(knots[i].first) * 2.0 + knots[i + 1u].first) / 3.0);
                fractions.emplace_back((static_cast<double>(knots[i].first) + knots[i + 1u].first * 2.0) / 3.0);
            }
        }
        std::erase_if(fractions,
                      [](const double fraction)
                      {
                          return fraction >= 1.0;
                      });
        return fractions;
    }

    void CheckSameFunction(const porting::iw3_iw4::FalloffCurve& expected, const porting::iw3_iw4::FalloffCurve& actual, const Knots& knots)
    {
        for (const auto fraction : ProbeFractions(knots))
        {
            CAPTURE(fraction);
            CHECK(porting::iw3_iw4::EvaluateFalloffCurve(actual, fraction)
                  == Catch::Approx(porting::iw3_iw4::EvaluateFalloffCurve(expected, fraction)).margin(1e-6));
        }
        for (const auto distance : {0.0, 120.0, 150.0, 300.0, 599.0, 600.0, 900.0})
        {
            CAPTURE(distance);
            CHECK(porting::iw3_iw4::EvaluateFalloff(actual, distance, 120.0, 600.0)
                  == Catch::Approx(porting::iw3_iw4::EvaluateFalloff(expected, distance, 120.0, 600.0)).margin(1e-6));
        }
    }

    template<typename Map_t> void CheckRouting(const Map_t& map, const std::string& name, const bool isDefault, const RoutingGains& routing)
    {
        const auto recovered = porting::iw3_iw4::RecoverSpeakerMap(map);
        REQUIRE(recovered);
        CHECK(recovered->m_name == name);
        CHECK(recovered->m_is_default == isDefault);
        for (auto input = 0uz; input < 2u; input++)
        {
            for (auto output = 0uz; output < 2u; output++)
                CHECK(recovered->m_routings[input][output].m_gains == GainsOf(routing, input, output));
        }
    }

    template<typename SourceList_t, typename SourceAsset_t>
    std::string PortError(SourceBuilder<SourceList_t>& source, const GameId destinationGame, const std::string& name)
    {
        Destination destination(destinationGame, "SoundAliasRefused");
        porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
        const auto ported = porter.Port<SourceAsset_t>(name);
        REQUIRE(!ported);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->InvalidationReason() == ported.error());
        const auto soundType =
            destinationGame == GameId::IW4 ? static_cast<asset_type_t>(IW4::ASSET_TYPE_SOUND) : static_cast<asset_type_t>(IW3::ASSET_TYPE_SOUND);
        CHECK(destination.m_zone->m_pools.GetAsset(soundType, name) == nullptr);
        return ported.error();
    }

    TEST_CASE("IW3 falloff curves port to IW4 knot for knot", "[porting][iw3][iw4][sound]")
    {
        for (const auto& knots : std::vector<Knots>{
                 {},
                 {{0.0f, 1.0f}},
                 {{0.0f, 1.0f}, {1.0f, 0.0f}},
                 {{0.0f, 1.0f}, {0.25f, 0.65f}, {0.5f, 0.42f}, {0.75f, 0.2f}, {1.0f, 0.0f}},
                 {{0.0f, 1.0f}, {0.1f, 0.9f}, {0.3f, 0.9f}, {0.3f, 0.4f}, {0.5f, 0.35f}, {0.6f, 0.2f}, {0.8f, 0.1f}, {0.9f, 0.05f}},
                 {{0.2f, 1.0f}, {0.4f, 0.5f}, {0.7f, 0.1f}},
        })
        {
            CAPTURE(knots.size());
            SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "CurveIW3Source");
            const auto expected = CurveOf(*source.Curve("test_curve", knots));

            Destination destination(GameId::IW4, "CurveIW3ToIW4");
            {
                porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
                REQUIRE(porter.Port<IW3::AssetSoundCurve>("test_curve"));
                porter.Complete();
            }
            source.m_zone.reset();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetSoundCurve>("test_curve");
            REQUIRE(loaded);
            CHECK(std::string(loaded->Asset()->filename) == "test_curve");
            REQUIRE(loaded->Asset()->knotCount == knots.size());
            for (auto i = 0uz; i < knots.size(); i++)
            {
                CHECK(loaded->Asset()->knots[i][0] == knots[i].first);
                CHECK(loaded->Asset()->knots[i][1] == knots[i].second);
            }
            CheckSameFunction(expected, CurveOf(*loaded->Asset()), knots);
        }
    }

    TEST_CASE("IW4 falloff curves port to IW3 reduced only where the curve stays the same", "[porting][iw4][iw3][sound]")
    {
        const Knots eight{
            {0.0f,  1.0f },
            {0.02f, 0.8f },
            {0.2f,  0.65f},
            {0.4f,  0.45f},
            {0.6f,  0.35f},
            {0.8f,  0.25f},
            {0.9f,  0.15f},
            {1.0f,  0.0f }
        };
        const Knots sampled{
            {0.0f,    1.0f    },
            {0.0625f, 0.9375f },
            {0.125f,  0.875f  },
            {0.1875f, 0.8125f },
            {0.25f,   0.75f   },
            {0.375f,  0.5f    },
            {0.5f,    0.25f   },
            {0.5625f, 0.21875f},
            {0.625f,  0.1875f },
            {0.6875f, 0.15625f},
            {0.75f,   0.125f  },
            {0.8125f, 0.09375f},
            {0.875f,  0.0625f },
            {0.9375f, 0.03125f},
            {1.0f,    0.0f    },
            {1.0f,    0.0f    }
        };
        const Knots trailing{
            {0.0f, 1.0f },
            {0.1f, 0.7f },
            {0.2f, 0.6f },
            {0.3f, 0.45f},
            {0.5f, 0.3f },
            {0.7f, 0.2f },
            {1.0f, 0.0f },
            {1.5f, 0.3f },
            {2.0f, 0.9f }
        };

        for (const auto& [knots, expectedCount] : std::vector<std::tuple<Knots, std::size_t>>{
                 {eight,    8u},
                 {sampled,  4u},
                 {trailing, 7u},
        })
        {
            CAPTURE(knots.size());
            SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "CurveIW4Source");
            const auto expected = CurveOf(*source.Curve("test_curve", knots));

            Destination destination(GameId::IW3, "CurveIW4ToIW3");
            {
                porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
                REQUIRE(porter.Port<IW4::AssetSoundCurve>("test_curve"));
                porter.Complete();
            }
            source.m_zone.reset();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetSoundCurve>("test_curve");
            REQUIRE(loaded);
            CHECK(loaded->Asset()->knotCount == static_cast<int>(expectedCount));
            if (knots.size() <= porting::iw3_iw4::IW3_CURVE_KNOT_CAPACITY)
            {
                for (auto i = 0uz; i < knots.size(); i++)
                {
                    CHECK(loaded->Asset()->knots[i][0] == knots[i].first);
                    CHECK(loaded->Asset()->knots[i][1] == knots[i].second);
                }
            }
            CheckSameFunction(expected, CurveOf(*loaded->Asset()), knots);
        }
    }

    TEST_CASE("Falloff curves that don't fit or are malformed are refused", "[porting][iw3][iw4][sound]")
    {
        {
            SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "CurveRefusedSource");
            source.Curve("test_curve",
                         {
                             {0.0f, 1.0f },
                             {0.1f, 0.8f },
                             {0.2f, 0.7f },
                             {0.3f, 0.5f },
                             {0.4f, 0.45f},
                             {0.5f, 0.3f },
                             {0.6f, 0.25f},
                             {0.8f, 0.1f },
                             {1.0f, 0.0f }
            });
            Destination destination(GameId::IW3, "CurveRefused");
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
            const auto ported = porter.Port<IW4::AssetSoundCurve>("test_curve");
            REQUIRE(!ported);
            CHECK(ported.error().contains("its 9 knots reduce to no fewer than 9 without changing the curve, more than the 8 the destination holds"));
            CHECK(!destination.m_zone->IsValid());
        }

        for (const auto& [knotCount, nan, error] : std::vector<std::tuple<int, bool, std::string>>{
                 {9,  false, "its knot count 9 is outside the 0 to 8 knots the curve holds" },
                 {-5, false, "its knot count -5 is outside the 0 to 8 knots the curve holds"},
                 {3,  true,  "its knot 1 (nan, 0.5) is not finite"                          },
        })
        {
            CAPTURE(error);
            SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "CurveMalformedSource");
            auto* curve = source.Curve("test_curve",
                                       {
                                           {0.0f, 1.0f},
                                           {0.5f, 0.5f},
                                           {1.0f, 0.0f}
            },
                                       knotCount);
            if (nan)
                curve->knots[1][0] = std::numeric_limits<float>::quiet_NaN();
            Destination destination(GameId::IW4, "CurveMalformed");
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSoundCurve>("test_curve");
            REQUIRE(!ported);
            CHECK(ported.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
        }

        {
            SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "CurveOversizedSource");
            source.Curve("test_curve",
                         {
                             {0.0f, 1.0f},
                             {1.0f, 0.0f}
            },
                         17);
            Destination destination(GameId::IW3, "CurveOversized");
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
            const auto ported = porter.Port<IW4::AssetSoundCurve>("test_curve");
            REQUIRE(!ported);
            CHECK(ported.error().contains("its knot count 17 is outside the 0 to 16 knots the curve holds"));
        }
    }

    TEST_CASE("IW3 alias lists port to IW4 with their playback properties", "[porting][iw3][iw4][sound]")
    {
        SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "AliasIW3Source");
        auto* first = source.Sound("test/first.wav");
        auto* second = source.Sound("test/second.wav");
        auto* curve = source.Curve("test_curve",
                                   {
                                       {0.0f,  1.0f },
                                       {0.25f, 0.65f},
                                       {0.5f,  0.42f},
                                       {0.75f, 0.2f },
                                       {1.0f,  0.0f }
        });
        auto* radio = source.Map("radio", false, RADIO_ROUTING);
        auto* plain = source.Map("", true, DEFAULT_ROUTING);

        auto entry0 = source.Entry("test_multi", first, curve, radio, Iw3Flags("weapon", 0x1u | 0x4u | 0x8u));
        entry0.volMin = 0.2f;
        entry0.volMax = 0.8f;
        entry0.pitchMin = 0.5f;
        entry0.pitchMax = 2.0f;
        entry0.distMin = 100.0f;
        entry0.distMax = 2000.0f;
        entry0.probability = 0.5f;
        entry0.slavePercentage = 0.7f;
        entry0.lfePercentage = 0.1f;
        entry0.centerPercentage = 0.2f;
        entry0.startDelay = 250;
        entry0.subtitle = source.m_zone->Memory().Dup("TEST_SUBTITLE");
        entry0.secondaryAliasName = source.m_zone->Memory().Dup("test_other");
        auto entry1 = source.Entry("test_multi", second, curve, radio, Iw3Flags("weapon", 0x1u | 0x4u | 0x8u));
        entry1.probability = 2.0f;
        auto entry2 = source.Entry("test_multi", first, curve, plain, Iw3Flags("weapon", 0x1u | 0x4u | 0x8u));
        entry2.probability = 0.0f;
        entry2.pitchMin = 0.75f;
        entry2.pitchMax = 1.25f;
        source.List("test_multi", {entry0, entry1, entry2});

        auto other = source.Entry("test_other", second, curve, plain, Iw3Flags("local", 0x1u | 0x2u | 0x10u | 0x20u));
        source.List("test_other", {other});

        Destination destination(GameId::IW4, "AliasIW3ToIW4");
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSound>("test_multi");
            REQUIRE(ported);
            const auto& references = (*ported)->m_indirect_asset_references;
            CHECK(std::ranges::find(references, IndirectAssetReference(IW4::ASSET_TYPE_SOUND, "test_other")) != references.end());
            REQUIRE(porter.Port<IW3::AssetSound>("test_other"));
            porter.Complete();
        }
        source.m_zone.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* multi = loadedZone->m_pools.GetAsset<IW4::AssetSound>("test_multi");
        const auto* otherList = loadedZone->m_pools.GetAsset<IW4::AssetSound>("test_other");
        REQUIRE(multi);
        REQUIRE(otherList);
        REQUIRE(multi->Asset()->count == 3);
        REQUIRE(otherList->Asset()->count == 1);
        const auto* aliases = multi->Asset()->head;

        CHECK(std::string(aliases[0].soundFile->u.loadSnd->name) == "test/first.wav");
        CHECK(std::string(aliases[1].soundFile->u.loadSnd->name) == "test/second.wav");
        CHECK(aliases[2].soundFile->u.loadSnd == aliases[0].soundFile->u.loadSnd);
        CHECK(aliases[1].soundFile->u.loadSnd == otherList->Asset()->head[0].soundFile->u.loadSnd);
        CHECK(loadedZone->m_pools.GetAsset<IW4::AssetLoadedSound>("test/first.wav")->Asset() == aliases[0].soundFile->u.loadSnd);
        CHECK(aliases[0].probability == 0.5f);
        CHECK(aliases[1].probability == 2.0f);
        CHECK(aliases[2].probability == 0.0f);

        const auto& alias = aliases[0];
        CHECK(std::string(alias.aliasName) == "test_multi");
        CHECK(std::string(alias.subtitle) == "TEST_SUBTITLE");
        CHECK(std::string(alias.secondaryAliasName) == "test_other");
        CHECK(alias.chainAliasName == nullptr);
        CHECK(alias.mixerGroup == nullptr);
        CHECK(alias.sequence == 0);
        CHECK(alias.volMin == 0.2f);
        CHECK(alias.volMax == 0.8f);
        CHECK(alias.pitchMin == 0.5f);
        CHECK(alias.pitchMax == 2.0f);
        CHECK(alias.distMin == 100.0f);
        CHECK(alias.distMax == 2000.0f);
        CHECK(alias.velocityMin == 0.0f);
        CHECK(alias.flags == Iw4Flags("weapon", 0x1u | 0x4u | 0x8u));
        CHECK(alias.slavePercentage == 0.7f);
        CHECK(alias.lfePercentage == 0.1f);
        CHECK(alias.centerPercentage == 0.2f);
        CHECK(alias.startDelay == 250);
        CHECK(aliases[2].pitchMin == 0.75f);
        CHECK(aliases[2].pitchMax == 1.25f);

        const auto flags = porting::iw3_iw4::RecoverAliasFlagsIW4(alias.flags);
        REQUIRE(flags);
        CHECK(flags->m_channel == "weapon");
        CHECK(flags->m_audio == porting::iw3_iw4::AliasAudio::LOADED);
        CHECK(flags->m_looping);
        CHECK(flags->m_slave);
        CHECK(flags->m_full_dry_level);
        CHECK(!flags->m_master);
        CHECK(otherList->Asset()->head[0].flags == Iw4Flags("local", 0x1u | 0x2u | 0x10u | 0x20u));

        const auto* loadedCurve = loadedZone->m_pools.GetAsset<IW4::AssetSoundCurve>("test_curve");
        REQUIRE(loadedCurve);
        for (auto i = 0; i < 3; i++)
            CHECK(aliases[i].volumeFalloffCurve == loadedCurve->Asset());
        CHECK(otherList->Asset()->head[0].volumeFalloffCurve == loadedCurve->Asset());

        CHECK(aliases[0].speakerMap == aliases[1].speakerMap);
        CheckRouting(*aliases[0].speakerMap, "radio", false, RADIO_ROUTING);
        CheckRouting(*aliases[2].speakerMap, "", true, DEFAULT_ROUTING);
        const auto& surround = aliases[0].speakerMap->channelMaps[1].speakers[1];
        REQUIRE(surround.levelCount == 12u);
        CHECK(surround.levels[4].channel == 0u);
        CHECK(surround.levels[4].speaker == 2u);
        CHECK(surround.levels[4].gain == 0.5f);
        CHECK(surround.levels[5].channel == 1u);
        CHECK(surround.levels[5].speaker == 2u);
    }

    TEST_CASE("IW4 alias lists port to IW3 with their playback properties", "[porting][iw4][iw3][sound]")
    {
        SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "AliasIW4Source");
        auto* first = source.Sound("test/first.wav");
        auto* second = source.Sound("test/second.wav");
        auto* curve = source.Curve("test_curve",
                                   {
                                       {0.0f,  1.0f},
                                       {0.02f, 0.8f},
                                       {0.1f,  0.5f},
                                       {0.2f,  0.3f},
                                       {0.4f,  0.2f},
                                       {0.8f,  0.1f},
                                       {1.0f,  0.0f}
        });
        auto* radio = source.Map("radio", false, RADIO_ROUTING);

        auto entry0 = source.Entry("test_multi", first, curve, radio, Iw4Flags("weapon", 0x1u | 0x4u | 0x40u));
        entry0.distMin = 0.0f;
        entry0.distMax = 1500.0f;
        entry0.volMin = 0.3f;
        entry0.volMax = 0.6f;
        entry0.pitchMin = 0.9f;
        entry0.pitchMax = 1.1f;
        entry0.probability = 3.0f;
        entry0.masterPercentage = 0.4f;
        entry0.velocityMin = 0.0f;
        auto entry1 = source.Entry("test_multi", second, curve, radio, Iw4Flags("local2", 0x2u));
        entry1.velocityMin = 125.0f;
        entry1.probability = 0.25f;
        source.List("test_multi", {entry0, entry1});

        Destination destination(GameId::IW3, "AliasIW4ToIW3");
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
            REQUIRE(porter.Port<IW4::AssetSound>("test_multi"));
            porter.Complete();
        }
        source.m_zone.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* multi = loadedZone->m_pools.GetAsset<IW3::AssetSound>("test_multi");
        REQUIRE(multi);
        REQUIRE(multi->Asset()->count == 2);
        const auto* aliases = multi->Asset()->head;
        CHECK(std::string(aliases[0].soundFile->u.loadSnd->name) == "test/first.wav");
        CHECK(std::string(aliases[1].soundFile->u.loadSnd->name) == "test/second.wav");
        CHECK(aliases[0].flags == Iw3Flags("weapon", 0x1u | 0x4u));
        CHECK(aliases[1].flags == Iw3Flags("local2", 0x2u));
        CHECK(aliases[0].volMin == 0.3f);
        CHECK(aliases[0].volMax == 0.6f);
        CHECK(aliases[0].pitchMin == 0.9f);
        CHECK(aliases[0].pitchMax == 1.1f);
        CHECK(aliases[0].distMin == 0.0f);
        CHECK(aliases[0].distMax == 1500.0f);
        CHECK(aliases[0].probability == 3.0f);
        CHECK(aliases[1].probability == 0.25f);
        CHECK(aliases[0].slavePercentage == 0.4f);
        CHECK(aliases[0].sequence == 0);
        const auto* loadedCurve = loadedZone->m_pools.GetAsset<IW3::AssetSoundCurve>("test_curve");
        REQUIRE(loadedCurve);
        CHECK(aliases[0].volumeFalloffCurve == loadedCurve->Asset());
        CHECK(loadedCurve->Asset()->knotCount == 7);
        CheckRouting(*aliases[0].speakerMap, "radio", false, RADIO_ROUTING);
        CHECK(aliases[0].speakerMap == aliases[1].speakerMap);
    }

    TEST_CASE("Speaker maps keep their routing through both games", "[porting][iw3][iw4][sound]")
    {
        const RoutingGains custom{
            {0.7f, 0.3f},
            {0.1f, 0.4f, 0.0f, 0.0f, 0.4f, 0.1f},
            {0.9f, 0.1f, 0.2f, 0.8f},
            {0.9f, 0.0f, 0.0f, 0.1f, 0.05f, 0.05f, 0.35f, 0.0f, 0.1f, 0.0f, 0.0f, 0.9f},
        };

        SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "SpeakerIW3Source");
        auto* sound = source.Sound("test/sound.wav");
        auto* curve = source.Curve("test_curve",
                                   {
                                       {0.0f, 1.0f},
                                       {1.0f, 0.0f}
        });
        source.List("test_routed", {source.Entry("test_routed", sound, curve, source.Map("amb_custom", false, custom), Iw3Flags("ambient", 0x1u))});

        Destination iw4(GameId::IW4, "SpeakerIW4");
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), iw4.m_context);
            REQUIRE(porter.Port<IW3::AssetSound>("test_routed"));
            porter.Complete();
        }
        source.m_zone.reset();
        const auto iw4Zone = WriteAndLoad(iw4);
        const auto* iw4List = iw4Zone->m_pools.GetAsset<IW4::AssetSound>("test_routed");
        REQUIRE(iw4List);
        CheckRouting(*iw4List->Asset()->head[0].speakerMap, "amb_custom", false, custom);

        Destination iw3(GameId::IW3, "SpeakerIW3");
        {
            porting::AssetPorter porter(porting::SourceScope(*iw4Zone), iw3.m_context);
            REQUIRE(porter.Port<IW4::AssetSound>("test_routed"));
            porter.Complete();
        }
        const auto iw3Zone = WriteAndLoad(iw3);
        const auto* iw3List = iw3Zone->m_pools.GetAsset<IW3::AssetSound>("test_routed");
        REQUIRE(iw3List);
        const auto& map = *iw3List->Asset()->head[0].speakerMap;
        CheckRouting(map, "amb_custom", false, custom);
        CHECK(map.channelMaps[1][1].speakerCount == 6);
        CHECK(map.channelMaps[1][1].speakers[3].speaker == 3);
        CHECK(map.channelMaps[1][1].speakers[3].numLevels == 2);
        CHECK(map.channelMaps[0][0].speakers[2].numLevels == 0);
    }

    TEST_CASE("Malformed speaker maps are refused", "[porting][iw3][iw4][sound]")
    {
        const std::vector<std::tuple<std::function<void(IW3::SpeakerMap&)>, std::string>> iw3Cases{
            {[](IW3::SpeakerMap& map)
             {
                 map.channelMaps[0][1].speakerCount = 5;
             }, "its mono to 6-speaker routing lists 5 speakers instead of 6"                                        },
            {[](IW3::SpeakerMap& map)
             {
                 std::swap(map.channelMaps[1][0].speakers[0].speaker, map.channelMaps[1][0].speakers[1].speaker);
             }, "its stereo to 2-speaker routing names speaker 1 in position 0, while both engines route by position"},
            {[](IW3::SpeakerMap& map)
             {
                 map.channelMaps[1][1].speakers[2].numLevels = 1;
             }, "its stereo to 6-speaker routing gives speaker 2 1 levels instead of 2"                              },
            {[](IW3::SpeakerMap& map)
             {
                 map.channelMaps[0][0].speakers[1].levels[1] = 0.5f;
             }, "its mono to 2-speaker routing has an unused level for speaker 1"                                    },
            {[](IW3::SpeakerMap& map)
             {
                 map.channelMaps[0][0].speakers[4].numLevels = 1;
             }, "its mono to 2-speaker routing has data in its unused speaker entry 4"                               },
            {[](IW3::SpeakerMap& map)
             {
                 map.channelMaps[0][0].speakers[0].levels[0] = std::numeric_limits<float>::infinity();
             }, "its mono to 2-speaker routing has a gain of inf for speaker 0"                                      },
        };
        for (const auto& [modify, error] : iw3Cases)
        {
            CAPTURE(error);
            SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "SpeakerRefusedSource");
            auto* map = source.Map("bad", false, RADIO_ROUTING);
            modify(*map);
            source.List(
                "test_bad",
                {
                    source.Entry("test_bad", source.Sound("test/sound.wav"), source.Curve("c", {{0.0f, 1.0f}, {1.0f, 0.0f}}
                       ), map, Iw3Flags("local", 0u))
            });
            const auto message = PortError<IW3::snd_alias_list_t, IW3::AssetSound>(source, GameId::IW4, "test_bad");
            CAPTURE(message);
            CHECK(message.contains(R"(its speaker map "bad" can't be converted: )" + error));
        }

        const std::vector<std::tuple<std::function<void(IW4::SpeakerMap&)>, std::string>> iw4Cases{
            {[](IW4::SpeakerMap& map)
             {
                 map.channelMaps[0].speakers[0].levelCount = 3u;
             }, "its mono to 2-speaker routing has 3 levels instead of 2"                                                                             },
            {[](IW4::SpeakerMap& map)
             {
                 std::swap(map.channelMaps[1].speakers[0].levels[1], map.channelMaps[1].speakers[0].levels[2]);
             }, "its stereo to 2-speaker routing lists channel 0 to speaker 1 in place of channel 1 to speaker 0, while the engine routes by position"},
            {[](IW4::SpeakerMap& map)
             {
                 map.channelMaps[1].speakers[1].unknown_1[3] = 1u;
             }, "its stereo to 6-speaker routing has data in its padding"                                                                             },
            {[](IW4::SpeakerMap& map)
             {
                 map.channelMaps[0].speakers[1].levels = nullptr;
             }, "its mono to 6-speaker routing has 6 levels but no data"                                                                              },
        };
        for (const auto& [modify, error] : iw4Cases)
        {
            CAPTURE(error);
            SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "SpeakerRefusedSource");
            auto* map = source.Map("bad", false, RADIO_ROUTING);
            modify(*map);
            source.List(
                "test_bad",
                {
                    source.Entry("test_bad", source.Sound("test/sound.wav"), source.Curve("c", {{0.0f, 1.0f}, {1.0f, 0.0f}}
                       ), map, Iw4Flags("local", 0u))
            });
            const auto message = PortError<IW4::snd_alias_list_t, IW4::AssetSound>(source, GameId::IW3, "test_bad");
            CAPTURE(message);
            CHECK(message.contains(R"(its speaker map "bad" can't be converted: )" + error));
        }
    }

    TEST_CASE("Alias pitch converts only inside the interval both engines play alike", "[porting][iw3][iw4][sound]")
    {
        for (const auto& [minimum, maximum, accepted] : std::vector<std::tuple<float, float, bool>>{
                 {0.5f,     2.0f,     true },
                 {0.5f,     0.5f,     true },
                 {2.0f,     2.0f,     true },
                 {0.49999f, 1.0f,     false},
                 {1.0f,     2.00001f, false},
                 {0.1f,     0.3f,     false},
                 {2.5f,     30.0f,    false},
        })
        {
            CAPTURE(minimum, maximum);
            {
                SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "PitchIW3Source");
                auto entry = source.Entry("test_pitch",
                                          source.Sound("test/sound.wav"),
                                          source.Curve("c",
                                                       {
                                                           {0.0f, 1.0f},
                                                           {1.0f, 0.0f}
                }),
                                          source.Map("", true, DEFAULT_ROUTING),
                                          Iw3Flags("auto", 0u));
                entry.pitchMin = minimum;
                entry.pitchMax = maximum;
                source.List("test_pitch", {entry});
                if (accepted)
                {
                    Destination destination(GameId::IW4, "PitchIW3ToIW4");
                    porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
                    const auto ported = porter.Port<IW3::AssetSound>("test_pitch");
                    REQUIRE(ported);
                    const auto* list = static_cast<const IW4::snd_alias_list_t*>((*ported)->m_ptr);
                    CHECK(list->head[0].pitchMin == minimum);
                    CHECK(list->head[0].pitchMax == maximum);
                }
                else
                    CHECK(PortError<IW3::snd_alias_list_t, IW3::AssetSound>(source, GameId::IW4, "test_pitch")
                              .contains("leaves the 0.5 to 2 IW4 clamps its playback rate to"));
            }
            {
                SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "PitchIW4Source");
                auto entry = source.Entry("test_pitch",
                                          source.Sound("test/sound.wav"),
                                          source.Curve("c",
                                                       {
                                                           {0.0f, 1.0f},
                                                           {1.0f, 0.0f}
                }),
                                          source.Map("", true, DEFAULT_ROUTING),
                                          Iw4Flags("auto", 0u));
                entry.pitchMin = minimum;
                entry.pitchMax = maximum;
                source.List("test_pitch", {entry});
                if (accepted)
                {
                    Destination destination(GameId::IW3, "PitchIW4ToIW3");
                    porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
                    REQUIRE(porter.Port<IW4::AssetSound>("test_pitch"));
                }
                else
                    CHECK(PortError<IW4::snd_alias_list_t, IW4::AssetSound>(source, GameId::IW3, "test_pitch").contains("leaves the 0.5 to 2 IW4 clamps"));
            }
        }
    }

    struct LowPitchCase
    {
        float m_minimum;
        float m_maximum;
        bool m_capability;
        std::string m_entry_name;
        std::string m_list_field_name = "test_rattle";
    };

    std::expected<std::unique_ptr<Zone>, std::string> PortLowPitch(const LowPitchCase& pitch)
    {
        SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "LowPitchIW3Source");
        auto* curve = source.Curve("c",
                                   {
                                       {0.0f, 1.0f},
                                       {1.0f, 0.0f}
        });
        auto* map = source.Map("", true, DEFAULT_ROUTING);
        auto low = source.Entry(pitch.m_entry_name.c_str(), source.Sound("test/rattle.wav"), curve, map, Iw3Flags("auto", 0u));
        low.pitchMin = pitch.m_minimum;
        low.pitchMax = pitch.m_maximum;
        source.List("test_rattle", {low})->aliasName = source.m_zone->Memory().Dup(pitch.m_list_field_name.c_str());
        auto plain = source.Entry("test_plain", source.Sound("test/plain.wav"), curve, map, Iw3Flags("auto", 0u));
        plain.pitchMin = 0.8f;
        plain.pitchMax = 1.2f;
        source.List("test_plain", {plain});

        Destination destination(GameId::IW4, "LowPitchIW4");
        auto stock = porting::DestinationStock({});
        if (pitch.m_capability)
            stock = stock.WithCapabilities({porting::RuntimeCapability::IW4X_IW3_SOUND_PITCH});
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context, std::move(stock));
            for (const auto* name : {"test_rattle", "test_plain"})
            {
                const auto ported = porter.Port<IW3::AssetSound>(name);
                if (!ported)
                {
                    CHECK(!destination.m_zone->IsValid());
                    std::ostringstream stream;
                    CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
                    return std::unexpected(ported.error());
                }
            }
            porter.Complete();
        }
        source.m_zone.reset();
        return WriteAndLoad(destination);
    }

    std::optional<std::string> RecordText(const Zone& zone, const std::string& alias)
    {
        const auto* record = zone.m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::SoundCompatibilityRecordName(alias));
        if (!record)
            return std::nullopt;
        const auto& file = *record->Asset();
        return std::string(file.data.buffer, static_cast<std::size_t>(file.len));
    }

    TEST_CASE("With IW4x, an IW3 alias below IW4's pitch clamp keeps its pitch and gets a record that lowers the clamp for it alone",
              "[porting][iw3][iw4][sound][pitch]")
    {
        const auto loaded = PortLowPitch({0.2f, 0.6f, true, "test_rattle"});
        if (!loaded)
            FAIL(loaded.error());
        const auto* rattle = (*loaded)->m_pools.GetAsset<IW4::AssetSound>("test_rattle");
        REQUIRE(rattle);
        CHECK(rattle->Asset()->head[0].pitchMin == 0.2f);
        CHECK(rattle->Asset()->head[0].pitchMax == 0.6f);
        CHECK(std::string(rattle->Asset()->head[0].aliasName) == "test_rattle");

        const auto text = RecordText(**loaded, "test_rattle");
        REQUIRE(text);
        CHECK(*text == porting::iw3_iw4::WriteSoundCompatibility({.m_iw3_pitch = true}));
        CHECK(*text == "iw4x sound compatibility 1\nplayback iw3_pitch\n");
        const auto read = porting::iw3_iw4::ReadSoundCompatibility(*text);
        REQUIRE(read);
        CHECK(read->m_iw3_pitch);

        CHECK((*loaded)->m_pools.GetAsset<IW4::AssetSound>("test_plain"));
        CHECK(!RecordText(**loaded, "test_plain"));
    }

    TEST_CASE("An IW3 alias below IW4's pitch clamp whose entry matches the list's destination name in text only gets its record",
              "[porting][iw3][iw4][sound][pitch]")
    {
        const auto loaded = PortLowPitch({0.2f, 0.6f, true, "test_rattle", "test_rattle_field"});
        if (!loaded)
            FAIL(loaded.error());
        const auto* rattle = (*loaded)->m_pools.GetAsset<IW4::AssetSound>("test_rattle");
        REQUIRE(rattle);
        CHECK(std::string(rattle->Asset()->head[0].aliasName) == "test_rattle");
        CHECK(RecordText(**loaded, "test_rattle"));
    }

    TEST_CASE("An IW3 alias outside what IW4x can play keeps its refusal", "[porting][iw3][iw4][sound][pitch]")
    {
        SECTION("original IW4")
        {
            const auto refused = PortLowPitch({0.2f, 0.6f, false, "test_rattle"});
            REQUIRE(!refused);
            CHECK(refused.error().contains("its pitch range 0.2 to 0.6 leaves the 0.5 to 2 IW4 clamps its playback rate to"));
        }
        SECTION("above the ratio IW4x creates its voices with")
        {
            const auto refused = PortLowPitch({0.2f, 2.5f, true, "test_rattle"});
            REQUIRE(!refused);
            CHECK(refused.error().contains("leaves the 0.5 to 2 IW4 clamps"));
        }
        SECTION("below the lowest ratio XAudio2 plays")
        {
            const auto refused = PortLowPitch({0.0005f, 0.6f, true, "test_rattle"});
            REQUIRE(!refused);
            CHECK(refused.error().contains("the lowest frequency ratio XAudio2 plays"));
        }
        SECTION("an entry named apart from its list")
        {
            const auto refused = PortLowPitch({0.2f, 0.6f, true, "test_rattle_entry"});
            REQUIRE(!refused);
            CHECK(refused.error().contains(R"(its entry 0 is named "test_rattle_entry")"));
        }
    }

    std::vector<std::string> ResourcePaths(ISearchPath& searchPath)
    {
        std::vector<std::string> paths;
        searchPath.Find(SearchPathSearchOptions().IncludeSubdirectories(true),
                        [&paths](const std::string& path)
                        {
                            auto normalized = path;
                            std::ranges::replace(normalized, '\\', '/');
                            paths.emplace_back(normalized);
                        });
        std::ranges::sort(paths);
        return paths;
    }

    std::string StreamedPath(const char* directory, const char* name)
    {
        auto path = std::format("sound/{}/{}", directory, name);
        std::ranges::replace(path, '\\', '/');
        return path;
    }

    std::string ResourcePathFor(ISearchPath& searchPath, const std::string& path)
    {
        for (const auto& candidate : ResourcePaths(searchPath))
        {
            if (GeneratedResources::NormalizePath(candidate) == GeneratedResources::NormalizePath(path))
                return candidate;
        }
        return path;
    }

    struct StreamSpec
    {
        const char* m_description;
        const char* m_name;
        std::vector<std::uint8_t> m_bytes;
    };

    std::vector<StreamSpec> StreamSpecs()
    {
        return {
            {"mono 22,050 Hz WAVE",                    "rain.wav",  MakeWave(1u,    22050u, 300u,  false)},
            {"stereo 44,100 Hz WAVE with more chunks", "music.wav", MakeWave(2u,    44100u, 500u,  true) },
            {"stereo MPEG-1 layer III with ID3",       "amb.mp3",   MakeMpeg(true,  true,   true,  6u)   },
            {"mono MPEG-2 layer III",                  "voice.mp3", MakeMpeg(false, false,  false, 5u)   },
        };
    }

    template<typename List_t> struct StreamGame;

    template<> struct StreamGame<IW3::snd_alias_list_t>
    {
        static constexpr auto SOURCE = GameId::IW3;
        static constexpr auto DESTINATION = GameId::IW4;
        using SourceSound = IW3::AssetSound;
        using DestinationSound = IW4::AssetSound;
        using DestinationList = IW4::snd_alias_list_t;

        static int Flags(const std::string& channel, const unsigned low, const unsigned type)
        {
            return Iw3Flags(channel, low, type);
        }

        static int DestinationFlags(const std::string& channel, const unsigned low, const unsigned type)
        {
            return Iw4Flags(channel, low, type);
        }
    };

    template<> struct StreamGame<IW4::snd_alias_list_t>
    {
        static constexpr auto SOURCE = GameId::IW4;
        static constexpr auto DESTINATION = GameId::IW3;
        using SourceSound = IW4::AssetSound;
        using DestinationSound = IW3::AssetSound;
        using DestinationList = IW3::snd_alias_list_t;

        static int Flags(const std::string& channel, const unsigned low, const unsigned type)
        {
            return Iw4Flags(channel, low, type);
        }

        static int DestinationFlags(const std::string& channel, const unsigned low, const unsigned type)
        {
            return Iw3Flags(channel, low, type);
        }
    };

    template<typename List_t> void CheckStreamedListsPort()
    {
        using Game = StreamGame<List_t>;
        for (const auto& spec : StreamSpecs())
        {
            CAPTURE(spec.m_description);
            Destination destination(Game::DESTINATION, "StreamedDestination", true);
            {
                SourceBuilder<List_t> source(Game::SOURCE, "StreamedSource");
                auto resources = std::make_unique<MockSearchPath>();
                resources->AddFileData(std::format("sound/ambient/{}", spec.m_name), AsText(spec.m_bytes));
                auto* curve = source.Curve("c",
                                           {
                                               {0.0f, 1.0f},
                                               {0.5f, 0.3f},
                                               {1.0f, 0.0f}
                });
                auto* map = source.Map("", true, DEFAULT_ROUTING);

                auto loaded = source.Entry("test_mixed", source.Sound("test/loaded.wav"), curve, map, Game::Flags("ambient", 0x1u, 1u));
                auto streamedLoud = source.Entry("test_mixed", nullptr, curve, map, Game::Flags("ambient", 0x1u | 0x20u, 2u));
                source.Stream(streamedLoud, "ambient", spec.m_name);
                streamedLoud.volMin = 0.9f;
                streamedLoud.volMax = 1.0f;
                streamedLoud.probability = 3.0f;
                auto streamedQuiet = source.Entry("test_mixed", nullptr, curve, map, Game::Flags("ambient", 0x1u, 2u));
                source.Stream(streamedQuiet, "ambient", spec.m_name);
                streamedQuiet.volMin = 0.1f;
                streamedQuiet.volMax = 0.2f;
                streamedQuiet.pitchMin = 0.5f;
                streamedQuiet.pitchMax = 2.0f;
                streamedQuiet.distMin = 50.0f;
                streamedQuiet.distMax = 4000.0f;
                streamedQuiet.probability = 0.0f;
                source.List("test_mixed", {loaded, streamedLoud, streamedQuiet});

                auto other = source.Entry("test_other", nullptr, curve, map, Game::Flags("local", 0u, 2u));
                source.Stream(other, "ambient", spec.m_name);
                source.List("test_other", {other});

                porting::AssetPorter porter(porting::SourceScope(*source.m_zone, {}, resources.get()), destination.m_context);
                REQUIRE(porter.Port<typename Game::SourceSound>("test_mixed"));
                REQUIRE(porter.Port<typename Game::SourceSound>("test_other"));
                porter.Complete();
            }

            const auto loadedZone = WriteAndLoad(destination);
            const auto* mixed = loadedZone->m_pools.template GetAsset<typename Game::DestinationSound>("test_mixed");
            const auto* other = loadedZone->m_pools.template GetAsset<typename Game::DestinationSound>("test_other");
            REQUIRE(mixed);
            REQUIRE(other);
            REQUIRE(mixed->Asset()->count == 3);
            const auto* aliases = mixed->Asset()->head;
            CHECK(aliases[0].soundFile->type == 1);
            CHECK(std::string(aliases[0].soundFile->u.loadSnd->name) == "test/loaded.wav");
            for (const auto* alias : std::vector<const std::remove_cvref_t<decltype(aliases[0])>*>{
                     &aliases[1], &aliases[2], static_cast<const std::remove_cvref_t<decltype(aliases[0])>*>(&other->Asset()->head[0])})
            {
                CHECK(alias->soundFile->type == 2);
                CHECK(alias->soundFile->exists == 1);
                CHECK(std::string(alias->soundFile->u.streamSnd.dir) == "ambient");
                CHECK(std::string(alias->soundFile->u.streamSnd.name) == spec.m_name);
            }
            CHECK(aliases[0].flags == Game::DestinationFlags("ambient", 0x1u, 1u));
            CHECK(aliases[1].flags == Game::DestinationFlags("ambient", 0x1u | 0x20u, 2u));
            CHECK(aliases[2].flags == Game::DestinationFlags("ambient", 0x1u, 2u));
            CHECK(other->Asset()->head[0].flags == Game::DestinationFlags("local", 0u, 2u));
            CHECK(aliases[1].volMin == 0.9f);
            CHECK(aliases[1].probability == 3.0f);
            CHECK(aliases[2].volMin == 0.1f);
            CHECK(aliases[2].volMax == 0.2f);
            CHECK(aliases[2].pitchMin == 0.5f);
            CHECK(aliases[2].pitchMax == 2.0f);
            CHECK(aliases[2].distMin == 50.0f);
            CHECK(aliases[2].distMax == 4000.0f);
            CHECK(aliases[2].probability == 0.0f);
            CHECK(aliases[1].volumeFalloffCurve == aliases[2].volumeFalloffCurve);

            const auto iwd = LoadWrittenIwd(destination);
            const auto path = std::format("sound/ambient/{}", spec.m_name);
            CHECK(ResourcePaths(*iwd) == std::vector<std::string>{path});
            CHECK(ReadResource(*iwd, path) == spec.m_bytes);
        }
    }

    TEST_CASE("IW3 alias lists with streamed files port to IW4 with the files byte for byte", "[porting][iw3][iw4][sound][streamed]")
    {
        CheckStreamedListsPort<IW3::snd_alias_list_t>();
    }

    TEST_CASE("IW4 alias lists with streamed files port to IW3 with the files byte for byte", "[porting][iw4][iw3][sound][streamed]")
    {
        CheckStreamedListsPort<IW4::snd_alias_list_t>();
    }

    std::unique_ptr<SourceBuilder<IW3::snd_alias_list_t>> StreamedSource(const std::vector<std::pair<std::string, std::pair<std::string, std::string>>>& lists)
    {
        auto source = std::make_unique<SourceBuilder<IW3::snd_alias_list_t>>(GameId::IW3, "StreamedSource");
        auto* curve = source->Curve("c",
                                    {
                                        {0.0f, 1.0f},
                                        {1.0f, 0.0f}
        });
        auto* map = source->Map("", true, DEFAULT_ROUTING);
        for (const auto& [list, file] : lists)
        {
            auto entry = source->Entry(list, nullptr, curve, map, Iw3Flags("ambient", 0u, 2u));
            source->Stream(entry, file.first.c_str(), file.second.c_str());
            source->List(list, {entry});
        }
        return source;
    }

    TEST_CASE("Streamed files resolve through the source search order", "[porting][iw3][iw4][sound][streamed]")
    {
        const auto english = MakeWave(1u, 22050u, 100u, false);
        const auto common = MakeWave(1u, 22050u, 200u, false);
        const auto voice = MakeWave(2u, 44100u, 50u, false);

        Destination destination(GameId::IW4, "StreamedOrder", true);
        {
            auto source = StreamedSource({
                {"test_rain",  {"ambient", "rain.wav"}           },
                {"test_voice", {"voiceovers/us/mp", "line_1.wav"}},
            });
            auto localized = std::make_unique<MockSearchPath>();
            localized->AddFileData("sound/ambient/rain.wav", AsText(english));
            localized->AddFileData("sound/voiceovers/us/mp/line_1.wav", AsText(voice));
            auto main = std::make_unique<MockSearchPath>();
            main->AddFileData("sound/ambient/rain.wav", AsText(common));
            auto resources = std::make_unique<SearchPaths>();
            resources->IncludeSearchPath(localized.get());
            resources->IncludeSearchPath(main.get());

            porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetSound>("test_rain"));
            REQUIRE(porter.Port<IW3::AssetSound>("test_voice"));
            porter.Complete();
        }

        WriteAndLoad(destination);
        const auto iwd = LoadWrittenIwd(destination);
        CHECK(ReadResource(*iwd, "sound/ambient/rain.wav") == english);
        CHECK(ReadResource(*iwd, "sound/voiceovers/us/mp/line_1.wav") == voice);
    }

    TEST_CASE("Streamed files at equivalent paths are one resource and must agree", "[porting][iw3][iw4][sound][streamed]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        {
            Destination destination(GameId::IW4, "StreamedSame", true);
            {
                auto source = StreamedSource({
                    {"test_a", {"Ambient", "Rain.wav"}},
                    {"test_b", {"ambient", "rain.wav"}},
                    {"test_c", {"AMBIENT", "rain.WAV"}},
                });
                auto resources = std::make_unique<MockSearchPath>();
                resources->AddFileData("sound/ambient/RAIN.wav", AsText(rain));
                porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context);
                REQUIRE(porter.Port<IW3::AssetSound>("test_a"));
                REQUIRE(porter.Port<IW3::AssetSound>("test_b"));
                REQUIRE(porter.Port<IW3::AssetSound>("test_c"));
                porter.Complete();
            }
            const auto loadedZone = WriteAndLoad(destination);
            CHECK(std::string(loadedZone->m_pools.GetAsset<IW4::AssetSound>("test_c")->Asset()->head[0].soundFile->u.streamSnd.dir) == "AMBIENT");
            const auto iwd = LoadWrittenIwd(destination);
            CHECK(ResourcePaths(*iwd) == std::vector<std::string>{"sound/Ambient/Rain.wav"});
            CHECK(ReadResource(*iwd, "sound/Ambient/Rain.wav") == rain);
        }
        {
            Destination destination(GameId::IW4, "StreamedConflict", true);
            REQUIRE(!destination.m_context.GetZoneAssetCreationState<GeneratedResources>().Add("sound/AMBIENT/rain.wav", MakeWave(1u, 22050u, 101u, false)));
            auto source = StreamedSource({
                {"test_a", {"ambient", "rain.wav"}}
            });
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("sound/ambient/rain.wav", AsText(rain));
            porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSound>("test_a");
            REQUIRE(ported);
            const auto relocated = porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "rain.wav", rain);
            const auto& streamed = static_cast<IW4::snd_alias_list_t*>((*ported)->m_ptr)->head[0].soundFile->u.streamSnd;
            CHECK(std::string(streamed.dir) == relocated.m_directory);
            CHECK(std::string(streamed.name) == relocated.m_name);
            const auto& generated = destination.m_context.GetZoneAssetCreationState<GeneratedResources>();
            CHECK(*generated.Get("sound/ambient/rain.wav") == MakeWave(1u, 22050u, 101u, false));
            CHECK(*generated.Get(std::format("sound/{}/{}", relocated.m_directory, relocated.m_name)) == rain);
            CHECK(destination.m_zone->IsValid());
        }
    }

    TEST_CASE("Streamed files that can't be supplied or streamed are refused", "[porting][iw3][iw4][sound][streamed]")
    {
        auto adpcm = MakeWave(1u, 22050u, 100u, false);
        adpcm[20] = 2u;
        auto eightBit = MakeWave(1u, 22050u, 100u, false);
        eightBit[34] = 8u;
        auto surround = MakeWave(6u, 48000u, 10u, false);
        auto truncated = MakeWave(1u, 22050u, 100u, false);
        truncated.resize(60u);
        auto brokenMpeg = MakeMpeg(true, true, true, 3u);
        brokenMpeg[15 + 417] = 0u;

        const std::vector<std::tuple<std::string, std::string, std::optional<std::vector<std::uint8_t>>, std::string>> cases{
            {"ambient",
             "missing.wav",              std::nullopt,
             R"(its streamed file can't be read: "sound/ambient/missing.wav" is not among the resources of the source scope)"                                                        },
            {"ambient",
             "junk.wav",                 std::vector<std::uint8_t>{'j', 'u', 'n', 'k'},
             R"(its streamed file "sound/ambient/junk.wav" can't be streamed by both engines: it is neither a WAVE file nor MPEG audio)"                                             },
            {"ambient",    "adpcm.wav",  adpcm,                                         "its WAVE format tag is 2, while both engines are only established to stream PCM (1)"        },
            {"ambient",    "eight.wav",  eightBit,                                      "it has 8 bits per sample, while IW4 streams only 16-bit PCM"                                },
            {"ambient",    "six.wav",    surround,                                      "it has 6 channels, while speaker maps route only mono and stereo"                           },
            {"ambient",    "cut.wav",    truncated,                                     "doesn't fit its 60 bytes"                                                                   },
            {"ambient",    "broken.mp3", brokenMpeg,                                    "its first MPEG frame at 15 isn't followed by a matching frame"                              },
            {"../ambient", "rain.wav",   std::nullopt,                                  R"(its streamed directory "../ambient" leaves the sound directory or has an empty component)"},
            {"ambient",    "a/rain.wav", std::nullopt,                                  R"(its streamed file name "a/rain.wav" contains a separator)"                                },
            {"c:",         "rain.wav",   std::nullopt,                                  R"(its streamed directory "c:" contains a character no game path may hold)"                  },
            {"ambient",    "",           std::nullopt,                                  "its streamed file name is empty"                                                            },
        };
        for (const auto& [directory, name, bytes, error] : cases)
        {
            CAPTURE(directory, name);
            auto source = StreamedSource({
                {"test_bad", {directory, name}}
            });
            auto resources = std::make_unique<MockSearchPath>();
            if (bytes)
                resources->AddFileData(std::format("sound/{}/{}", directory, name), AsText(*bytes));
            Destination destination(GameId::IW4, "StreamedRefused", true);
            porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSound>("test_bad");
            REQUIRE(!ported);
            CAPTURE(ported.error());
            CHECK(ported.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
            CHECK(destination.m_zone->InvalidationReason() == ported.error());
        }

        auto source = StreamedSource({
            {"test_absent", {"ambient", "rain.wav"}}
        });
        source->m_zone->m_pools.GetAsset<IW3::AssetSound>("test_absent")->Asset()->head[0].soundFile->exists = 0;
        Destination destination(GameId::IW4, "StreamedAbsent", true);
        porting::AssetPorter porter(porting::SourceScope(*source->m_zone), destination.m_context);
        const auto ported = porter.Port<IW3::AssetSound>("test_absent");
        REQUIRE(!ported);
        CHECK(ported.error().contains("its streamed file is marked as missing (0)"));
    }

    TEST_CASE("Streamed files that would replace different destination resources move to a path named by their contents",
              "[porting][iw3][iw4][sound][streamed]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        const auto other = MakeWave(1u, 22050u, 120u, false);

        for (const auto& stockBytes : {rain, other})
        {
            const auto same = stockBytes == rain;
            CAPTURE(same);
            auto source = StreamedSource({
                {"test_rain", {"ambient", "rain.wav"}}
            });
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("sound/ambient/rain.wav", AsText(rain));
            MockSearchPath stockResources;
            stockResources.AddFileData("sound/Ambient/RAIN.wav", AsText(stockBytes));
            const porting::DestinationStock stock({}, &stockResources);

            Destination destination(GameId::IW4, "StreamedStock", true);
            porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context, stock);
            const auto ported = porter.Port<IW3::AssetSound>("test_rain");
            REQUIRE(ported);
            const auto& streamed = static_cast<IW4::snd_alias_list_t*>((*ported)->m_ptr)->head[0].soundFile->u.streamSnd;
            const auto relocated = porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "rain.wav", rain);
            const auto& generated = destination.m_context.GetZoneAssetCreationState<GeneratedResources>();
            if (same)
            {
                CHECK(std::string(streamed.dir) == "ambient");
                CHECK(generated.GetPaths() == std::vector<std::string>{"sound/ambient/rain.wav"});
            }
            else
            {
                CHECK(std::string(streamed.dir) == relocated.m_directory);
                CHECK(std::string(streamed.name) == relocated.m_name);
                CHECK(generated.GetPaths() == std::vector<std::string>{std::format("sound/{}/{}", relocated.m_directory, relocated.m_name)});
            }
        }

        Destination destination(GameId::IW4, "StreamedOutput", true);
        destination.m_search_path.AddFileData("sound/ambient/RAIN.wav", AsText(other));
        {
            auto source = StreamedSource({
                {"test_rain", {"ambient", "rain.wav"}}
            });
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("sound/ambient/rain.wav", AsText(rain));
            porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetSound>("test_rain"));
            porter.Complete();
        }
        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->InvalidationReason().contains(R"(would replace the file "sound/ambient/RAIN.wav")"));
        CHECK(destination.m_out.GetMockedFile("StreamedOutput.iwd") == nullptr);
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("Secondary aliases leading to streamed files port with them, cycles included", "[porting][iw3][iw4][sound][streamed]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        const auto music = MakeMpeg(true, true, true, 4u);

        Destination destination(GameId::IW4, "StreamedCycle", true);
        {
            SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "StreamedCycleSource");
            auto* curve = source.Curve("c",
                                       {
                                           {0.0f, 1.0f},
                                           {1.0f, 0.0f}
            });
            auto* map = source.Map("", true, DEFAULT_ROUTING);
            auto first = source.Entry("test_first", source.Sound("test/loaded.wav"), curve, map, Iw3Flags("auto", 0u));
            first.secondaryAliasName = source.m_zone->Memory().Dup("test_second");
            auto second = source.Entry("test_second", nullptr, curve, map, Iw3Flags("ambient", 0u, 2u));
            source.Stream(second, "ambient", "rain.wav");
            second.secondaryAliasName = source.m_zone->Memory().Dup("test_third");
            auto third = source.Entry("test_third", nullptr, curve, map, Iw3Flags("music", 0u, 2u));
            source.Stream(third, "music", "theme.mp3");
            third.secondaryAliasName = source.m_zone->Memory().Dup("test_first");
            source.List("test_first", {first});
            source.List("test_second", {second});
            source.List("test_third", {third});

            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("sound/ambient/rain.wav", AsText(rain));
            resources->AddFileData("sound/music/theme.mp3", AsText(music));
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone, {}, resources.get()), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetSound>("test_first"));
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        for (const auto* name : {"test_first", "test_second", "test_third"})
            CHECK(loadedZone->m_pools.GetAsset<IW4::AssetSound>(name));
        CHECK(std::string(loadedZone->m_pools.GetAsset<IW4::AssetSound>("test_third")->Asset()->head[0].secondaryAliasName) == "test_first");
        const auto iwd = LoadWrittenIwd(destination);
        CHECK(ResourcePaths(*iwd) == std::vector<std::string>{"sound/ambient/rain.wav", "sound/music/theme.mp3"});
        CHECK(ReadResource(*iwd, "sound/music/theme.mp3") == music);
    }

    TEST_CASE("A failing member of a secondary alias cycle invalidates the whole destination", "[porting][iw3][iw4][sound][streamed]")
    {
        SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "FailingCycleSource");
        auto* curve = source.Curve("c",
                                   {
                                       {0.0f, 1.0f},
                                       {1.0f, 0.0f}
        });
        auto* map = source.Map("", true, DEFAULT_ROUTING);
        auto first = source.Entry("test_first", source.Sound("test/loaded.wav"), curve, map, Iw3Flags("auto", 0u));
        first.secondaryAliasName = source.m_zone->Memory().Dup("test_second");
        auto firstBad = source.Entry("test_first", nullptr, curve, map, Iw3Flags("ambient", 0u, 2u));
        source.Stream(firstBad, "ambient", "missing.wav");
        auto second = source.Entry("test_second", nullptr, curve, map, Iw3Flags("ambient", 0u, 2u));
        source.Stream(second, "ambient", "rain.wav");
        second.secondaryAliasName = source.m_zone->Memory().Dup("test_first");
        source.List("test_first", {first, firstBad});
        source.List("test_second", {second});

        auto resources = std::make_unique<MockSearchPath>();
        resources->AddFileData("sound/ambient/rain.wav", AsText(MakeWave(1u, 22050u, 100u, false)));
        Destination destination(GameId::IW4, "FailingCycle", true);
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone, {}, resources.get()), destination.m_context);
            const auto ported = porter.Port<IW3::AssetSound>("test_first");
            REQUIRE(!ported);
            CHECK(ported.error().contains(R"(its entry 1 ("ambient/missing.wav"))"));
            CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetSound>("test_second"));
            CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetSound>("test_first") == nullptr);
            CHECK(destination.m_zone->InvalidationReason() == ported.error());

            const auto again = porter.Port<IW3::AssetSound>("test_second");
            CHECK(!again);
            CHECK(destination.m_zone->InvalidationReason() == ported.error());
            porter.Complete();
        }

        destination.m_creators.FinalizeZone(destination.m_context);
        CHECK(destination.m_out.GetMockedFile("FailingCycle.iwd") == nullptr);
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("Streamed sounds and external images share one destination iwd without water images", "[porting][iw3][iw4][sound][streamed][image]")
    {
        const auto rain = MakeWave(1u, 22050u, 100u, false);
        const auto spec = image_test::ExternalSpec(image_test::MAP_2D, oat::D3DFMT_DXT1, 16, 16, 1, true);
        const auto iwi = image_test::MakeIwi(spec, 6);

        Destination destination(GameId::IW4, "StreamedWithImages", true);
        {
            auto source = StreamedSource({
                {"test_rain", {"ambient", "rain.wav"}}
            });
            image_test::AddIW3Image(*source->m_zone, "picture", spec);
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("sound/ambient/rain.wav", AsText(rain));
            resources->AddFileData("images/picture.iwi", AsText(iwi));
            porting::AssetPorter porter(porting::SourceScope(*source->m_zone, {}, resources.get()), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetSound>("test_rain"));
            REQUIRE(porter.Port<IW3::AssetImage>("picture"));
            porter.Complete();
        }
        {
            AssetRegistration<IW4::AssetImage> water("water_generated");
            auto* image = destination.m_zone->Memory().Alloc<IW4::GfxImage>();
            image->name = destination.m_zone->Memory().Dup("water_generated");
            image->category = IW4::IMG_CATEGORY_WATER;
            water.SetAsset(image);
            REQUIRE(destination.m_context.AddAsset(std::move(water)));
        }

        WriteAndLoad(destination);
        const auto iwd = LoadWrittenIwd(destination);
        CHECK(ResourcePaths(*iwd) == std::vector<std::string>{"images/picture.iwi", "sound/ambient/rain.wav"});
        CHECK(ReadResource(*iwd, "sound/ambient/rain.wav") == rain);
    }

    TEST_CASE("Unsupported IW3 alias properties are refused", "[porting][iw3][iw4][sound]")
    {
        const std::vector<std::tuple<std::function<void(IW3::snd_alias_t&, MemoryManager&)>, std::string>> cases{
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags |= 0x4000;
             }, "have bits 0x4000 that IW3 doesn't define"                                                                          },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = (alias.flags & 0xFF) | (40 << 8);
             }, "its channel 40 is not one of the 33 channels IW3 defines"                                                          },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.sequence = 3;
             }, "its sequence 3 is playback state"                                                                                  },
            {[](IW3::snd_alias_t& alias, MemoryManager& memory)
             {
                 alias.chainAliasName = memory.Dup("test_chain");
             }, R"(it chains to "test_chain")"                                                                                      },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.envelopPercentage = 0.5f;
             }, "its envelope 0, 0, 0.5 is set"                                                                                     },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.volumeFalloffCurve = nullptr;
             }, "it has no volume falloff curve"                                                                                    },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.speakerMap = nullptr;
             }, "it has no speaker map"                                                                                             },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.soundFile->exists = 0;
             }, "its loaded sound is marked as missing (0)"                                                                         },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.soundFile->u.loadSnd = nullptr;
             }, "its loaded sound is missing"                                                                                       },
            {[](IW3::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = (alias.flags & ~0xC0) | (2 << 6);
             }, "its sound file is loaded while its flags say streamed"                                                             },
            {[](IW3::snd_alias_t& alias, MemoryManager& memory)
             {
                 alias.secondaryAliasName = memory.Dup("test_absent");
             }, R"(its secondary alias "test_absent" can't be ported: no zone of the source scope contains IW3 sound "test_absent")"},
        };
        for (const auto& [modify, error] : cases)
        {
            CAPTURE(error);
            SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "AliasRefusedSource");
            auto entry = source.Entry("test_bad",
                                      source.Sound("test/sound.wav"),
                                      source.Curve("c",
                                                   {
                                                       {0.0f, 1.0f},
                                                       {1.0f, 0.0f}
            }),
                                      source.Map("", true, DEFAULT_ROUTING),
                                      Iw3Flags("auto", 0u));
            modify(entry, source.m_zone->Memory());
            source.List("test_bad", {entry});
            const auto message = PortError<IW3::snd_alias_list_t, IW3::AssetSound>(source, GameId::IW4, "test_bad");
            CAPTURE(message);
            CHECK(message.contains(error));
        }
    }

    TEST_CASE("Unsupported IW4 alias properties are refused", "[porting][iw4][iw3][sound]")
    {
        const std::vector<std::tuple<std::function<void(IW4::snd_alias_t&, MemoryManager&)>, std::string>> cases{
            {[](IW4::snd_alias_t& alias, MemoryManager& memory)
             {
                 alias.mixerGroup = memory.Dup("weapons");
             }, R"(its mixer group "weapons" has no IW3 counterpart)"                                 },
            {[](IW4::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = Iw4Flags("local3", 0u);
             }, R"(its channel "local3" has no IW3 counterpart)"                                      },
            {[](IW4::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = Iw4Flags("weapon", 0u);
                 alias.velocityMin = 50.0f;
             }, "it starts only while the listener moves at 50 units per second or faster"            },
            {[](IW4::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = Iw4Flags("weapon", 0x40u);
                 alias.distMin = 10.0f;
             }, "it doesn't start within its minimum distance 10"                                     },
            {[](IW4::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = Iw4Flags("local", 0x40u);
                 alias.distMin = 0.0f;
             }, R"(it doesn't start beyond its maximum distance on the unspatialized channel "local")"},
            {[](IW4::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags |= 0x8000;
             }, "have bits 0x8000 that IW4 doesn't define"                                            },
            {[](IW4::snd_alias_t& alias, MemoryManager&)
             {
                 alias.flags = Iw4Flags("auto", 0u, 3u);
                 alias.soundFile->type = IW4::SAT_VOICED;
             }, "its audio type 3 is not established"                                                 },
        };
        for (const auto& [modify, error] : cases)
        {
            CAPTURE(error);
            SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "AliasRefusedSource");
            auto entry = source.Entry("test_bad",
                                      source.Sound("test/sound.wav"),
                                      source.Curve("c",
                                                   {
                                                       {0.0f, 1.0f},
                                                       {1.0f, 0.0f}
            }),
                                      source.Map("", true, DEFAULT_ROUTING),
                                      Iw4Flags("auto", 0u));
            modify(entry, source.m_zone->Memory());
            source.List("test_bad", {entry});
            const auto message = PortError<IW4::snd_alias_list_t, IW4::AssetSound>(source, GameId::IW3, "test_bad");
            CAPTURE(message);
            CHECK(message.contains(error));
        }

        SourceBuilder<IW4::snd_alias_list_t> source(GameId::IW4, "AliasVelocitySource");
        auto entry = source.Entry("test_velocity",
                                  source.Sound("test/sound.wav"),
                                  source.Curve("c",
                                               {
                                                   {0.0f, 1.0f},
                                                   {1.0f, 0.0f}
        }),
                                  source.Map("", true, DEFAULT_ROUTING),
                                  Iw4Flags("local", 0u));
        entry.velocityMin = 50.0f;
        source.List("test_velocity", {entry});
        Destination destination(GameId::IW3, "AliasVelocity");
        porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
        CHECK(porter.Port<IW4::AssetSound>("test_velocity"));
    }

    TEST_CASE("Secondary aliases referring back to each other port together", "[porting][iw3][iw4][sound]")
    {
        SourceBuilder<IW3::snd_alias_list_t> source(GameId::IW3, "CycleSource");
        auto* sound = source.Sound("test/sound.wav");
        auto* curve = source.Curve("c",
                                   {
                                       {0.0f, 1.0f},
                                       {1.0f, 0.0f}
        });
        auto* map = source.Map("", true, DEFAULT_ROUTING);
        auto first = source.Entry("test_first", sound, curve, map, Iw3Flags("auto", 0u));
        first.secondaryAliasName = source.m_zone->Memory().Dup("test_second");
        auto second = source.Entry("test_second", sound, curve, map, Iw3Flags("auto", 0u));
        second.secondaryAliasName = source.m_zone->Memory().Dup("test_first");
        source.List("test_first", {first});
        source.List("test_second", {second});

        Destination destination(GameId::IW4, "Cycle");
        {
            porting::AssetPorter porter(porting::SourceScope(*source.m_zone), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetSound>("test_first"));
            REQUIRE(porter.Port<IW3::AssetSound>("test_second"));
            porter.Complete();
        }
        source.m_zone.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loadedFirst = loadedZone->m_pools.GetAsset<IW4::AssetSound>("test_first");
        const auto* loadedSecond = loadedZone->m_pools.GetAsset<IW4::AssetSound>("test_second");
        REQUIRE(loadedFirst);
        REQUIRE(loadedSecond);
        CHECK(std::string(loadedFirst->Asset()->head[0].secondaryAliasName) == "test_second");
        CHECK(std::string(loadedSecond->Asset()->head[0].secondaryAliasName) == "test_first");
        CHECK(loadedFirst->Asset()->head[0].soundFile->u.loadSnd == loadedSecond->Asset()->head[0].soundFile->u.loadSnd);
    }

    struct StockAlias
    {
        const char* m_iw3_zone;
        const char* m_iw4_zone;
        const char* m_name;
        bool m_compare;
    };

    const std::vector<StockAlias> STOCK_ALIASES{
        {"common",              "common",              "collision_default",      true },
        {"common",              "common",              "stop_voice",             true },
        {"localized_common_mp", "localized_common_mp", "bodyfall_asphalt_large", false},
    };

    std::vector<std::unique_ptr<Zone>> FamilyZones(const char* variable, const std::string& zoneName)
    {
        const auto multiplayer = zoneName.ends_with("_mp") || zoneName.starts_with("mp_");
        std::vector<std::unique_ptr<Zone>> zones;
        for (const auto* name : multiplayer ? std::vector<const char*>{"localized_code_post_gfx_mp", "localized_common_mp", "code_post_gfx_mp", "common_mp"}
                                            : std::vector<const char*>{"localized_code_post_gfx", "localized_common", "code_post_gfx", "common"})
        {
            if (zoneName != name && std::filesystem::exists(std::filesystem::path(std::getenv(variable)) / "zone" / "english" / std::format("{}.ff", name)))
                zones.emplace_back(stock_material_test::LoadZone(variable, name));
        }
        return zones;
    }

    std::vector<const Zone*> Pointers(const std::vector<std::unique_ptr<Zone>>& zones)
    {
        std::vector<const Zone*> result;
        for (const auto& zone : zones)
            result.emplace_back(zone.get());
        return result;
    }

    template<typename Alias_t> std::string FileOf(const Alias_t& alias)
    {
        REQUIRE(alias.soundFile);
        REQUIRE(alias.soundFile->type == 1);
        std::string name = alias.soundFile->u.loadSnd->name;
        if (name.starts_with(','))
            name.erase(0, 1);
        return name;
    }

    template<typename Converted_t, typename Stock_t> void CheckSamePlayback(const Converted_t& converted, const Stock_t& stock)
    {
        CHECK(FileOf(converted) == FileOf(stock));
        CHECK(converted.volMin == stock.volMin);
        CHECK(converted.volMax == stock.volMax);
        CHECK(converted.pitchMin == stock.pitchMin);
        CHECK(converted.pitchMax == stock.pitchMax);
        CHECK(converted.distMin == stock.distMin);
        CHECK(converted.distMax == stock.distMax);
        CHECK(converted.flags == stock.flags);
        CHECK(converted.slavePercentage == stock.slavePercentage);
        CHECK(converted.probability == stock.probability);
        CHECK(converted.lfePercentage == stock.lfePercentage);
        CHECK(converted.centerPercentage == stock.centerPercentage);
        CHECK(converted.startDelay == stock.startDelay);
        CHECK(converted.sequence == stock.sequence);
        CHECK((converted.secondaryAliasName == nullptr) == (stock.secondaryAliasName == nullptr));
        const auto convertedCurve = CurveOf(*converted.volumeFalloffCurve);
        const auto stockCurve = CurveOf(*stock.volumeFalloffCurve);
        REQUIRE(convertedCurve.m_knots.size() == stockCurve.m_knots.size());
        for (auto i = 0uz; i < stockCurve.m_knots.size(); i++)
        {
            CHECK(convertedCurve.m_knots[i].m_distance == stockCurve.m_knots[i].m_distance);
            CHECK(convertedCurve.m_knots[i].m_value == stockCurve.m_knots[i].m_value);
        }
        const auto convertedMap = porting::iw3_iw4::RecoverSpeakerMap(*converted.speakerMap);
        const auto stockMap = porting::iw3_iw4::RecoverSpeakerMap(*stock.speakerMap);
        REQUIRE(convertedMap);
        REQUIRE(stockMap);
        CHECK(convertedMap->m_name == stockMap->m_name);
        CHECK(convertedMap->m_is_default == stockMap->m_is_default);
        for (auto input = 0uz; input < 2u; input++)
        {
            for (auto output = 0uz; output < 2u; output++)
                CHECK(convertedMap->m_routings[input][output].m_gains == stockMap->m_routings[input][output].m_gains);
        }
    }

    TEST_CASE("Stock IW3 alias lists port to IW4", "[porting][iw3][iw4][sound][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& stock : STOCK_ALIASES)
        {
            CAPTURE(stock.m_name);
            auto source = stock_material_test::LoadZone("OAT_IW3_PATH", stock.m_iw3_zone);
            auto family = FamilyZones("OAT_IW3_PATH", stock.m_iw3_zone);
            const auto* sourceList = source->m_pools.GetAsset<IW3::AssetSound>(stock.m_name);
            REQUIRE(sourceList);
            std::vector<std::string> files;
            for (auto i = 0; i < sourceList->Asset()->count; i++)
                files.emplace_back(FileOf(sourceList->Asset()->head[i]));

            Destination destination(GameId::IW4, "StockAliasIW3ToIW4");
            {
                porting::AssetPorter porter(porting::SourceScope(*source, Pointers(family)), destination.m_context);
                const auto ported = porter.Port<IW3::AssetSound>(stock.m_name);
                REQUIRE(ported);
                porter.Complete();
            }
            source.reset();
            family.clear();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetSound>(stock.m_name);
            REQUIRE(loaded);
            REQUIRE(loaded->Asset()->count == static_cast<int>(files.size()));
            for (auto i = 0uz; i < files.size(); i++)
            {
                const auto& alias = loaded->Asset()->head[i];
                CHECK(FileOf(alias) == files[i]);
                CHECK(loadedZone->m_pools.GetAsset<IW4::AssetLoadedSound>(files[i])->Asset() == alias.soundFile->u.loadSnd);
                REQUIRE(alias.volumeFalloffCurve);
                CHECK(loadedZone->m_pools.GetAsset<IW4::AssetSoundCurve>(alias.volumeFalloffCurve->filename)->Asset() == alias.volumeFalloffCurve);
            }

            if (stock.m_compare)
            {
                const auto stockZone = stock_material_test::LoadZone("OAT_IW4_PATH", stock.m_iw4_zone);
                const auto* expected = stockZone->m_pools.GetAsset<IW4::AssetSound>(stock.m_name);
                REQUIRE(expected);
                REQUIRE(expected->Asset()->count == loaded->Asset()->count);
                auto stockFamily = FamilyZones("OAT_IW4_PATH", stock.m_iw4_zone);
                for (auto i = 0; i < expected->Asset()->count; i++)
                {
                    auto stockAlias = expected->Asset()->head[i];
                    if (stockAlias.volumeFalloffCurve && stockAlias.volumeFalloffCurve->knotCount == 0)
                    {
                        std::string curveName = stockAlias.volumeFalloffCurve->filename;
                        if (curveName.starts_with(','))
                            curveName.erase(0, 1);
                        for (const auto& zone : stockFamily)
                        {
                            if (const auto* curve = zone->m_pools.GetAsset<IW4::AssetSoundCurve>(curveName); curve && !curve->IsReference())
                                stockAlias.volumeFalloffCurve = const_cast<std::remove_pointer_t<decltype(stockAlias.volumeFalloffCurve)>*>(curve->Asset());
                        }
                    }
                    CheckSamePlayback(loaded->Asset()->head[i], stockAlias);
                }
            }
        }
    }

    TEST_CASE("Stock IW4 alias lists port to IW3", "[porting][iw4][iw3][sound][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& stock : STOCK_ALIASES)
        {
            CAPTURE(stock.m_name);
            auto source = stock_material_test::LoadZone("OAT_IW4_PATH", stock.m_iw4_zone);
            auto family = FamilyZones("OAT_IW4_PATH", stock.m_iw4_zone);
            const auto* sourceList = source->m_pools.GetAsset<IW4::AssetSound>(stock.m_name);
            REQUIRE(sourceList);
            std::vector<std::string> files;
            for (auto i = 0; i < sourceList->Asset()->count; i++)
                files.emplace_back(FileOf(sourceList->Asset()->head[i]));

            Destination destination(GameId::IW3, "StockAliasIW4ToIW3");
            {
                porting::AssetPorter porter(porting::SourceScope(*source, Pointers(family)), destination.m_context);
                const auto ported = porter.Port<IW4::AssetSound>(stock.m_name);
                REQUIRE(ported);
                porter.Complete();
            }
            source.reset();
            family.clear();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetSound>(stock.m_name);
            REQUIRE(loaded);
            REQUIRE(loaded->Asset()->count == static_cast<int>(files.size()));
            for (auto i = 0uz; i < files.size(); i++)
            {
                const auto& alias = loaded->Asset()->head[i];
                CHECK(FileOf(alias) == files[i]);
                CHECK(loadedZone->m_pools.GetAsset<IW3::AssetLoadedSound>(files[i])->Asset() == alias.soundFile->u.loadSnd);
            }

            if (stock.m_compare)
            {
                const auto stockZone = stock_material_test::LoadZone("OAT_IW3_PATH", stock.m_iw3_zone);
                const auto* expected = stockZone->m_pools.GetAsset<IW3::AssetSound>(stock.m_name);
                REQUIRE(expected);
                REQUIRE(expected->Asset()->count == loaded->Asset()->count);
                auto stockFamily = FamilyZones("OAT_IW3_PATH", stock.m_iw3_zone);
                for (auto i = 0; i < expected->Asset()->count; i++)
                {
                    auto stockAlias = expected->Asset()->head[i];
                    if (stockAlias.volumeFalloffCurve && stockAlias.volumeFalloffCurve->knotCount == 0)
                    {
                        std::string curveName = stockAlias.volumeFalloffCurve->filename;
                        if (curveName.starts_with(','))
                            curveName.erase(0, 1);
                        for (const auto& zone : stockFamily)
                        {
                            if (const auto* curve = zone->m_pools.GetAsset<IW3::AssetSoundCurve>(curveName); curve && !curve->IsReference())
                                stockAlias.volumeFalloffCurve = const_cast<std::remove_pointer_t<decltype(stockAlias.volumeFalloffCurve)>*>(curve->Asset());
                        }
                    }
                    CheckSamePlayback(loaded->Asset()->head[i], stockAlias);
                }
            }
        }
    }

    template<typename SourceSound_t, typename DestinationSound_t>
    void PortStockStreamedLists(const char* sourceVariable,
                                const char* destinationVariable,
                                const GameId destinationGame,
                                const std::string& zoneName,
                                const std::vector<std::string>& names)
    {
        Destination destination(destinationGame, "StockStreamed", true);
        std::map<std::string, std::vector<std::uint8_t>> expected;
        {
            const auto resources = stock_test::LoadResources(std::filesystem::path(std::getenv(sourceVariable)) / "main");
            const auto destinationResources = stock_test::LoadResources(std::filesystem::path(std::getenv(destinationVariable)) / "main");
            const porting::DestinationStock stock({}, destinationResources.get());
            auto source = stock_material_test::LoadZone(sourceVariable, zoneName);
            auto family = FamilyZones(sourceVariable, zoneName);
            const porting::SourceScope scope(*source, Pointers(family), resources.get());

            for (const auto& name : names)
            {
                const auto* list = source->m_pools.template GetAsset<SourceSound_t>(name);
                REQUIRE(list);
                for (auto i = 0; i < list->Asset()->count; i++)
                {
                    const auto* soundFile = list->Asset()->head[i].soundFile;
                    if (soundFile->type != 2)
                        continue;
                    const auto path = StreamedPath(soundFile->u.streamSnd.dir, soundFile->u.streamSnd.name);
                    auto data = scope.ReadResource(path);
                    REQUIRE(data);
                    expected.emplace(GeneratedResources::NormalizePath(path), std::move(*data));
                }
            }
            REQUIRE(!expected.empty());

            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& name : names)
            {
                CAPTURE(name);
                const auto ported = porter.template Port<SourceSound_t>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto iwd = LoadWrittenIwd(destination);
        CHECK(ResourcePaths(*iwd).size() == expected.size());
        for (const auto& name : names)
        {
            const auto* list = loadedZone->m_pools.template GetAsset<DestinationSound_t>(name);
            REQUIRE(list);
            for (auto i = 0; i < list->Asset()->count; i++)
            {
                const auto* soundFile = list->Asset()->head[i].soundFile;
                if (soundFile->type != 2)
                    continue;
                const auto path = StreamedPath(soundFile->u.streamSnd.dir, soundFile->u.streamSnd.name);
                CHECK(ReadResource(*iwd, ResourcePathFor(*iwd, path)) == expected.at(GeneratedResources::NormalizePath(path)));
            }
        }
    }

    TEST_CASE("Stock IW3 streamed alias lists port to IW4 with their files", "[porting][iw3][iw4][sound][streamed][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        PortStockStreamedLists<IW3::AssetSound, IW4::AssetSound>(
            "OAT_IW3_PATH", "OAT_IW4_PATH", GameId::IW4, "localized_common_mp", {"ambient_backlot_ext", "ambient_backlot_ext_sur", "US_mp_stm_watchsix"});
    }

    TEST_CASE("Stock IW4 streamed alias lists port to IW3 with their files", "[porting][iw4][iw3][sound][streamed][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        PortStockStreamedLists<IW4::AssetSound, IW3::AssetSound>("OAT_IW4_PATH", "OAT_IW3_PATH", GameId::IW3, "mp_brecourt", {"ambient_ac130_int1"});
        PortStockStreamedLists<IW4::AssetSound, IW3::AssetSound>("OAT_IW4_PATH", "OAT_IW3_PATH", GameId::IW3, "localized_common_mp", {"pavelow_idle_low"});
    }

    template<typename SourceSound_t, typename DestinationSound_t, typename SourcePreset_t = void>
    void PortMapSounds(const char* sourceVariable, const char* destinationVariable, const GameId destinationGame, const std::string& zoneName)
    {
        const auto sourceRoot = std::filesystem::path(std::getenv(sourceVariable));
        const auto resources = stock_test::LoadResources(sourceRoot / "main");
        const auto destinationResources = stock_test::LoadResources(std::filesystem::path(std::getenv(destinationVariable)) / "main");
        std::vector<std::unique_ptr<Zone>> destinationZones;
        if constexpr (!std::is_void_v<SourcePreset_t>)
        {
            for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
                destinationZones.emplace_back(stock_material_test::LoadZone(destinationVariable, name));
        }
        const porting::DestinationStock stock(Pointers(destinationZones), destinationResources.get());
        auto source = stock_material_test::LoadZone(sourceVariable, zoneName);
        auto family = FamilyZones(sourceVariable, zoneName);
        const porting::SourceScope scope(*source, Pointers(family), resources.get());

        std::vector<std::string> names;
        for (const auto* asset : source->m_pools.template PoolAssets<SourceSound_t>())
            names.emplace_back(asset->m_name);

        std::vector<std::string> converted;
        for (const auto& name : names)
        {
            Destination alone(destinationGame, "MapSoundAlone");
            porting::AssetPorter porter(scope, alone.m_context, stock);
            const auto ported = porter.template Port<SourceSound_t>(name);
            if (ported)
            {
                porter.Complete();
                converted.emplace_back(name);
            }
            std::cout << std::format("MAPSND\t{}\t{}\t{}\t{}\n", zoneName, name, ported ? "OK" : "FAIL", ported ? "" : ported.error());
        }

        std::vector<std::string> presets;
        if constexpr (!std::is_void_v<SourcePreset_t>)
        {
            std::set<std::string> presetNames;
            for (const auto* asset : source->m_pools.template PoolAssets<SourcePreset_t>())
                presetNames.emplace(asset->m_name.starts_with(',') ? asset->m_name.substr(1u) : asset->m_name);
            for (const auto& name : presetNames)
            {
                Destination alone(destinationGame, "MapPresetAlone");
                porting::AssetPorter porter(scope, alone.m_context, stock);
                const auto ported = porter.template Port<SourcePreset_t>(name);
                if (ported)
                {
                    porter.Complete();
                    presets.emplace_back(name);
                }
                std::cout << std::format("MAPPRESET\t{}\t{}\t{}\t{}\n",
                                         zoneName,
                                         name,
                                         ported ? "OK" : "FAIL",
                                         ported ? (*ported)->m_name + " " + static_cast<const typename SourcePreset_t::Type*>((*ported)->m_ptr)->sndAliasPrefix
                                                : ported.error());
            }
        }

        Destination together(destinationGame, "MapSounds", true);
        std::set<std::string> expectedFiles;
        {
            porting::AssetPorter porter(scope, together.m_context, stock);
            for (const auto& name : converted)
            {
                const auto ported = porter.template Port<SourceSound_t>(name);
                if (!ported)
                    FAIL(std::format(R"(MAPSNDTOGETHER {}: {})", name, ported.error()));
            }
            if constexpr (!std::is_void_v<SourcePreset_t>)
            {
                for (const auto& name : presets)
                {
                    const auto ported = porter.template Port<SourcePreset_t>(name);
                    if (!ported)
                    {
                        std::cout << std::format("MAPPRESETTOGETHER\t{}\t{}\tFAIL\t{}\n", zoneName, name, ported.error());
                        CHECK(!together.m_zone->IsValid());
                        return;
                    }
                }
            }
            porter.Complete();
        }
        auto* generated = &together.m_context.GetZoneAssetCreationState<GeneratedResources>();
        std::map<std::string, std::vector<std::uint8_t>> expected;
        for (const auto& path : generated->GetPaths())
            expected.emplace(path, *generated->Get(path));
        source.reset();
        family.clear();

        const auto loadedZone = WriteAndLoad(together);
        const auto iwd = LoadWrittenIwd(together);
        auto lists = 0u;
        auto streamedEntries = 0u;
        std::set<std::string> referenced;
        for (const auto* asset : loadedZone->m_pools.template PoolAssets<DestinationSound_t>())
        {
            lists++;
            for (auto i = 0; i < asset->Asset()->count; i++)
            {
                const auto* soundFile = asset->Asset()->head[i].soundFile;
                if (soundFile->type != 2)
                    continue;
                streamedEntries++;
                auto path = std::format("sound/{}/{}", soundFile->u.streamSnd.dir, soundFile->u.streamSnd.name);
                std::ranges::replace(path, '\\', '/');
                referenced.emplace(GeneratedResources::NormalizePath(path));
                CHECK(ReadResource(*iwd, path) == expected.at(path));
            }
        }
        CHECK(ResourcePaths(*iwd).size() == expected.size());
        CHECK(referenced.size() == expected.size());
        std::cout << std::format("MAPSNDTOGETHER\t{}\t{} of {} lists individually, {} lists in the destination, {} streamed entries, {} files, {} presets\n",
                                 zoneName,
                                 converted.size(),
                                 names.size(),
                                 lists,
                                 streamedEntries,
                                 expected.size(),
                                 presets.size());
    }

    TEST_CASE("The sound alias lists of a stock IW3 map port to IW4 together", "[.stock][porting][iw3][iw4][sound][streamed][map]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        PortMapSounds<IW3::AssetSound, IW4::AssetSound>(
            "OAT_IW3_PATH", "OAT_IW4_PATH", GameId::IW4, std::getenv("OAT_MAP_SOUND_ZONE") ? std::getenv("OAT_MAP_SOUND_ZONE") : "mp_citystreets");
    }

    TEST_CASE("The sound alias lists of a stock IW4 map port to IW3 together", "[.stock][porting][iw4][iw3][sound][streamed][map]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        PortMapSounds<IW4::AssetSound, IW3::AssetSound>(
            "OAT_IW4_PATH", "OAT_IW3_PATH", GameId::IW3, std::getenv("OAT_MAP_SOUND_ZONE") ? std::getenv("OAT_MAP_SOUND_ZONE") : "mp_brecourt");
    }

    TEST_CASE("The sound alias lists and phys presets of a stock IW3 map port to IW4 together", "[.stock][porting][iw3][iw4][sound][physpreset][map]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        PortMapSounds<IW3::AssetSound, IW4::AssetSound, IW3::AssetPhysPreset>(
            "OAT_IW3_PATH", "OAT_IW4_PATH", GameId::IW4, std::getenv("OAT_MAP_SOUND_ZONE") ? std::getenv("OAT_MAP_SOUND_ZONE") : "mp_citystreets");
    }

    TEST_CASE("The sound alias lists and phys presets of a stock IW4 map port to IW3 together", "[.stock][porting][iw4][iw3][sound][physpreset][map]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
        PortMapSounds<IW4::AssetSound, IW3::AssetSound, IW4::AssetPhysPreset>(
            "OAT_IW4_PATH", "OAT_IW3_PATH", GameId::IW3, std::getenv("OAT_MAP_SOUND_ZONE") ? std::getenv("OAT_MAP_SOUND_ZONE") : "mp_brecourt");
    }

    class PrefixedSoundSearchPath final : public ISearchPath
    {
    public:
        PrefixedSoundSearchPath(ISearchPath& inner, std::string prefix)
            : m_inner(inner),
              m_prefix(std::move(prefix))
        {
        }

        SearchPathOpenFile Open(const std::string& fileName) override
        {
            const auto marker = "sound/" + m_prefix;
            if (GeneratedResources::NormalizePath(fileName).starts_with(GeneratedResources::NormalizePath(marker)))
                return m_inner.Open("sound/" + fileName.substr(marker.size()));
            return {};
        }

        const std::string& GetPath() override
        {
            return m_prefix;
        }

        void Find(const SearchPathSearchOptions& options, const std::function<void(const std::string&)>& callback) override
        {
            m_inner.Find(options,
                         [this, &callback](const std::string& name)
                         {
                             auto normalized = name;
                             std::ranges::replace(normalized, '\\', '/');
                             if (GeneratedResources::NormalizePath(normalized).starts_with("sound/"))
                                 callback("sound/" + m_prefix + normalized.substr(6));
                         });
        }

    private:
        ISearchPath& m_inner;
        std::string m_prefix;
    };

    TEST_CASE("Stock IW3 alias lists export to an IW4 mod", "[.ingame][porting][iw3][iw4][sound]")
    {
        const auto* modDirectory = std::getenv("OAT_INGAME_MOD_DIR");
        const auto* zoneName = std::getenv("OAT_INGAME_ZONE");
        const auto* listNames = std::getenv("OAT_INGAME_SOUNDS");
        const auto* prefixValue = std::getenv("OAT_INGAME_PREFIX");
        if (!stock_material_test::HasStock() || !modDirectory || !zoneName || !listNames || !prefixValue)
            SKIP("OAT_IW3_PATH, OAT_IW4_PATH, OAT_INGAME_MOD_DIR, OAT_INGAME_ZONE, OAT_INGAME_SOUNDS and OAT_INGAME_PREFIX must be set");
        const std::string prefix = prefixValue;

        std::vector<std::string> names;
        for (const auto& name : std::views::split(std::string_view(listNames), ','))
            names.emplace_back(std::string_view(name));

        Destination destination(GameId::IW4, "mod", true);
        {
            auto source = stock_material_test::LoadZone("OAT_IW3_PATH", zoneName);
            auto family = FamilyZones("OAT_IW3_PATH", zoneName);
            std::vector<Zone*> zones{source.get()};
            for (auto& zone : family)
                zones.emplace_back(zone.get());
            for (auto* zone : zones)
            {
                for (auto* asset : zone->m_pools)
                {
                    if (asset->IsReference()
                        || (asset->m_type != IW3::ASSET_TYPE_SOUND && asset->m_type != IW3::ASSET_TYPE_LOADED_SOUND
                            && asset->m_type != IW3::ASSET_TYPE_SOUND_CURVE))
                        continue;
                    auto& name = asset->m_name;
                    name = prefix + name;
                    if (asset->m_type == IW3::ASSET_TYPE_SOUND)
                    {
                        auto* list = static_cast<IW3::snd_alias_list_t*>(asset->m_ptr);
                        list->aliasName = zone->Memory().Dup(name.c_str());
                        for (auto i = 0; i < list->count; i++)
                        {
                            auto& alias = list->head[i];
                            alias.aliasName = zone->Memory().Dup((prefix + alias.aliasName).c_str());
                            if (alias.soundFile && alias.soundFile->type == IW3::SAT_STREAMED && alias.soundFile->u.streamSnd.dir)
                            {
                                auto* soundFile = zone->Memory().Alloc<IW3::SoundFile>();
                                *soundFile = *alias.soundFile;
                                soundFile->u.streamSnd.dir = zone->Memory().Dup((prefix + soundFile->u.streamSnd.dir).c_str());
                                alias.soundFile = soundFile;
                            }
                        }
                    }
                }
            }

            const auto iwds = stock_test::LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
            PrefixedSoundSearchPath resources(*iwds, prefix);
            auto stock = porting::DestinationStock({});
            if (std::getenv("OAT_INGAME_IW4X"))
                stock = stock.WithCapabilities({porting::RuntimeCapability::IW4X_IW3_SOUND_PITCH});
            porting::AssetPorter porter(porting::SourceScope(*source, Pointers(family), &resources), destination.m_context, std::move(stock));
            for (const auto& name : names)
            {
                const auto ported = porter.Port<IW3::AssetSound>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        for (const auto& name : names)
            REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetSound>(prefix + name));

        const auto zonePath = oat::paths::GetTempDirectory("ObjPortingTests") / "mod.ff";
        std::filesystem::create_directories(modDirectory);
        std::filesystem::copy_file(zonePath, std::filesystem::path(modDirectory) / "mod.ff", std::filesystem::copy_options::overwrite_existing);
        if (const auto* iwd = destination.m_out.GetMockedFile("mod.iwd"))
        {
            std::ofstream stream(std::filesystem::path(modDirectory) / "mod.iwd", std::ios::binary);
            stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
        }

        for (const auto* asset : loadedZone->m_pools)
            std::cout << std::format("{} {}\n", *IGame::GetGameById(GameId::IW4)->GetAssetTypeName(asset->m_type), asset->m_name);
    }

    TEST_CASE("Stock IW3 alias lists export privately to an IW4 mod", "[.ingame][porting][iw3][iw4][sound]")
    {
        const auto* modDirectory = std::getenv("OAT_INGAME_MOD_DIR");
        const auto* zoneName = std::getenv("OAT_INGAME_ZONE");
        const auto* listNames = std::getenv("OAT_INGAME_PRIVATE_SOUNDS");
        if (!stock_material_test::HasStock() || !modDirectory || !zoneName || !listNames)
            SKIP("OAT_IW3_PATH, OAT_IW4_PATH, OAT_INGAME_MOD_DIR, OAT_INGAME_ZONE and OAT_INGAME_PRIVATE_SOUNDS must be set");

        std::vector<std::string> names;
        for (const auto& name : std::views::split(std::string_view(listNames), ','))
            names.emplace_back(std::string_view(name));

        std::vector<std::unique_ptr<Zone>> stock;
        std::vector<const Zone*> stockZones;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_code_post_gfx_mp", "localized_common_mp"})
            stockZones.emplace_back(stock.emplace_back(stock_material_test::LoadZone("OAT_IW4_PATH", name)).get());

        Destination destination(GameId::IW4, "mod", true);
        std::vector<std::pair<std::string, std::string>> mapping;
        {
            auto source = stock_material_test::LoadZone("OAT_IW3_PATH", zoneName);
            auto family = FamilyZones("OAT_IW3_PATH", zoneName);
            const auto iwds = stock_test::LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
            porting::AssetPorter porter(
                porting::SourceScope(*source, Pointers(family), iwds.get()), destination.m_context, porting::DestinationStock(stockZones));
            const auto ported = porter.PortPrivate<IW3::AssetSound>(names);
            if (!ported)
                FAIL(ported.error());
            mapping = *ported;
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        for (const auto& [sourceName, destinationName] : mapping)
        {
            REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetSound>(destinationName));
            std::cout << std::format("PRIVATE {} {}\n", sourceName, destinationName);
        }

        const auto zonePath = oat::paths::GetTempDirectory("ObjPortingTests") / "mod.ff";
        std::filesystem::create_directories(modDirectory);
        std::filesystem::copy_file(zonePath, std::filesystem::path(modDirectory) / "mod.ff", std::filesystem::copy_options::overwrite_existing);
        if (const auto* iwd = destination.m_out.GetMockedFile("mod.iwd"))
        {
            std::ofstream stream(std::filesystem::path(modDirectory) / "mod.iwd", std::ios::binary);
            stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
        }

        for (const auto* asset : loadedZone->m_pools)
        {
            std::cout << std::format("{} {}\n", *IGame::GetGameById(GameId::IW4)->GetAssetTypeName(asset->m_type), asset->m_name);
            if (asset->m_type == IW4::ASSET_TYPE_SOUND)
            {
                const auto* list = static_cast<const IW4::snd_alias_list_t*>(asset->m_ptr);
                for (auto i = 0; i < list->count; i++)
                    std::cout << std::format("  {} -> {}\n",
                                             list->head[i].aliasName ? list->head[i].aliasName : "",
                                             list->head[i].secondaryAliasName ? list->head[i].secondaryAliasName : "");
            }
        }
    }
} // namespace
