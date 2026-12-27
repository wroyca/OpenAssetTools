#include "FxTestUtils.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/FxEffectTransfer.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SoundTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockTestUtils.h"
#include "ZoneWriting.h"

#include <catch2/catch_test_macros.hpp>
#include <climits>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace fx_test;

namespace
{
    template<typename Source_t, typename Destination_t> void CheckRangesKept(const Source_t& source, const Destination_t& destination)
    {
        CHECK(destination.flags == source.flags);
        CHECK(destination.spawn.looping.intervalMsec == source.spawn.looping.intervalMsec);
        CHECK(destination.spawn.looping.count == source.spawn.looping.count);
        CHECK(std::memcmp(&destination.spawnRange, &source.spawnRange, offsetof(Source_t, atlas) - offsetof(Source_t, spawnRange)) == 0);
        CHECK(std::memcmp(&destination.atlas, &source.atlas, sizeof(source.atlas)) == 0);
        CHECK(destination.velIntervalCount == source.velIntervalCount);
        CHECK(destination.visStateIntervalCount == source.visStateIntervalCount);
        CHECK(destination.sortOrder == source.sortOrder);
        CHECK(destination.lightingFrac == source.lightingFrac);
        CHECK(destination.useItemClip == source.useItemClip);
        CHECK(destination.emitDist.base == source.emitDist.base);
        CHECK(destination.emitDist.amplitude == source.emitDist.amplitude);
        CHECK(destination.emitDistVariance.base == source.emitDistVariance.base);
        CHECK(destination.emitDistVariance.amplitude == source.emitDistVariance.amplitude);
    }

    template<typename Source_t, typename Destination_t> void CheckSamplesKept(const Source_t& source, const Destination_t& destination, const bool light)
    {
        const auto count = static_cast<std::size_t>(source.velIntervalCount) + 1u;
        CHECK((destination.velSamples == nullptr) == (source.velSamples == nullptr));
        CHECK((destination.visSamples == nullptr) == (source.visSamples == nullptr));
        if (!source.velSamples || !source.visSamples)
            return;
        REQUIRE(destination.velSamples);
        CHECK(std::memcmp(destination.velSamples, source.velSamples, count * sizeof(source.velSamples[0])) == 0);
        REQUIRE(destination.visSamples);
        for (auto i = 0uz; i < static_cast<std::size_t>(source.visStateIntervalCount) + 1u; i++)
        {
            CAPTURE(i);
            const std::pair<const decltype(source.visSamples[0].base)*, const decltype(destination.visSamples[0].base)*> states[]{
                {&source.visSamples[i].base,      &destination.visSamples[i].base     },
                {&source.visSamples[i].amplitude, &destination.visSamples[i].amplitude},
            };
            for (const auto& [from, to] : states)
            {
                CHECK(std::memcmp(from->color, to->color, sizeof(from->color)) == 0);
                CHECK(to->rotationDelta == from->rotationDelta);
                CHECK(to->rotationTotal == from->rotationTotal);
                CHECK(to->size[0] == from->size[0]);
                CHECK(to->size[1] == from->size[1]);
                if (!light)
                    CHECK(to->scale == from->scale);
            }
        }
    }

    template<typename Effect_t> void CheckLightScale(const ElemOf<Other<Effect_t>>& elem)
    {
        for (auto i = 0; i <= elem.visStateIntervalCount; i++)
        {
            CHECK(elem.visSamples[i].base.scale == FxGame<Other<Effect_t>>::LIGHT_SCALE);
            CHECK(elem.visSamples[i].amplitude.scale == 0.0f);
        }
    }

    template<typename Effect_t> std::string PortError(Zone& source, const std::string& name, porting::DestinationStock stock = ComparisonStock({}))
    {
        Destination destination(FxGame<Other<Effect_t>>::GAME, "FxRefused");
        porting::AssetPorter porter(porting::SourceScope(source), destination.m_context, std::move(stock));
        const auto ported = porter.Port<typename FxGame<Effect_t>::Asset>(name);
        REQUIRE(!ported);
        CHECK(!destination.m_zone->IsValid());
        CHECK(ported.error().contains(destination.m_zone->InvalidationReason()));
        CHECK(destination.m_zone->m_pools.GetAsset(FxGame<Other<Effect_t>>::FX, name) == nullptr);
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
        return ported.error();
    }

