#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/PrimaryLightTransfer.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "Porting/ConversionPlan.h"
#include "PortingTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <vector>

using namespace porting_test;
using namespace image_test;

namespace
{
    constexpr auto FIXTURE_MAP = "mp_lights";
    constexpr auto FIXTURE_BSP = "maps/mp/mp_lights.d3dbsp";
    constexpr auto RENAMED_BSP = "maps/mp/mp_lights_iw3.d3dbsp";
    constexpr auto TYPE_NONE = 0;
    constexpr auto TYPE_SUN = 1;
    constexpr auto TYPE_SPOT = 2;
    constexpr auto TYPE_OMNI = 3;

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

    IW3::ComPrimaryLight Light(const int type, const char* defName, const float seed)
    {
        IW3::ComPrimaryLight light{};
        light.type = static_cast<decltype(light.type)>(type);
        if (type == TYPE_NONE)
            return light;

        light.color[0] = 0.5f + seed;
        light.color[1] = 0.25f + seed;
        light.color[2] = 1.75f;
        light.dir[0] = 0.0f;
        light.dir[1] = 0.6f;
        light.dir[2] = -0.8f;
        if (type == TYPE_SUN)
            return light;

        light.canUseShadowMap = 1;
        light.exponent = type == TYPE_SPOT ? 2 : 0;
        light.origin[0] = 128.0f * seed;
        light.origin[1] = -64.0f;
        light.origin[2] = 96.5f;
        light.radius = 300.0f + seed;
        light.cosHalfFovOuter = 0.5f;
        light.cosHalfFovInner = 0.866025f;
        light.cosHalfFovExpanded = 0.5f;
        light.rotationLimit = 1.0f;
        light.translationLimit = 0.0f;
        light.defName = defName;
        return light;
    }

    std::vector<IW3::ComPrimaryLight> FixtureLights()
    {
        return {
            Light(TYPE_NONE, nullptr, 0.0f),
            Light(TYPE_SUN, nullptr, 0.1f),
            Light(TYPE_SPOT, "light_spot_def", 1.0f),
            Light(TYPE_OMNI, "light_point_linear", 2.0f),
            Light(TYPE_SPOT, "light_spot_def", 3.0f),
            Light(TYPE_OMNI, "light_point_linear", 4.0f),
        };
    }

