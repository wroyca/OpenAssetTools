#include "Game/IW3ToIW4/World/WorldConversionIW3ToIW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace porting_test;

TEST_CASE("A world without its IW3 assets is refused and invalidates the destination", "[world]")
{
    const auto source = CreateSourceZone(GameId::IW3, "WorldMissingIW3");
    const auto stock = CreateSourceZone(GameId::IW4, "WorldMissingStock");
    Destination destination(GameId::IW4, "mp_iw3_missing");
    porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, porting::DestinationStock({stock.get()}));

    const auto world = porting::iw3_iw4::PortWorld(porter, *destination.m_zone, "mp_missing", "mp_iw3_missing");

    REQUIRE(!world);
    CHECK(world.error().find("maps/mp/mp_missing.d3dbsp") != std::string::npos);
    CHECK(!destination.m_zone->IsValid());
}

TEST_CASE("An empty zone fails every world presence check", "[world]")
{
    const auto zone = CreateSourceZone(GameId::IW4, "WorldEmptyIW4");

    const auto errors = porting::iw3_iw4::ValidateWorld(*zone, "mp_empty");

    REQUIRE(!errors.empty());
    CHECK(std::ranges::any_of(errors,
                              [](const std::string& error)
                              {
                                  return error.find("maps/mp/mp_empty.d3dbsp") != std::string::npos;
                              }));
}