    template<typename Effect_t> std::unique_ptr<Zone> PortAndReload(Zone& source, const std::vector<std::string>& names, Destination& destination)
    {
        {
            porting::AssetPorter porter(porting::SourceScope(source), destination.m_context, ComparisonStock({}));
            for (const auto& name : names)
            {
                CAPTURE(name);
                const auto ported = porter.Port<typename FxGame<Effect_t>::Asset>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }
        return WriteAndLoad(destination);
    }

    template<typename Effect_t> void CheckPartitionsPort()
    {
        using Game = FxGame<Effect_t>;
        using OtherGame = FxGame<Other<Effect_t>>;
        auto source = CreateSourceZone(Game::GAME, "FxPartitions");
        auto spot = MakeElem<Effect_t>(*source, Game::SPOT, 3);
        spot.lightingFrac = 64;
        const auto* effect = AddEffect<Effect_t>(*source,
                                                 "fx/partitions",
                                                 {MakeElem<Effect_t>(*source, Game::OMNI, 1, 3), MakeElem<Effect_t>(*source, Game::OMNI, 2, 1)},
                                                 {spot},
                                                 {MakeElem<Effect_t>(*source, Game::OMNI, 4, 0)});

        Destination destination(OtherGame::GAME, "FxPartitionsOut");
        const auto loaded = PortAndReload<Effect_t>(*source, {"fx/partitions"}, destination);
        const auto& ported = EffectIn<Effect_t>(*loaded, "fx/partitions");
        CHECK(ported.elemDefCountLooping == 2);
        CHECK(ported.elemDefCountOneShot == 1);
        CHECK(ported.elemDefCountEmission == 1);
        CHECK(ported.flags == 1);
        CHECK(ported.msecLoopingLife == effect->msecLoopingLife);
        CHECK(ported.msecLoopingLife == 3 * 52);
        CHECK(ported.totalSize > 0);
        for (auto i = 0; i < 4; i++)
        {
            CAPTURE(i);
            const auto& from = effect->elemDefs[i];
            const auto& to = ported.elemDefs[i];
            CHECK(to.elemType == Equivalent<Effect_t>(from.elemType));
            CheckRangesKept(from, to);
            CheckSamplesKept(from, to, true);
            CheckLightScale<Effect_t>(to);
            CHECK(to.visualCount == 1);
            CHECK(to.visuals.instance.anonymous == nullptr);
            CHECK(to.effectOnImpact.name == nullptr);
        }
        CHECK(ported.elemDefs[2].spawn.oneShot.count.base == 1);
        CHECK(ported.elemDefs[2].spawn.oneShot.count.amplitude == 2);
    }

    TEST_CASE("IW3 effects keep their partitions, element order, ranges and samples in IW4", "[porting][iw3][iw4][fx]")
    {
        CheckPartitionsPort<IW3::FxEffectDef>();
    }

    TEST_CASE("IW4 effects keep their partitions, element order, ranges and samples in IW3", "[porting][iw4][iw3][fx]")
    {
        CheckPartitionsPort<IW4::FxEffectDef>();
    }

    TEST_CASE("Effects return from IW4 to IW3 as they were", "[porting][iw3][iw4][fx]")
    {
        auto source = CreateSourceZone(GameId::IW3, "FxRoundTrip");
        auto impact = MakeElem<IW3::FxEffectDef>(*source, FxGame<IW3::FxEffectDef>::SPOT, 9);
        const auto* original =
            AddEffect<IW3::FxEffectDef>(*source, "fx/round_trip", {MakeElem<IW3::FxEffectDef>(*source, FxGame<IW3::FxEffectDef>::OMNI, 7, 4)}, {impact}, {});

        Destination iw4(GameId::IW4, "FxRoundTripIW4");
        const auto iw4Zone = PortAndReload<IW3::FxEffectDef>(*source, {"fx/round_trip"}, iw4);
        Destination iw3(GameId::IW3, "FxRoundTripIW3");
        const auto iw3Zone = PortAndReload<IW4::FxEffectDef>(*iw4Zone, {"fx/round_trip"}, iw3);
        const auto& returned = EffectIn<IW4::FxEffectDef>(*iw3Zone, "fx/round_trip");
        CHECK(returned.flags == original->flags);
        CHECK(returned.msecLoopingLife == original->msecLoopingLife);
        for (auto i = 0; i < 2; i++)
        {
            CAPTURE(i);
            const auto& from = original->elemDefs[i];
            const auto& to = returned.elemDefs[i];
            CHECK(to.elemType == from.elemType);
            CheckRangesKept(from, to);
            CheckSamplesKept(from, to, false);
            CHECK(std::memcmp(to.collMins, from.collMins, sizeof(from.collMins)) == 0);
            CHECK(std::memcmp(to.collMaxs, from.collMaxs, sizeof(from.collMaxs)) == 0);
        }
    }

    TEST_CASE("IW4 lights reach IW3 only with a scale of exactly 1", "[porting][iw4][iw3][fx][light]")
    {
        using Game = FxGame<IW4::FxEffectDef>;
        for (const auto& [base, amplitude, sample] : std::vector<std::tuple<float, float, int>>{
                 {1.5f, 0.0f,  0},
                 {1.0f, 0.25f, 0},
                 {2.0f, 0.0f,  2},
                 {0.0f, 0.0f,  1},
        })
        {
            CAPTURE(base, amplitude, sample);
            auto source = CreateSourceZone(GameId::IW4, "FxLightScale");
            auto light = MakeElem<IW4::FxEffectDef>(*source, Game::OMNI, 1);
            light.visSamples[sample].base.scale = base;
            light.visSamples[sample].amplitude.scale = amplitude;
            AddEffect<IW4::FxEffectDef>(*source, "fx/bright", {light});
            const auto error = PortError<IW4::FxEffectDef>(*source, "fx/bright");
            CHECK(error.contains(std::format(
                "element 0 (looping): its light scale sample {} is {} with amplitude {}: IW4 multiplies the light's color by it", sample, base, amplitude)));
        }
    }

    TEST_CASE("IW3 lights of any scale port to IW4 with a scale of 1", "[porting][iw3][iw4][fx][light]")
    {
        using Game = FxGame<IW3::FxEffectDef>;
        auto source = CreateSourceZone(GameId::IW3, "FxLightUnit");
        auto light = MakeElem<IW3::FxEffectDef>(*source, Game::SPOT, 1, 5);
        light.visSamples[2].base.scale = 7.0f;
        light.visSamples[4].amplitude.scale = -3.0f;
        AddEffect<IW3::FxEffectDef>(*source, "fx/unit", {}, {light});
        Destination destination(GameId::IW4, "FxLightUnitOut");
        const auto loaded = PortAndReload<IW3::FxEffectDef>(*source, {"fx/unit"}, destination);
        CheckLightScale<IW3::FxEffectDef>(EffectIn<IW3::FxEffectDef>(*loaded, "fx/unit").elemDefs[0]);
    }

    TEST_CASE("Collision bounds convert between corners and mid point exactly", "[porting][iw3][iw4][fx][bounds]")
    {
        using Game = FxGame<IW3::FxEffectDef>;
        const std::vector<std::pair<std::array<float, 3>, std::array<float, 3>>> boxes{
            {{-2.0f, -1.0f, 5.0f},  {6.0f, 1.0f, 5.0f}    },
            {{0.0f, 0.0f, 0.0f},    {0.0f, 0.0f, 0.0f}    },
            {{100.5f, -300.25f, 7}, {1000.0f, -299.75f, 9}},
            {{-0.125f, 3.0f, -64},  {0.375f, 3.0f, -63.5f}},
        };
        auto source = CreateSourceZone(GameId::IW3, "FxBounds");
        for (auto b = 0uz; b < boxes.size(); b++)
        {
            auto elem = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, static_cast<int>(b));
            std::memcpy(elem.collMins, boxes[b].first.data(), sizeof(elem.collMins));
            std::memcpy(elem.collMaxs, boxes[b].second.data(), sizeof(elem.collMaxs));
            AddEffect<IW3::FxEffectDef>(*source, std::format("fx/box_{}", b), {elem});
        }

        std::vector<std::string> names;
        for (auto b = 0uz; b < boxes.size(); b++)
            names.emplace_back(std::format("fx/box_{}", b));
        Destination iw4(GameId::IW4, "FxBoundsIW4");
        const auto iw4Zone = PortAndReload<IW3::FxEffectDef>(*source, names, iw4);
        Destination iw3(GameId::IW3, "FxBoundsIW3");
        const auto iw3Zone = PortAndReload<IW4::FxEffectDef>(*iw4Zone, names, iw3);
        for (auto b = 0uz; b < boxes.size(); b++)
        {
            CAPTURE(b);
            const auto& bounds = EffectIn<IW3::FxEffectDef>(*iw4Zone, names[b]).elemDefs[0].collBounds;
            const auto& back = EffectIn<IW4::FxEffectDef>(*iw3Zone, names[b]).elemDefs[0];
            for (auto i = 0; i < 3; i++)
            {
                CHECK(bounds.midPoint.v[i] == (boxes[b].first[i] + boxes[b].second[i]) * 0.5f);
                CHECK(bounds.halfSize.v[i] == (boxes[b].second[i] - boxes[b].first[i]) * 0.5f);
                CHECK(back.collMins[i] == boxes[b].first[i]);
                CHECK(back.collMaxs[i] == boxes[b].second[i]);
            }
        }

        for (const auto& [mins, maxs, error] : std::vector<std::tuple<std::array<float, 3>, std::array<float, 3>, std::string>>{
                 {{1.0f, 0.0f, 0.0f},  {0.0f, 1.0f, 1.0f}, "its collision bounds 1 to 0 on axis 0 are not a box"},
                 {{0.0f, 1e-8f, 0.0f}, {0.0f, 1e8f, 0.0f}, "on axis 1 have no exact mid point and half size"    },
                 {{0.0f, 0.0f, NAN},   {0.0f, 0.0f, 1.0f}, "on axis 2 are not a box"                            },
        })
        {
            CAPTURE(error);
            auto bad = CreateSourceZone(GameId::IW3, "FxBadBounds");
            auto elem = MakeElem<IW3::FxEffectDef>(*bad, Game::OMNI, 0);
            std::memcpy(elem.collMins, mins.data(), sizeof(elem.collMins));
            std::memcpy(elem.collMaxs, maxs.data(), sizeof(elem.collMaxs));
            AddEffect<IW3::FxEffectDef>(*bad, "fx/bad_box", {elem});
            CHECK(PortError<IW3::FxEffectDef>(*bad, "fx/bad_box").contains(error));
        }
    }

    template<typename Effect_t> void CheckNestedPort()
    {
        using Game = FxGame<Effect_t>;
        auto source = CreateSourceZone(Game::GAME, "FxNested");
        for (const auto* name : {"fx/impact", "fx/death", "fx/emitted", "fx/run_a", "fx/run_b", "fx/shared"})
            AddEffect<Effect_t>(*source, name, {}, {MakeElem<Effect_t>(*source, Game::OMNI, static_cast<int>(std::strlen(name)))});

        auto parent = MakeElem<Effect_t>(*source, Game::OMNI, 1);
        SetReference<Effect_t>(*source, parent.effectOnImpact, "fx/impact");
        SetReference<Effect_t>(*source, parent.effectOnDeath, "fx/death");
        SetReference<Effect_t>(*source, parent.effectEmitted, "fx/emitted");
        auto runner = MakeElem<Effect_t>(*source, Game::OMNI, 2);
        SetRunner<Effect_t>(*source, runner, {"fx/run_a", "fx/run_b", "fx/shared"});
        auto single = MakeElem<Effect_t>(*source, Game::OMNI, 3);
        SetRunner<Effect_t>(*source, single, {"fx/shared"});
        AddEffect<Effect_t>(*source, "fx/parent", {parent}, {runner}, {single});

        auto other = MakeElem<Effect_t>(*source, Game::OMNI, 4);
        SetReference<Effect_t>(*source, other.effectOnDeath, "fx/shared");
        AddEffect<Effect_t>(*source, "fx/other_parent", {}, {other});

        constexpr auto DEPTH = 12;
        AddEffect<Effect_t>(*source, std::format("fx/chain_{}", DEPTH), {}, {MakeElem<Effect_t>(*source, Game::OMNI, 5)});
        for (auto d = DEPTH - 1; d >= 0; d--)
        {
            auto link = MakeElem<Effect_t>(*source, Game::OMNI, d);
            SetReference<Effect_t>(*source, link.effectOnDeath, std::format("fx/chain_{}", d + 1));
            AddEffect<Effect_t>(*source, std::format("fx/chain_{}", d), {}, {link});
        }

        Destination destination(FxGame<Other<Effect_t>>::GAME, "FxNestedOut");
        const auto loaded = PortAndReload<Effect_t>(*source, {"fx/parent", "fx/other_parent", "fx/chain_0"}, destination);

        const auto& ported = EffectIn<Effect_t>(*loaded, "fx/parent");
        CHECK(std::string(ported.elemDefs[0].effectOnImpact.name) == "fx/impact");
        CHECK(std::string(ported.elemDefs[0].effectOnDeath.name) == "fx/death");
        CHECK(std::string(ported.elemDefs[0].effectEmitted.name) == "fx/emitted");
        REQUIRE(ported.elemDefs[1].visualCount == 3);
        CHECK(std::string(ported.elemDefs[1].visuals.array[0].effectDef.name) == "fx/run_a");
        CHECK(std::string(ported.elemDefs[1].visuals.array[1].effectDef.name) == "fx/run_b");
        CHECK(std::string(ported.elemDefs[1].visuals.array[2].effectDef.name) == "fx/shared");
        REQUIRE(ported.elemDefs[2].visualCount == 1);
        CHECK(std::string(ported.elemDefs[2].visuals.instance.effectDef.name) == "fx/shared");
        CHECK(ported.elemDefs[2].elemType == FxGame<Other<Effect_t>>::RUNNER);
        CHECK(std::string(EffectIn<Effect_t>(*loaded, "fx/other_parent").elemDefs[0].effectOnDeath.name) == "fx/shared");
        for (const auto* name : {"fx/impact", "fx/death", "fx/emitted", "fx/run_a", "fx/run_b", "fx/shared"})
        {
            CAPTURE(name);
            CHECK(EffectIn<Effect_t>(*loaded, name).elemDefCountOneShot == 1);
        }
        for (auto d = 0; d < DEPTH; d++)
            CHECK(std::string(EffectIn<Effect_t>(*loaded, std::format("fx/chain_{}", d)).elemDefs[0].effectOnDeath.name) == std::format("fx/chain_{}", d + 1));
        CHECK(EffectIn<Effect_t>(*loaded, std::format("fx/chain_{}", DEPTH)).elemDefs[0].effectOnDeath.name == nullptr);

        auto count = 0;
        for (const auto* asset : loaded->m_pools)
            count += asset->m_type == FxGame<Other<Effect_t>>::FX && !asset->IsReference() ? 1 : 0;
        CHECK(count == 8 + DEPTH + 1);
    }