    IW3::ComWorld* AddComWorld(Zone& zone, const std::vector<IW3::ComPrimaryLight>& lights)
    {
        auto& memory = zone.Memory();
        auto* world = memory.Alloc<IW3::ComWorld>();
        world->name = memory.Dup(FIXTURE_BSP);
        world->isInUse = 1;
        world->primaryLightCount = static_cast<unsigned>(lights.size());
        world->primaryLights = lights.empty() ? nullptr : memory.Alloc<IW3::ComPrimaryLight>(lights.size());
        for (auto i = 0u; i < lights.size(); i++)
        {
            world->primaryLights[i] = lights[i];
            if (lights[i].defName)
                world->primaryLights[i].defName = memory.Dup(lights[i].defName);
        }
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_COMWORLD, FIXTURE_BSP, world, {}, {}, {});
        return world;
    }

    void AddGameWorld(Zone& zone)
    {
        auto& memory = zone.Memory();
        auto* world = memory.Alloc<IW3::GameWorldMp>();
        world->name = memory.Dup(FIXTURE_BSP);
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_GAMEWORLD_MP, FIXTURE_BSP, world, {}, {}, {});
    }

    void AddLightDefs(Zone& zone)
    {
        auto* spot = AddIW3Image(zone, "falloff_spot", Falloff(3));
        auto* linear = AddIW3Image(zone, "falloff_linear", Falloff(5));
        AddIW3LightDef(zone, "light_spot_def", spot, 1);
        AddIW3LightDef(zone, "light_point_linear", linear, 35);
    }

    std::unique_ptr<Zone> CreateStock()
    {
        auto stock = CreateSourceZone(GameId::IW4, "LightsStock");
        auto* image = AddIW4Image(*stock, "falloff_stock_linear", Falloff(11));
        AddIW4LightDef(*stock, "light_point_linear", image, 1);
        return stock;
    }

    bool SameLight(IW3::ComPrimaryLight expected, IW4::ComPrimaryLight actual)
    {
        static_assert(sizeof(expected) == sizeof(actual));
        expected.defName = nullptr;
        actual.defName = nullptr;
        return std::memcmp(&expected, &actual, sizeof(expected)) == 0;
    }

    std::string Refusal(const std::function<void(std::vector<IW3::ComPrimaryLight>&)>& change, const bool withDefinitions = true)
    {
        auto lights = FixtureLights();
        change(lights);
        auto source = CreateSourceZone(GameId::IW3, "LightsRefusedIW3");
        if (withDefinitions)
            AddLightDefs(*source);
        AddComWorld(*source, lights);
        const auto stock = CreateStock();
        Destination destination(GameId::IW4, "LightsRefusedIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
        const auto result = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
        REQUIRE(!result);
        CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP));
        return result.error();
    }

    TEST_CASE("IW3 primary lights and game worlds port to IW4", "[porting][iw3][iw4][comworld]")
    {
        const auto lights = FixtureLights();
        const auto stock = CreateStock();
        Destination destination(GameId::IW4, "LightsIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "LightsIW3");
            AddLightDefs(*source);
            AddComWorld(*source, lights);
            AddGameWorld(*source);

            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));
            REQUIRE(!porter.RenameMap(FIXTURE_MAP, "mp_lights_iw3"));
            const auto comWorld = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
            if (!comWorld)
                FAIL(comWorld.error());
            const auto gameWorld = porter.Port<IW3::AssetGameWorldMp>(FIXTURE_BSP);
            if (!gameWorld)
                FAIL(gameWorld.error());
            CHECK((*comWorld)->m_name == RENAMED_BSP);
            CHECK((*gameWorld)->m_name == RENAMED_BSP);
            CHECK(porter.RenameMap(FIXTURE_MAP, "mp_lights_late").has_value());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP));
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetGameWorldMp>(FIXTURE_BSP));

        const auto* comWorld = loaded->m_pools.GetAsset<IW4::AssetComWorld>(RENAMED_BSP);
        REQUIRE(comWorld);
        const auto& world = *comWorld->Asset();
        CHECK(std::string(world.name) == RENAMED_BSP);
        REQUIRE(world.primaryLightCount == lights.size());
        for (auto i = 0u; i < lights.size(); i++)
        {
            CAPTURE(i);
            CHECK(SameLight(lights[i], world.primaryLights[i]));
            CHECK((world.primaryLights[i].defName == nullptr) == (lights[i].defName == nullptr));
        }

        const std::string spotName = world.primaryLights[2].defName;
        const std::string linearName = world.primaryLights[3].defName;
        CHECK(spotName == "light_spot_def");
        CHECK(linearName != "light_point_linear");
        CHECK(linearName.starts_with("porting_iw3_"));
        CHECK(std::string(world.primaryLights[4].defName) == spotName);
        CHECK(std::string(world.primaryLights[5].defName) == linearName);

        for (const auto& [name, lmapLookupStart, spec] : {
                 std::tuple{spotName,   1,  Falloff(3)},
                 std::tuple{linearName, 35, Falloff(5)}
        })
        {
            CAPTURE(name);
            const auto* lightDef = loaded->m_pools.GetAsset<IW4::AssetLightDef>(name);
            REQUIRE(lightDef);
            CHECK(std::string(lightDef->Asset()->name) == name);
            CHECK(lightDef->Asset()->lmapLookupStart == lmapLookupStart);
            REQUIRE(lightDef->Asset()->attenuation.image);
            CheckIW4Image(*lightDef->Asset()->attenuation.image, spec);
        }
        CHECK(loaded->m_pools.GetAsset<IW4::AssetLightDef>(linearName)->Asset()->attenuation.image
              != loaded->m_pools.GetAsset<IW4::AssetLightDef>(spotName)->Asset()->attenuation.image);

        const auto* gameWorld = loaded->m_pools.GetAsset<IW4::AssetGameWorldMp>(RENAMED_BSP);
        REQUIRE(gameWorld);
        CHECK(std::string(gameWorld->Asset()->name) == RENAMED_BSP);
        REQUIRE(gameWorld->Asset()->g_glassData);
        const auto& glass = *gameWorld->Asset()->g_glassData;
        CHECK(glass.pieceCount == 0u);
        CHECK(glass.glassPieces == nullptr);
        CHECK(glass.glassNameCount == 0u);
        CHECK(glass.glassNames == nullptr);
        CHECK(glass.damageToWeaken == 0u);
        CHECK(glass.damageToDestroy == 0u);

        CHECK(!loaded->m_pools.GetAsset<IW4::AssetFxWorld>(FIXTURE_BSP));
        const auto* fxWorld = loaded->m_pools.GetAsset<IW4::AssetFxWorld>(RENAMED_BSP);
        REQUIRE(fxWorld);
        CHECK(std::string(fxWorld->Asset()->name) == RENAMED_BSP);
        IW4::FxGlassSystem empty;
        std::memset(&empty, 0, sizeof(empty));
        empty.firstFreePiece = 0xFFFFu;
        CHECK(std::memcmp(&fxWorld->Asset()->glassSys, &empty, sizeof(empty)) == 0);
    }

    TEST_CASE("The conversion plan and the primary lights agree on the private name of a light definition", "[porting][iw3][iw4][comworld][plan]")
    {
        auto source = CreateSourceZone(GameId::IW3, "LightsPlanIW3");
        AddLightDefs(*source);
        AddComWorld(*source, FixtureLights());
        const auto stock = CreateStock();
        const porting::SourceScope scope(*source);
        const porting::DestinationStock destinationStock({stock.get()});

        const auto plan = porting::ConversionPlan::Build(scope,
                                                         destinationStock,
                                                         {
                                                             {IW3::ASSET_TYPE_COMWORLD, FIXTURE_BSP, porting::PlanIdentity::MAP_OWNED}
        },
                                                         porting::PlanPolicy{.m_destination_game = GameId::IW4});
        REQUIRE(plan.Failures().empty());
        const auto* linear = source->m_pools.GetAsset(IW3::ASSET_TYPE_LIGHT_DEF, "light_point_linear");
        const auto* spot = source->m_pools.GetAsset(IW3::ASSET_TYPE_LIGHT_DEF, "light_spot_def");
        REQUIRE(linear);
        REQUIRE(spot);
        const auto* plannedLinear = plan.Find(*linear);
        const auto* plannedSpot = plan.Find(*spot);
        REQUIRE(plannedLinear);
        REQUIRE(plannedSpot);
        CHECK(plannedLinear->m_reached_by == porting::DependencyKind::NAMED);
        CHECK(plannedLinear->m_identity == porting::PlanIdentity::CONTROLLED);
        CHECK(plannedLinear->m_destination_name.starts_with("porting_iw3_"));
        CHECK(plannedSpot->m_identity == porting::PlanIdentity::PUBLIC);
        CHECK(plannedSpot->m_destination_name == "light_spot_def");

        SECTION("the planned name is the name the lights carry")
        {
            Destination destination(GameId::IW4, "LightsPlanIW4");
            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            porter.ExpectDestinationNames(*linear, {plannedLinear->m_destination_name});
            const auto comWorld = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
            if (!comWorld)
                FAIL(comWorld.error());
            const auto& world = *static_cast<IW4::ComWorld*>((*comWorld)->m_ptr);
            CHECK(std::string(world.primaryLights[3].defName) == plannedLinear->m_destination_name);
            CHECK(std::string(world.primaryLights[2].defName) == plannedSpot->m_destination_name);
            CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetLightDef>(plannedLinear->m_destination_name));
            CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetLightDef>("light_point_linear"));
        }

        SECTION("a port under another name is refused before it registers")
        {
            Destination destination(GameId::IW4, "LightsPlanMismatchIW4");
            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            porter.ExpectDestinationNames(*linear, {"porting_iw3_planned_elsewhere"});
            const auto comWorld = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
            REQUIRE(!comWorld);
            CHECK(comWorld.error().contains("the conversion plan gives it the destination names"));
            CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetLightDef>(plannedLinear->m_destination_name));
            CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP));
        }
    }

    TEST_CASE("IW3 primary lights without light definitions port to IW4", "[porting][iw3][iw4][comworld]")
    {
        const std::vector lights{Light(TYPE_NONE, nullptr, 0.0f), Light(TYPE_SUN, nullptr, 0.3f)};
        Destination destination(GameId::IW4, "SunOnlyIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "SunOnlyIW3");
            AddComWorld(*source, lights);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto result = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
            if (!result)
                FAIL(result.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* comWorld = loaded->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP);
        REQUIRE(comWorld);
        REQUIRE(comWorld->Asset()->primaryLightCount == 2u);
        CHECK(SameLight(lights[0], comWorld->Asset()->primaryLights[0]));
        CHECK(SameLight(lights[1], comWorld->Asset()->primaryLights[1]));
        CHECK(!comWorld->Asset()->primaryLights[1].defName);
        CHECK(loaded->m_pools.GetTotalAssetCount() == 1u);
    }

    TEST_CASE("IW3 primary lights at the IW4 limit port to IW4", "[porting][iw3][iw4][comworld]")
    {
        std::vector lights{Light(TYPE_NONE, nullptr, 0.0f), Light(TYPE_SUN, nullptr, 0.3f)};
        while (lights.size() < porting::iw3_iw4::MAX_PRIMARY_LIGHTS)
            lights.emplace_back(Light(lights.size() % 2 ? TYPE_SPOT : TYPE_OMNI, "light_spot_def", static_cast<float>(lights.size())));

        Destination destination(GameId::IW4, "ManyLightsIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "ManyLightsIW3");
            AddLightDefs(*source);
            AddComWorld(*source, lights);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto result = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
            if (!result)
                FAIL(result.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* comWorld = loaded->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP);
        REQUIRE(comWorld);
        REQUIRE(comWorld->Asset()->primaryLightCount == lights.size());
        auto mismatches = 0u;
        for (auto i = 0u; i < lights.size(); i++)
            mismatches += SameLight(lights[i], comWorld->Asset()->primaryLights[i]) ? 0u : 1u;
        CHECK(mismatches == 0u);
        CHECK(std::string(comWorld->Asset()->primaryLights[247].defName) == "light_spot_def");
    }

    TEST_CASE("IW3 primary lights that IW4 cannot represent are refused", "[porting][iw3][iw4][comworld]")
    {
        SECTION("no lights")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights.clear();
                      })
                      .contains("no primary lights"));
        }

        SECTION("more lights than IW4 holds")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          while (lights.size() <= porting::iw3_iw4::MAX_PRIMARY_LIGHTS)
                              lights.emplace_back(Light(TYPE_SPOT, "light_spot_def", 1.0f));
                      })
                      .contains("249 primary lights"));
        }

        SECTION("a light in place of the reserved light 0")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[0] = Light(TYPE_SUN, nullptr, 0.0f);
                      })
                      .contains("primary light 0 has type 1"));
        }

        SECTION("an empty light after light 0")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[3] = Light(TYPE_NONE, nullptr, 0.0f);
                      })
                      .contains("primary light 3 has type 0"));
        }

        SECTION("an unknown type")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[2].type = 4;
                      })
                      .contains("primary light 2 has type 4"));
        }

        SECTION("a sun after a local light")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[4] = Light(TYPE_SUN, nullptr, 0.0f);
                      })
                      .contains("primary light 4 is a sun after a local light"));
        }

        SECTION("a local light without a light definition")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[3].defName = nullptr;
                      })
                      .contains("primary light 3 of type 3 has no light definition"));
        }

        SECTION("a sun with a light definition")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[1].defName = "light_spot_def";
                      })
                      .contains("primary light 1 of type 1 names the light definition"));
        }

        SECTION("a parameter that is not finite")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[2].radius = std::numeric_limits<float>::quiet_NaN();
                      })
                      .contains("primary light 2 has a parameter that is not finite"));
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[5].origin[1] = std::numeric_limits<float>::infinity();
                      })
                      .contains("primary light 5 has a parameter that is not finite"));
        }

        SECTION("a cone cosine outside -1 to 1")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[2].cosHalfFovInner = 1.5f;
                      })
                      .contains("cone cosine 1.5"));
        }

        SECTION("a negative radius")
        {
            CHECK(Refusal(
                      [](auto& lights)
                      {
                          lights[4].radius = -1.0f;
                      })
                      .contains("negative radius"));
        }

        SECTION("a missing light definition")
        {
            const auto error = Refusal(
                [](auto& lights)
                {
                    lights[4].defName = "light_missing";
                });
            CHECK(error.contains(R"(the light definition "light_missing" of its primary light 4 could not be ported)"));
            CHECK(error.contains(R"(no zone of the source scope contains IW3 lightdef "light_missing")"));
        }

        SECTION("a light definition that cannot be ported")
        {
            auto source = CreateSourceZone(GameId::IW3, "LightsBadDefIW3");
            auto* image = AddIW3Image(*source, "falloff_spot", Falloff(3));
            AddIW3LightDef(*source, "light_spot_def", image, 0);
            AddIW3LightDef(*source, "light_point_linear", image, 35);
            AddComWorld(*source, FixtureLights());
            Destination destination(GameId::IW4, "LightsBadDefIW4");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto result = porter.Port<IW3::AssetComWorld>(FIXTURE_BSP);
            REQUIRE(!result);
            CHECK(result.error().contains(R"(the light definition "light_spot_def" of its primary light 2 could not be ported)"));
            CHECK(result.error().contains("lmapLookupStart 0"));
            CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetComWorld>(FIXTURE_BSP));
            CHECK(!destination.m_zone->m_pools.GetAsset<IW4::AssetLightDef>("light_spot_def"));
        }
    }
} // namespace