    TEST_CASE("IW3 effects bring their impact, death, emitted and runner effects to IW4", "[porting][iw3][iw4][fx][nested]")
    {
        CheckNestedPort<IW3::FxEffectDef>();
    }

    TEST_CASE("IW4 effects bring their impact, death, emitted and runner effects to IW3", "[porting][iw4][iw3][fx][nested]")
    {
        CheckNestedPort<IW4::FxEffectDef>();
    }

    TEST_CASE("Effects whose nested effects form a cycle are refused with the cycle", "[porting][iw3][iw4][fx][nested]")
    {
        using Game = FxGame<IW3::FxEffectDef>;
        auto source = CreateSourceZone(GameId::IW3, "FxCycle");
        auto a = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 1);
        SetReference<IW3::FxEffectDef>(*source, a.effectOnDeath, "fx/b");
        AddEffect<IW3::FxEffectDef>(*source, "fx/a", {a});
        auto b = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 2);
        SetRunner<IW3::FxEffectDef>(*source, b, {"fx/c"});
        AddEffect<IW3::FxEffectDef>(*source, "fx/b", {}, {b});
        auto c = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 3);
        SetReference<IW3::FxEffectDef>(*source, c.effectOnImpact, "fx/a");
        AddEffect<IW3::FxEffectDef>(*source, "fx/c", {}, {c});
        auto self = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 4);
        SetReference<IW3::FxEffectDef>(*source, self.effectEmitted, "fx/self");
        AddEffect<IW3::FxEffectDef>(*source, "fx/self", {}, {}, {self});

        CHECK(PortError<IW3::FxEffectDef>(*source, "fx/a")
                  .contains(R"(its nested effects form a cycle, which neither engine is known to play safely: "fx/a" -> "fx/b" -> "fx/c" -> "fx/a")"));
        CHECK(PortError<IW3::FxEffectDef>(*source, "fx/self").contains(R"("fx/self" -> "fx/self")"));
    }

    TEST_CASE("A nested effect that can't be ported invalidates the zone with the first refusal", "[porting][iw3][iw4][fx][nested]")
    {
        using Game = FxGame<IW3::FxEffectDef>;
        auto source = CreateSourceZone(GameId::IW3, "FxNestedFailure");
        AddEffect<IW3::FxEffectDef>(*source, "fx/cloudy", {}, {MakeElem<IW3::FxEffectDef>(*source, 11, 1)});
        auto parent = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 2);
        SetReference<IW3::FxEffectDef>(*source, parent.effectOnImpact, "fx/cloudy");
        AddEffect<IW3::FxEffectDef>(*source, "fx/outer", {parent});
        auto missing = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 3);
        SetReference<IW3::FxEffectDef>(*source, missing.effectOnDeath, "fx/absent");
        AddEffect<IW3::FxEffectDef>(*source, "fx/missing", {missing});
        AddEffect<IW3::FxEffectDef>(*source, "fx/fine", {MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 4)});

        Destination destination(GameId::IW4, "FxNestedFailureOut");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ComparisonStock({}));
        const auto outer = porter.Port<IW3::AssetFx>("fx/outer");
        REQUIRE(!outer);
        CHECK(outer.error().contains(R"(element 0 (looping): its impact effect "fx/cloudy" can't be ported: )"));
        CHECK(outer.error().contains("its element type 11 is not one of the game's"));
        const auto first = destination.m_zone->InvalidationReason();
        CHECK(first.starts_with(
            R"(Could not port IW3 fx "fx/cloudy" of zone "FxNestedFailure": element 0 (one-shot): its element type 11 is not one of the game's)"));
        CHECK(outer.error().ends_with(first));
        CHECK(!porter.Port<IW3::AssetFx>("fx/fine"));
        CHECK(destination.m_zone->InvalidationReason() == first);
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));

        CHECK(PortError<IW3::FxEffectDef>(*source, "fx/missing")
                  .contains(R"(its death effect "fx/absent" can't be ported: no zone of the source scope contains IW3 fx "fx/absent")"));
    }

    template<typename Effect_t> void CheckSoundPort()
    {
        using Game = FxGame<Effect_t>;
        using OtherGame = FxGame<Other<Effect_t>>;
        Destination destination(OtherGame::GAME, "FxSoundOut", true);
        {
            sound_test::SourceBuilder<typename Game::List> sounds(Game::GAME, "FxSound");
            auto& source = *sounds.m_zone;
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("sound/ambient/fx_streamed.wav", sound_test::AsText(sound_test::MakeWave(1u, 22050u, 64u, false)));
            auto* curve = sounds.Curve("c",
                                       {
                                           {0.0f, 1.0f},
                                           {1.0f, 0.0f}
            });
            auto* map = sounds.Map("", true, sound_test::DEFAULT_ROUTING);
            sounds.List("fx_loaded", {sounds.Entry("fx_loaded", sounds.Sound("fx/loaded.wav"), curve, map, Game::Flags("auto"))});
            auto streamed = sounds.Entry("fx_streamed", nullptr, curve, map, Game::Flags("auto", 2u));
            sounds.Stream(streamed, "ambient", "fx_streamed.wav");
            sounds.List("fx_streamed", {streamed});

            auto loaded = MakeElem<Effect_t>(source, Game::OMNI, 1);
            SetSound<Effect_t>(source, loaded, "fx_loaded");
            auto streaming = MakeElem<Effect_t>(source, Game::OMNI, 2);
            SetSound<Effect_t>(source, streaming, "fx_streamed");
            AddEffect<Effect_t>(source, "fx/sounds", {}, {loaded, streaming});

            porting::AssetPorter porter(porting::SourceScope(source, {}, resources.get()), destination.m_context, ComparisonStock({}));
            const auto ported = porter.Port<typename Game::Asset>("fx/sounds");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto& effect = EffectIn<Effect_t>(*loadedZone, "fx/sounds");
        CHECK(effect.elemDefs[0].elemType == OtherGame::SOUND);
        CHECK(std::string(effect.elemDefs[0].visuals.instance.soundName) == "fx_loaded");
        CHECK(std::string(effect.elemDefs[1].visuals.instance.soundName) == "fx_streamed");
        const auto* loadedList = loadedZone->m_pools.template GetAsset<typename OtherGame::SoundAsset>("fx_loaded");
        REQUIRE(loadedList);
        CHECK(loadedList->Asset()->head[0].soundFile->type == 1);
        const auto* streamedList = loadedZone->m_pools.template GetAsset<typename OtherGame::SoundAsset>("fx_streamed");
        REQUIRE(streamedList);
        CHECK(streamedList->Asset()->head[0].soundFile->type == 2);
        CHECK(std::string(streamedList->Asset()->head[0].soundFile->u.streamSnd.name) == "fx_streamed.wav");
        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        CHECK(iwd->Open("sound/ambient/fx_streamed.wav").IsOpen());
    }

    TEST_CASE("IW3 sound elements bring their loaded and streamed aliases to IW4", "[porting][iw3][iw4][fx][sound]")
    {
        CheckSoundPort<IW3::FxEffectDef>();
    }

    TEST_CASE("IW4 sound elements bring their loaded and streamed aliases to IW3", "[porting][iw4][iw3][fx][sound]")
    {
        CheckSoundPort<IW4::FxEffectDef>();
    }

    TEST_CASE("A sound element whose alias can't be ported refuses the effect", "[porting][iw3][iw4][fx][sound]")
    {
        using Game = FxGame<IW3::FxEffectDef>;
        sound_test::SourceBuilder<IW3::snd_alias_list_t> sounds(GameId::IW3, "FxBadSound");
        auto& source = *sounds.m_zone;
        auto entry = sounds.Entry("fx_missing_file",
                                  sounds.Sound("fx/missing.wav"),
                                  sounds.Curve("c",
                                               {
                                                   {0.0f, 1.0f},
                                                   {1.0f, 0.0f}
        }),
                                  sounds.Map("", true, sound_test::DEFAULT_ROUTING),
                                  Game::Flags("auto"));
        entry.soundFile->exists = 0;
        sounds.List("fx_missing_file", {entry});

        auto bad = MakeElem<IW3::FxEffectDef>(source, Game::OMNI, 1);
        SetSound<IW3::FxEffectDef>(source, bad, "fx_missing_file");
        AddEffect<IW3::FxEffectDef>(source, "fx/bad_sound", {}, {bad});
        auto absent = MakeElem<IW3::FxEffectDef>(source, Game::OMNI, 2);
        SetSound<IW3::FxEffectDef>(source, absent, "fx_absent");
        AddEffect<IW3::FxEffectDef>(source, "fx/absent_sound", {}, {absent});

        CHECK(PortError<IW3::FxEffectDef>(source, "fx/bad_sound").contains(R"(element 0 (one-shot): visual 0: its sound "fx_missing_file" can't be ported: )"));
        CHECK(PortError<IW3::FxEffectDef>(source, "fx/bad_sound").contains("its loaded sound is marked as missing (0)"));
        CHECK(PortError<IW3::FxEffectDef>(source, "fx/absent_sound").contains(R"(no zone of the source scope contains IW3 sound "fx_absent")"));
    }

    TEST_CASE("Effects outside the conversion rules are refused", "[porting][iw3][iw4][fx]")
    {
        using IW3Game = FxGame<IW3::FxEffectDef>;
        using IW4Game = FxGame<IW4::FxEffectDef>;

        const std::vector<std::tuple<std::string, std::function<void(Zone&, IW4::FxEffectDef&)>, std::string>> iw4Cases{
            {"spark cloud",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].elemType = IW4Game::SPARK_CLOUD;
             },      "element 0 (looping): it is a spark cloud element, which IW3 has no element type for"            },
            {"spark fountain",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].elemType = IW4Game::SPARK_FOUNTAIN;
             },      "element 0 (looping): it is a spark fountain element, which IW3 has no element type for"         },
            {"thermal flag",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].flags |= 0x2000;
             },      "drawInThermalOnly"                                                                              },
            {"unknown flag",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].flags |= 0x1;
             },      "0x1"                                                                                            },
            {"undefined spawn offset",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].flags |= 0x30;
             },      "spawn offset"                                                                                   },
            {"decal fade-in",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].elemType = IW4Game::DECAL;
                 effect.elemDefs[0].fadeInfo = 3;
             },      "its decal fades in over 3 eighths of a second, which IW3 marks can't"                           },
            {"light visual",
             [](Zone& zone, IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].visuals.instance.anonymous = zone.Memory().Dup("x");
             }, "element 0 (looping): visual 0: it is a light with a visual, which neither engine draws"         },
            {"missing visual array",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].elemType = IW4Game::RUNNER;
                 effect.elemDefs[0].visualCount = 2;
             },      "it has 2 visuals but no visual array"                                                           },
            {"negative count",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefCountOneShot = -1;
             },      "-1"                                                                                             },
            {"missing elements",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs = nullptr;
             },      "it has 1 elements but no element array"                                                         },
            {"wrong effect flags",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.flags = 1;
             },      "its flags 0x1 are not the 0x0 the effect compiler derives from its elements' lighting fractions"},
            {"wrong looping life",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.msecLoopingLife = 7;
             },      "its looping life 7 ms is not the 153 ms its looping elements give"                              },
            {"looping never spawning",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].spawn.looping.intervalMsec = 0;
             },      "looping element 0 spawns 4 times every 0 ms"                                                    },
            {"negative life span",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].lifeSpanMsec.base = -5;
             },      "its life span -5 ms with amplitude 250 ms is negative"                                          },
            {"infinite range",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].gravity.amplitude = INFINITY;
             },      "one of its ranges is not finite"                                                                },
            {"infinite sample",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].velSamples[1].world.velocity.base[2] = NAN;
             },      "velocity sample 1 is not finite"                                                                },
            {"unknown type",
             [](Zone&,      IW4::FxEffectDef& effect)
             {
                 effect.elemDefs[0].elemType = 13;
             },      "its element type 13 is not one of the game's"                                                   },
        };
        for (const auto& [description, modify, error] : iw4Cases)
        {
            CAPTURE(description);
            auto source = CreateSourceZone(GameId::IW4, "FxRefusedIW4");
            auto* effect = AddEffect<IW4::FxEffectDef>(*source, "fx/refused", {MakeElem<IW4::FxEffectDef>(*source, IW4Game::OMNI, 1)});
            modify(*source, *effect);
            const auto message = PortError<IW4::FxEffectDef>(*source, "fx/refused");
            CAPTURE(message);
            CHECK(message.contains(error));
        }

        auto source = CreateSourceZone(GameId::IW4, "FxRefusedCloudShape");
        auto sphere = MakeElem<IW4::FxEffectDef>(*source, IW4Game::CLOUD, 1);
        sphere.flags |= 0x20000000;
        AddEffect<IW4::FxEffectDef>(*source, "fx/sphere", {sphere});
        CHECK(PortError<IW4::FxEffectDef>(*source, "fx/sphere").contains("cloud shape"));
    }

    template<typename Effect_t> void CheckCloudPort()
    {
        using Game = FxGame<Effect_t>;
        using OtherGame = FxGame<Other<Effect_t>>;
        auto source = CreateSourceZone(Game::GAME, "FxCloud");
        const auto* effect =
            AddEffect<Effect_t>(*source, "fx/cloud", {MakeElem<Effect_t>(*source, Game::CLOUD, 1)}, {MakeElem<Effect_t>(*source, Game::CLOUD, 2)});

        Destination destination(OtherGame::GAME, "FxCloudOut");
        const auto loaded = PortAndReload<Effect_t>(*source, {"fx/cloud"}, destination);
        const auto& ported = EffectIn<Effect_t>(*loaded, "fx/cloud");
        REQUIRE(ported.elemDefCountLooping == 1);
        REQUIRE(ported.elemDefCountOneShot == 1);
        for (auto i = 0; i < 2; i++)
        {
            CAPTURE(i);
            const auto& from = effect->elemDefs[i];
            const auto& to = ported.elemDefs[i];
            CHECK(to.elemType == OtherGame::CLOUD);
            CHECK(to.flags == from.flags);
            CHECK((static_cast<unsigned>(to.flags) & 0x60000000u) == 0u);
            CheckRangesKept(from, to);
            CheckSamplesKept(from, to, true);
        }
    }

    TEST_CASE("IW3 particle clouds port to IW4's cube cloud", "[porting][iw3][iw4][fx][cloud]")
    {
        CheckCloudPort<IW3::FxEffectDef>();
    }

    TEST_CASE("IW4 cube clouds port to IW3's particle cloud", "[porting][iw4][iw3][fx][cloud]")
    {
        CheckCloudPort<IW4::FxEffectDef>();
    }

    TEST_CASE("Trails outside the conversion rules are refused before their visuals", "[porting][iw3][iw4][fx][trail]")
    {
        using IW3Game = FxGame<IW3::FxEffectDef>;
        using IW4Game = FxGame<IW4::FxEffectDef>;
        const auto trail = [](Zone& zone, auto& elem, auto*& def)
        {
            auto& memory = zone.Memory();
            using Def = std::remove_pointer_t<std::remove_reference_t<decltype(def)>>;
            def = memory.Alloc<Def>();
            def->scrollTimeMsec = 100;
            def->repeatDist = 50;
            def->vertCount = 2;
            def->verts = memory.Alloc<std::remove_pointer_t<decltype(def->verts)>>(2);
            def->indCount = 2;
            def->inds = memory.Alloc<std::uint16_t>(2);
            def->inds[1] = 1;
            elem.elemType = static_cast<char>(std::is_same_v<Def, IW3::FxTrailDef> ? IW3Game::TRAIL : IW4Game::TRAIL);
            elem.visualCount = 0;
        };

        const std::vector<std::pair<std::function<void(IW3::FxTrailDef&)>, std::string>> iw3Cases{
            {[](IW3::FxTrailDef& def)
             {
                 def.splitDist = 0;
             }, "split" },
            {[](IW3::FxTrailDef& def)
             {
                 def.repeatDist = 0;
             }, "repeat"},
            {[](IW3::FxTrailDef& def)
             {
                 def.indCount = 3;
             }, "3"     },
            {[](IW3::FxTrailDef& def)
             {
                 def.inds[1] = 2;
             }, "index" },
            {[](IW3::FxTrailDef& def)
             {
                 def.verts = nullptr;
             }, "vert"  },
        };
        for (const auto& [modify, error] : iw3Cases)
        {
            CAPTURE(error);
            auto source = CreateSourceZone(GameId::IW3, "FxTrailIW3");
            auto elem = MakeElem<IW3::FxEffectDef>(*source, IW3Game::OMNI, 1);
            trail(*source, elem, elem.trailDef);
            elem.trailDef->splitDist = 20;
            modify(*elem.trailDef);
            AddEffect<IW3::FxEffectDef>(*source, "fx/trail", {}, {elem});
            const auto message = PortError<IW3::FxEffectDef>(*source, "fx/trail");
            CAPTURE(message);
            CHECK(message.contains("element 0 (one-shot): "));
            CHECK(message.contains(error));
        }

        const std::vector<std::pair<std::function<void(IW4::FxTrailDef&)>, std::string>> iw4Cases{
            {[](IW4::FxTrailDef& def)
             {
                 def.invSplitArcDist = 0.5f;
             }, "arc"  },
            {[](IW4::FxTrailDef& def)
             {
                 def.invSplitTime = 0.01f;
             }, "time" },
            {[](IW4::FxTrailDef& def)
             {
                 def.invSplitDist = 0.3f;
             }, "split"},
            {[](IW4::FxTrailDef& def)
             {
                 def.invSplitDist = 0.0f;
             }, "split"},
        };
        for (const auto& [modify, error] : iw4Cases)
        {
            CAPTURE(error);
            auto source = CreateSourceZone(GameId::IW4, "FxTrailIW4");
            auto elem = MakeElem<IW4::FxEffectDef>(*source, IW4Game::OMNI, 1);
            trail(*source, elem, elem.extended.trailDef);
            elem.extended.trailDef->invSplitDist = 1.0f / 20.0f;
            modify(*elem.extended.trailDef);
            AddEffect<IW4::FxEffectDef>(*source, "fx/trail", {}, {elem});
            const auto message = PortError<IW4::FxEffectDef>(*source, "fx/trail");
            CAPTURE(message);
            CHECK(message.contains(error));
        }
    }

    TEST_CASE("Trail split distances convert through their exact inverse", "[porting][iw3][iw4][fx][trail]")
    {
        for (const auto distance : {1, 2, 3, 7, 20, 64, 100, 1000, 12345})
        {
            CAPTURE(distance);
            const auto inverse = static_cast<float>(1.0 / distance);
            const auto recovered = porting::iw3_iw4::InverseSplitDistance(inverse);
            REQUIRE(recovered);
            CHECK(*recovered == distance);
        }
        CHECK(!porting::iw3_iw4::InverseSplitDistance(0.3f));
        CHECK(!porting::iw3_iw4::InverseSplitDistance(0.0f));
        CHECK(!porting::iw3_iw4::InverseSplitDistance(-0.05f));
        CHECK(!porting::iw3_iw4::InverseSplitDistance(2.0f));
        CHECK(!porting::iw3_iw4::InverseSplitDistance(NAN));
    }

    TEST_CASE("An effect the destination namespace holds is refused as a root and takes a private name where its reference is rewritten",
              "[porting][iw3][iw4][fx][namespace]")
    {
        using Game = FxGame<IW3::FxEffectDef>;
        auto source = CreateSourceZone(GameId::IW3, "FxCollision");
        auto parent = MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 1);
        SetReference<IW3::FxEffectDef>(*source, parent.effectOnDeath, "fx/stock_child");
        AddEffect<IW3::FxEffectDef>(*source, "fx/stock_name", {MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 2)});
        AddEffect<IW3::FxEffectDef>(*source, "fx/stock_child", {MakeElem<IW3::FxEffectDef>(*source, Game::OMNI, 3)});
        AddEffect<IW3::FxEffectDef>(*source, "fx/own_parent", {parent});

        auto protectedZone = CreateSourceZone(GameId::IW4, "FxProtected");
        AddEffect<IW4::FxEffectDef>(*protectedZone, "fx/stock_name", {MakeElem<IW4::FxEffectDef>(*protectedZone, FxGame<IW4::FxEffectDef>::OMNI, 1)});
        AddEffect<IW4::FxEffectDef>(*protectedZone, "fx/stock_child", {MakeElem<IW4::FxEffectDef>(*protectedZone, FxGame<IW4::FxEffectDef>::OMNI, 2)});

        const auto direct = PortError<IW3::FxEffectDef>(*source, "fx/stock_name", porting::DestinationStock({protectedZone.get()}));
        CHECK(direct.contains("which the destination namespace loads under that name"));
        {
            Destination nested(GameId::IW4, "FxCollisionNested");
            porting::AssetPorter porter(porting::SourceScope(*source), nested.m_context, porting::DestinationStock({protectedZone.get()}));
            const auto parentPort = porter.Port<IW3::AssetFx>("fx/own_parent");
            if (!parentPort)
                FAIL(parentPort.error());
            const auto childName = porter.DestinationNameOf(IW3::ASSET_TYPE_FX, "fx/stock_child");
            REQUIRE(childName);
            CHECK(childName->starts_with("porting_iw3_"));
            CHECK(!nested.m_zone->m_pools.GetAsset<IW4::AssetFx>("fx/stock_child"));
            const auto* child = nested.m_zone->m_pools.GetAsset<IW4::AssetFx>(*childName);
            REQUIRE(child);
            const auto& converted = *static_cast<IW4::FxEffectDef*>((*parentPort)->m_ptr);
            REQUIRE(converted.elemDefs[0].effectOnDeath.name);
            CHECK(std::string(converted.elemDefs[0].effectOnDeath.name) == *childName);
            CHECK(std::string(protectedZone->m_pools.GetAsset<IW4::AssetFx>("fx/stock_child")->Asset()->name) == "fx/stock_child");
        }

        Destination destination(GameId::IW4, "FxCollisionRules");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ComparisonStock({protectedZone.get()}));
        CHECK(porter.Port<IW3::AssetFx>("fx/own_parent"));
        CHECK(porter.Port<IW3::AssetFx>("fx/stock_name"));
    }

    struct StockMaterials
    {
        std::unique_ptr<Zone> m_common;
        std::unique_ptr<Zone> m_code;
        std::unique_ptr<Zone> m_iw4_code;
        std::unique_ptr<Zone> m_iw4_common;
        std::unique_ptr<ISearchPath> m_resources;
    };

    StockMaterials LoadIw3Stock()
    {
        StockMaterials stock;
        stock.m_common = stock_material_test::LoadZone("OAT_IW3_PATH", "common_mp");
        stock.m_code = stock_material_test::LoadZone("OAT_IW3_PATH", "code_post_gfx_mp");
        stock.m_iw4_code = stock_material_test::LoadZone("OAT_IW4_PATH", "code_post_gfx_mp");
        stock.m_iw4_common = stock_material_test::LoadZone("OAT_IW4_PATH", "common_mp");
        stock.m_resources = stock_test::LoadResources(std::filesystem::path(std::getenv("OAT_IW3_PATH")) / "main");
        return stock;
    }

    TEST_CASE("IW3 sprites, trails and decals keep their visuals in IW4", "[porting][iw3][iw4][fx][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        using Game = FxGame<IW3::FxEffectDef>;
        const auto stock = LoadIw3Stock();
        auto source = CreateSourceZone(GameId::IW3, "FxVisuals");
        auto& memory = source->Memory();
        std::map<std::string, IW3::Material*> materials;
        std::vector<XAssetInfoGeneric*> dependencies;
        for (const auto& [stockName, name] : std::vector<std::pair<std::string, std::string>>{
                 {"gfx_dirt_splash",  "gfx_fx_a"         },
                 {"gfx_jet_flame",    "gfx_fx_b"         },
                 {"gfx_mud_splash02", "gfx_fx_model_mark"},
                 {"gfx_mud_splash02", "gfx_fx_world_mark"},
        })
        {
            materials[name] = stock_material_test::CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *stock.m_common, stockName, name);
            dependencies.emplace_back(source->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, name));
        }

        auto single = MakeElem<IW3::FxEffectDef>(*source, Game::SPRITE, 1);
        single.visualCount = 1;
        single.visuals.instance.material = materials["gfx_fx_a"];
        auto several = MakeElem<IW3::FxEffectDef>(*source, Game::ORIENTED, 2);
        several.visualCount = 3;
        several.visuals.array = memory.Alloc<IW3::FxElemVisuals>(3);
        several.visuals.array[0].material = materials["gfx_fx_b"];
        several.visuals.array[1].material = materials["gfx_fx_a"];
        several.visuals.array[2].material = materials["gfx_fx_b"];

        auto trail = MakeElem<IW3::FxEffectDef>(*source, Game::TRAIL, 3);
        trail.visualCount = 1;
        trail.visuals.instance.material = materials["gfx_fx_b"];
        trail.trailDef = memory.Alloc<IW3::FxTrailDef>();
        trail.trailDef->scrollTimeMsec = 250;
        trail.trailDef->repeatDist = 48;
        trail.trailDef->splitDist = 20;
        trail.trailDef->vertCount = 3;
        trail.trailDef->verts = memory.Alloc<IW3::FxTrailVertex>(3);
        for (auto v = 0; v < 3; v++)
            trail.trailDef->verts[v] = {
                {static_cast<float>(v) - 1.0f, 0.5f * static_cast<float>(v)},
                {0.0f,                         1.0f                        },
                0.5f * static_cast<float>(v)
            };
        trail.trailDef->indCount = 4;
        trail.trailDef->inds = memory.Alloc<std::uint16_t>(4);
        for (const auto [i, index] : std::vector<std::pair<int, std::uint16_t>>{
                 {0, 0},
                 {1, 1},
                 {2, 1},
                 {3, 2}
        })
            trail.trailDef->inds[i] = index;

        auto decal = MakeElem<IW3::FxEffectDef>(*source, Game::DECAL, 4);
        decal.visualCount = 2;
        decal.visuals.markArray = memory.Alloc<IW3::FxElemMarkVisuals>(2);
        decal.visuals.markArray[0].materials[0] = materials["gfx_fx_model_mark"];
        decal.visuals.markArray[0].materials[1] = materials["gfx_fx_world_mark"];
        decal.visuals.markArray[1].materials[0] = materials["gfx_fx_world_mark"];
        decal.visuals.markArray[1].materials[1] = materials["gfx_fx_model_mark"];

        AddEffect<IW3::FxEffectDef>(*source, "fx/visuals", {single, several}, {trail}, {}, dependencies);
        AddEffect<IW3::FxEffectDef>(*source, "fx/decal", {}, {}, {decal}, dependencies);
        auto other = MakeElem<IW3::FxEffectDef>(*source, Game::TAIL, 5);
        other.visualCount = 1;
        other.visuals.instance.material = materials["gfx_fx_a"];
        AddEffect<IW3::FxEffectDef>(*source, "fx/shares_material", {}, {other}, {}, {dependencies[0]});

        Destination destination(GameId::IW4, "FxVisualsOut");
        {
            const porting::SourceScope scope(*source, {stock.m_common.get(), stock.m_code.get()}, stock.m_resources.get());
            porting::AssetPorter porter(scope, destination.m_context, ComparisonStock({stock.m_iw4_code.get(), stock.m_iw4_common.get()}));
            for (const auto* name : {"fx/visuals", "fx/shares_material"})
            {
                CAPTURE(name);
                const auto ported = porter.Port<IW3::AssetFx>(name);
                if (!ported)
                    FAIL(ported.error());
            }
            porter.Complete();
        }
        {
            Destination refused(GameId::IW4, "FxDecalOut");
            const porting::SourceScope scope(*source, {stock.m_common.get(), stock.m_code.get()}, stock.m_resources.get());
            porting::AssetPorter porter(scope, refused.m_context, ComparisonStock({stock.m_iw4_code.get(), stock.m_iw4_common.get()}));
            const auto ported = porter.Port<IW3::AssetFx>("fx/decal");
            REQUIRE(!ported);
            CHECK(ported.error().contains(R"(its material "gfx_fx_model_mark" can't be ported)"));
            CHECK(ported.error().contains(
                R"(its IW4 sort 13 is one at which IW4 draws only materials with a lit technique, and its technique set "effect_blend_nofog" has no one)"));
        }
        const auto loaded = WriteAndLoad(destination);
        const auto& effect = EffectIn<IW3::FxEffectDef>(*loaded, "fx/visuals");
        const auto name = [](const IW4::Material* material)
        {
            REQUIRE(material);
            return std::string(material->info.name);
        };
        CHECK(name(effect.elemDefs[0].visuals.instance.material) == "gfx_fx_a");
        REQUIRE(effect.elemDefs[1].visualCount == 3);
        CHECK(name(effect.elemDefs[1].visuals.array[0].material) == "gfx_fx_b");
        CHECK(name(effect.elemDefs[1].visuals.array[1].material) == "gfx_fx_a");
        CHECK(name(effect.elemDefs[1].visuals.array[2].material) == "gfx_fx_b");
        CHECK(effect.elemDefs[1].visuals.array[0].material == effect.elemDefs[1].visuals.array[2].material);
        CHECK(effect.elemDefs[0].visuals.instance.material == effect.elemDefs[1].visuals.array[1].material);
        CHECK(EffectIn<IW3::FxEffectDef>(*loaded, "fx/shares_material").elemDefs[0].visuals.instance.material == effect.elemDefs[0].visuals.instance.material);

        const auto& trailElem = effect.elemDefs[2];
        CHECK(trailElem.elemType == FxGame<IW4::FxEffectDef>::TRAIL);
        const auto* trailDef = trailElem.extended.trailDef;
        REQUIRE(trailDef);
        CHECK(trailDef->scrollTimeMsec == 250);
        CHECK(trailDef->repeatDist == 48);
        CHECK(trailDef->invSplitDist == static_cast<float>(1.0 / 20.0));
        CHECK(trailDef->invSplitArcDist == 0.0f);
        CHECK(trailDef->invSplitTime == 0.0f);
        REQUIRE(trailDef->vertCount == 3);
        CHECK(std::memcmp(trailDef->verts, trail.trailDef->verts, 3 * sizeof(IW3::FxTrailVertex)) == 0);
        REQUIRE(trailDef->indCount == 4);
        CHECK(std::memcmp(trailDef->inds, trail.trailDef->inds, 4 * sizeof(std::uint16_t)) == 0);

        CHECK(effect.elemDefCountEmission == 0);

        auto materialCount = 0;
        for (const auto* asset : loaded->m_pools)
            materialCount += asset->m_type == IW4::ASSET_TYPE_MATERIAL && asset->m_name.starts_with("gfx_fx_") ? 1 : 0;
        CHECK(materialCount == 2);
    }

    TEST_CASE("Effect dependencies the destination namespace holds take private names while the effect keeps its own",
              "[porting][iw3][iw4][fx][namespace][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        using Game = FxGame<IW3::FxEffectDef>;
        const auto stock = LoadIw3Stock();
        auto source = CreateSourceZone(GameId::IW3, "FxPrivate");
        auto* material =
            stock_material_test::CopyMaterial<IW3::AssetMaterial>(*source, IW3::ASSET_TYPE_MATERIAL, *stock.m_common, "gfx_dirt_splash", "gfx_dirt_splash");
        auto sprite = MakeElem<IW3::FxEffectDef>(*source, Game::SPRITE, 1);
        sprite.visualCount = 1;
        sprite.visuals.instance.material = material;
        AddEffect<IW3::FxEffectDef>(*source, "fx/private_material", {}, {sprite}, {}, {source->m_pools.GetAsset(IW3::ASSET_TYPE_MATERIAL, "gfx_dirt_splash")});

        Destination destination(GameId::IW4, "FxPrivateOut");
        {
            const porting::SourceScope scope(*source, {stock.m_common.get(), stock.m_code.get()}, stock.m_resources.get());
            porting::AssetPorter porter(scope, destination.m_context, porting::DestinationStock({stock.m_iw4_code.get(), stock.m_iw4_common.get()}));
            const auto ported = porter.Port<IW3::AssetFx>("fx/private_material");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }
        const auto loaded = WriteAndLoad(destination);
        const auto* visual = EffectIn<IW3::FxEffectDef>(*loaded, "fx/private_material").elemDefs[0].visuals.instance.material;
        REQUIRE(visual);
        const std::string privateName = visual->info.name;
        CHECK(privateName != "gfx_dirt_splash");
        CHECK(loaded->m_pools.GetAsset(IW4::ASSET_TYPE_MATERIAL, privateName));
        CHECK(!loaded->m_pools.GetAsset(IW4::ASSET_TYPE_MATERIAL, "gfx_dirt_splash"));
    }

    struct StockCandidate
    {
        std::string m_name;
        int m_effects;
    };

    template<typename Effect_t>
    void CheckStockCandidates(const std::string& zoneName, const std::vector<StockCandidate>& candidates, const std::vector<std::string>& sounds = {})
    {
        using Game = FxGame<Effect_t>;
        using OtherGame = FxGame<Other<Effect_t>>;
        const auto sourceZone = stock_material_test::LoadZone(Game::STOCK_VARIABLE, zoneName);
        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> dependencies;
        for (const auto& dependency : stock_test::DependencyZones(zoneName))
            dependencies.emplace_back(dependencyZones.emplace_back(stock_material_test::LoadZone(Game::STOCK_VARIABLE, dependency)).get());
        const auto destinationCode = stock_material_test::LoadZone(OtherGame::STOCK_VARIABLE, "code_post_gfx_mp");
        const auto destinationCommon = stock_material_test::LoadZone(OtherGame::STOCK_VARIABLE, "common_mp");
        const auto resources = stock_test::LoadResources(std::filesystem::path(std::getenv(Game::STOCK_VARIABLE)) / "main");

        std::set<std::string> playedSounds;
        for (const auto& candidate : candidates)
        {
            CAPTURE(candidate.m_name);
            Destination destination(OtherGame::GAME, "FxStock", true);
            std::size_t converted = 0;
            {
                const porting::SourceScope scope(*sourceZone, dependencies, resources.get());
                porting::AssetPorter porter(scope, destination.m_context, ComparisonStock({destinationCode.get(), destinationCommon.get()}));
                const auto ported = porter.Port<typename Game::Asset>(candidate.m_name);
                if (!ported)
                    FAIL(ported.error());
                porter.Complete();
                for (const auto* asset : destination.m_zone->m_pools)
                    converted += asset->m_type == OtherGame::FX ? 1u : 0u;
            }
            CHECK(converted == static_cast<std::size_t>(candidate.m_effects));

            const auto loaded = WriteAndLoad(destination);
            const auto* sourceInfo = sourceZone->m_pools.template GetAsset<typename Game::Asset>(candidate.m_name);
            REQUIRE(sourceInfo);
            const auto& original = *sourceInfo->Asset();
            const auto& effect = EffectIn<Effect_t>(*loaded, candidate.m_name);
            CHECK(effect.elemDefCountLooping == original.elemDefCountLooping);
            CHECK(effect.elemDefCountOneShot == original.elemDefCountOneShot);
            CHECK(effect.elemDefCountEmission == original.elemDefCountEmission);
            CHECK(effect.msecLoopingLife == original.msecLoopingLife);
            const auto count = original.elemDefCountLooping + original.elemDefCountOneShot + original.elemDefCountEmission;
            for (auto i = 0; i < count; i++)
            {
                CAPTURE(i);
                const auto& from = original.elemDefs[i];
                const auto& to = effect.elemDefs[i];
                CHECK(to.elemType == Equivalent<Effect_t>(from.elemType));
                CHECK(to.visualCount == from.visualCount);
                CheckRangesKept(from, to);
                CheckSamplesKept(from, to, IsLight<Effect_t>(from.elemType));
                for (const auto& [a, b] : {
                         std::pair{&from.effectOnImpact, &to.effectOnImpact},
                         std::pair{&from.effectOnDeath,  &to.effectOnDeath },
                         std::pair{&from.effectEmitted,  &to.effectEmitted }
                })
                {
                    CHECK((a->name == nullptr) == (b->name == nullptr));
                    if (a->name && b->name)
                    {
                        CHECK(std::string(b->name) == porting::iw3_iw4::StripReferencePrefix(a->name));
                        CHECK(loaded->m_pools.GetAsset(OtherGame::FX, b->name));
                    }
                }
            }
            for (const auto* asset : loaded->m_pools.template PoolAssets<typename OtherGame::Asset>())
            {
                const auto& loadedEffect = *asset->Asset();
                for (auto i = 0; i < loadedEffect.elemDefCountLooping + loadedEffect.elemDefCountOneShot + loadedEffect.elemDefCountEmission; i++)
                {
                    const auto& elem = loadedEffect.elemDefs[i];
                    if (elem.elemType != OtherGame::SOUND)
                        continue;
                    const std::string alias = elem.visuals.instance.soundName;
                    CAPTURE(alias);
                    CHECK(loaded->m_pools.GetAsset(OtherGame::SOUND_TYPE, alias));
                    playedSounds.emplace(alias);
                }
            }
        }

        for (const auto& sound : sounds)
        {
            CAPTURE(sound);
            CHECK(playedSounds.contains(sound));
        }
    }

    TEST_CASE("Representative stock IW3 effects port to IW4 and load again", "[porting][iw3][iw4][fx][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        CheckStockCandidates<IW3::FxEffectDef>("common_mp",
                                               {
                                                   {"impacts/exit_tracer",       1},
                                                   {"impacts/20mm_water_impact", 1},
                                                   {"impacts/decal_mudsplash",   1},
                                                   {"impacts/large_brick",       3},
        });
        CheckStockCandidates<IW3::FxEffectDef>("mp_citystreets",
                                               {
                                                   {"fire/flame_small_em",   1},
                                                   {"props/barrel_fire_top", 1},
        });
    }

    TEST_CASE("Representative stock IW4 effects port to IW3 and load again", "[porting][iw4][iw3][fx][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        CheckStockCandidates<IW4::FxEffectDef>("common_mp",
                                               {
                                                   {"impacts/footstep_dust",  1},
                                                   {"impacts/footstep_water", 1},
        });
        CheckStockCandidates<IW4::FxEffectDef>("mp_brecourt",
                                               {
                                                   {"props/cardboardbox01_snacks_exp", 11},
                                                   {"props/me_citrus_box1_opened_exp", 1 },
        },
                                               {"exp_cardboard_box", "exp_fruit_box"});
    }
} // namespace

namespace
{
    using IW3Game = FxGame<IW3::FxEffectDef>;
    using IW4Game = FxGame<IW4::FxEffectDef>;

    struct EquivalenceZones
    {
        std::unique_ptr<Zone> m_source = CreateSourceZone(GameId::IW3, "FxEquivalenceSource");
        std::unique_ptr<Zone> m_stock = CreateSourceZone(GameId::IW4, "FxEquivalenceStock");

        void Both(const std::string& name, const int seed, const std::vector<std::string>& children = {}, const std::vector<std::string>& stockChildren = {})
        {
            auto source = MakeElem<IW3::FxEffectDef>(*m_source, IW3Game::OMNI, seed);
            auto stock = MakeElem<IW4::FxEffectDef>(*m_stock, IW4Game::OMNI, seed);
            const auto& named = stockChildren.empty() ? children : stockChildren;
            if (!children.empty())
            {
                SetReference<IW3::FxEffectDef>(*m_source, source.effectOnDeath, children[0]);
                SetReference<IW4::FxEffectDef>(*m_stock, stock.effectOnDeath, named[0]);
            }
            if (children.size() > 1u)
            {
                SetReference<IW3::FxEffectDef>(*m_source, source.effectOnImpact, children[1]);
                SetReference<IW4::FxEffectDef>(*m_stock, stock.effectOnImpact, named[1]);
            }
            AddEffect<IW3::FxEffectDef>(*m_source, name, {}, {source});
            auto* added = AddEffect<IW4::FxEffectDef>(*m_stock, name, {}, {stock});
            added->totalSize = 12345;
        }

        void SourceOnly(const std::string& name, const int seed, const std::vector<std::string>& children = {})
        {
            auto source = MakeElem<IW3::FxEffectDef>(*m_source, IW3Game::OMNI, seed);
            if (!children.empty())
                SetReference<IW3::FxEffectDef>(*m_source, source.effectOnDeath, children[0]);
            if (children.size() > 1u)
                SetReference<IW3::FxEffectDef>(*m_source, source.effectOnImpact, children[1]);
            AddEffect<IW3::FxEffectDef>(*m_source, name, {}, {source});
        }

        porting::DestinationStock Stock() const
        {
            return porting::DestinationStock({m_stock.get()});
        }
    };

    TEST_CASE("A stock effect equivalent after conversion is used in place of a copy", "[porting][iw3][iw4][fx][equivalence]")
    {
        EquivalenceZones zones;
        zones.Both("fx/equal_child", 3);
        zones.Both("fx/equal", 1, {"fx/equal_child"});

        Destination destination(GameId::IW4, "FxEquivalent");
        {
            porting::AssetPorter porter(porting::SourceScope(*zones.m_source), destination.m_context, zones.Stock());
            const auto ported = porter.Port<IW3::AssetFx>("fx/equal");
            if (!ported)
                FAIL(ported.error());
            CHECK((*ported)->IsReference());
            CHECK((*ported)->m_name == ",fx/equal");
            porter.Complete();
        }
        const auto* asset = destination.m_zone->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, "fx/equal");
        REQUIRE(asset);
        CHECK(asset->IsReference());
        CHECK(destination.m_zone->m_pools.GetAsset(IW4::ASSET_TYPE_FX, "fx/equal_child") == nullptr);
        CHECK(zones.m_stock->m_pools.GetAsset<IW4::AssetFx>("fx/equal")->Asset()->totalSize == 12345);
    }

    TEST_CASE("Stock effects whose authored data or dependencies differ are not equivalent", "[porting][iw3][iw4][fx][equivalence]")
    {
        {
            EquivalenceZones zones;
            zones.Both("fx/sampled", 1);
            zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/sampled")->Asset()->elemDefs[0].velSamples[1].local.velocity.base[0] += 1.0f;
            const auto error = PortError<IW3::FxEffectDef>(*zones.m_source, "fx/sampled", zones.Stock());
            CHECK(error.contains("which the destination namespace loads under that name, and IW4 fx \"fx/sampled\""));
            CHECK(error.contains("can't be used: element 0: its velocity sample 1 differs in value 0"));
        }
        {
            EquivalenceZones zones;
            zones.Both("fx/child", 2);
            zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/child")->Asset()->elemDefs[0].gravity.base = 9.0f;
            zones.Both("fx/same_looking", 1, {"fx/child"});
            const auto error = PortError<IW3::FxEffectDef>(*zones.m_source, "fx/same_looking", zones.Stock());
            CHECK(error.contains(R"(can't be used: element 0: its effect "fx/child": element 0: its spawning, ranges or atlas differ at byte )"));
        }
        {
            EquivalenceZones zones;
            zones.Both("fx/a_child", 2);
            zones.Both("fx/b_child", 2);
            zones.Both("fx/renamed_child", 1, {"fx/a_child"}, {"fx/b_child"});
            const auto error = PortError<IW3::FxEffectDef>(*zones.m_source, "fx/renamed_child", zones.Stock());
            CHECK(error.contains(R"(its effect "fx/a_child" is not the stock's "fx/b_child")"));
        }
    }

    std::map<std::string, std::string> PortPrivateGraph(EquivalenceZones& zones, const std::vector<std::string>& roots, Destination& destination)
    {
        std::map<std::string, std::string> names;
        porting::AssetPorter porter(porting::SourceScope(*zones.m_source), destination.m_context, zones.Stock());
        const auto mapping = porter.PortPrivate<IW3::AssetFx>(roots);
        if (!mapping)
            FAIL(mapping.error());
        for (const auto& [source, destinationName] : *mapping)
        {
            names.emplace(source, destinationName);
            CHECK(porter.DestinationNameOf(IW3::ASSET_TYPE_FX, source) == destinationName);
        }
        porter.Complete();
        return names;
    }

    void MakeSharedGraph(EquivalenceZones& zones)
    {
        zones.Both("fx/root_a", 1, {"fx/shared", "fx/equal_leaf"});
        zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/root_a")->Asset()->elemDefs[0].gravity.base = 1.5f;
        zones.Both("fx/root_b", 2, {"fx/shared"});
        zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/root_b")->Asset()->elemDefs[0].gravity.base = 2.5f;
        zones.Both("fx/shared", 3, {"fx/public_leaf"});
        zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/shared")->Asset()->elemDefs[0].gravity.base = 3.5f;
        zones.Both("fx/equal_leaf", 4);
        zones.SourceOnly("fx/public_leaf", 5);
    }

    TEST_CASE("Private effect graphs share children and keep their identities in any root order", "[porting][iw3][iw4][fx][private]")
    {
        std::map<std::string, std::string> first;
        std::map<std::string, std::string> second;
        std::unique_ptr<Zone> loaded;
        Destination forward(GameId::IW4, "FxPrivateForward");
        Destination backward(GameId::IW4, "FxPrivateBackward");
        {
            EquivalenceZones zones;
            MakeSharedGraph(zones);
            first = PortPrivateGraph(zones, {"fx/root_a", "fx/root_b"}, forward);
            second = PortPrivateGraph(zones, {"fx/root_b", "fx/root_a"}, backward);
            CHECK(zones.m_stock->m_pools.GetAsset<IW4::AssetFx>("fx/root_a")->Asset()->totalSize == 12345);
        }
        CHECK(first == second);
        REQUIRE(first.size() == 5u);
        for (const auto* name : {"fx/root_a", "fx/root_b", "fx/shared"})
        {
            CAPTURE(name);
            CHECK(first.at(name).starts_with("porting_iw3_"));
            CHECK(first.at(name).size() <= 63u);
        }
        CHECK(first.at("fx/equal_leaf") == "fx/equal_leaf");
        CHECK(first.at("fx/public_leaf") == "fx/public_leaf");

        loaded = WriteAndLoad(forward);
        const auto effect = [&loaded](const std::string& name) -> const IW4::FxEffectDef&
        {
            const auto* info = loaded->m_pools.GetAsset<IW4::AssetFx>(name);
            REQUIRE(info);
            REQUIRE(!info->IsReference());
            return *info->Asset();
        };
        CHECK(std::string(effect(first.at("fx/root_a")).elemDefs[0].effectOnDeath.name) == first.at("fx/shared"));
        CHECK(std::string(effect(first.at("fx/root_a")).elemDefs[0].effectOnImpact.name) == "fx/equal_leaf");
        CHECK(std::string(effect(first.at("fx/root_b")).elemDefs[0].effectOnDeath.name) == first.at("fx/shared"));
        CHECK(std::string(effect(first.at("fx/shared")).elemDefs[0].effectOnDeath.name) == "fx/public_leaf");
        CHECK(effect("fx/public_leaf").elemDefCountOneShot == 1);
        const auto* equalLeaf = loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, "fx/equal_leaf");
        REQUIRE(equalLeaf);
        CHECK(equalLeaf->IsReference());
        for (const auto* name : {"fx/root_a", "fx/root_b", "fx/shared"})
            CHECK(loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, name) == nullptr);
    }

    TEST_CASE("Ordinary requests still refuse stock names a private graph avoids", "[porting][iw3][iw4][fx][private]")
    {
        EquivalenceZones zones;
        MakeSharedGraph(zones);
        CHECK(PortError<IW3::FxEffectDef>(*zones.m_source, "fx/root_a", zones.Stock()).contains("which the destination namespace loads under that name"));
        CHECK(PortError<IW3::FxEffectDef>(*zones.m_source, "fx/shared", zones.Stock()).contains("which the destination namespace loads under that name"));
    }

    TEST_CASE("Private effect graphs still refuse cycles", "[porting][iw3][iw4][fx][private]")
    {
        EquivalenceZones zones;
        zones.Both("fx/loop_a", 1, {"fx/loop_b"});
        zones.SourceOnly("fx/loop_b", 2, {"fx/loop_a"});

        Destination destination(GameId::IW4, "FxPrivateCycle");
        porting::AssetPorter porter(porting::SourceScope(*zones.m_source), destination.m_context, zones.Stock());
        const auto mapping = porter.PortPrivate<IW3::AssetFx>({"fx/loop_a"});
        REQUIRE(!mapping);
        CHECK(mapping.error().contains(
            R"(its nested effects form a cycle, which neither engine is known to play safely: "fx/loop_a" -> "fx/loop_b" -> "fx/loop_a")"));
        CHECK(!destination.m_zone->IsValid());
    }

    TEST_CASE("A failure inside a private effect graph invalidates the zone", "[porting][iw3][iw4][fx][private]")
    {
        EquivalenceZones zones;
        zones.Both("fx/private_root", 1, {"fx/private_cloud"});
        zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/private_root")->Asset()->elemDefs[0].gravity.base = 1.5f;
        zones.Both("fx/private_cloud", 2);
        zones.m_source->m_pools.GetAsset<IW3::AssetFx>("fx/private_cloud")->Asset()->elemDefs[0].elemType = 11;

        Destination destination(GameId::IW4, "FxPrivateFailure");
        porting::AssetPorter porter(porting::SourceScope(*zones.m_source), destination.m_context, zones.Stock());
        const auto mapping = porter.PortPrivate<IW3::AssetFx>({"fx/private_root"});
        REQUIRE(!mapping);
        CHECK(mapping.error().contains("its element type 11 is not one of the game's"));
        CHECK(mapping.error().contains(R"(its death effect "fx/private_cloud" can't be ported)"));
        CHECK(!destination.m_zone->IsValid());
        CHECK(mapping.error().ends_with(destination.m_zone->InvalidationReason()));
        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }
} // namespace
