#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace porting_test;

namespace
{
    TEST_CASE("IW3 phys preset ports to IW4", "[porting][iw3][iw4][physpreset]")
    {
        auto source = CreateSourceZone(GameId::IW3, "PhysPresetIW3ToIW4Source");
        AddIW3PhysPreset(*source, "barrel", 18.0f, "physics_metal");

        Destination destination(GameId::IW4, "PhysPresetIW3ToIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto ported = porter.Port<IW3::AssetPhysPreset>("barrel");
        REQUIRE(ported);
        REQUIRE((*ported)->m_type == IW4::ASSET_TYPE_PHYSPRESET);
        REQUIRE((*ported)->m_zone == destination.m_zone.get());

        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetPhysPreset>("barrel");
        REQUIRE(loaded);

        const auto& preset = *loaded->Asset();
        CHECK(std::string(preset.name) == "barrel");
        CHECK(preset.type == 0);
        CHECK(preset.mass == 18.0f);
        CHECK(preset.bounce == 0.25f);
        CHECK(preset.friction == 0.5f);
        CHECK(preset.bulletForceScale == 0.6f);
        CHECK(preset.explosiveForceScale == 0.18f);
        CHECK(std::string(preset.sndAliasPrefix) == "physics_metal");
        CHECK(preset.piecesSpreadFraction == 0.125f);
        CHECK(preset.piecesUpwardVelocity == 50.0f);
        CHECK(preset.tempDefaultToCylinder);
        CHECK(!preset.perSurfaceSndAlias);
        CHECK(loadedZone->m_pools.GetAsset<IW4::AssetSound>("physics_metal_default"));
    }

    TEST_CASE("IW3 phys preset without sound alias prefix ports to IW4", "[porting][iw3][iw4][physpreset]")
    {
        auto source = CreateSourceZone(GameId::IW3, "PhysPresetNoPrefixIW3ToIW4Source");
        AddIW3PhysPreset(*source, "silent", 5.0f, "");

        Destination destination(GameId::IW4, "PhysPresetNoPrefixIW3ToIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        REQUIRE(porter.Port<IW3::AssetPhysPreset>("silent"));
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetPhysPreset>("silent");
        REQUIRE(loaded);
        CHECK(std::string(loaded->Asset()->sndAliasPrefix).empty());
    }

    TEST_CASE("IW3 phys preset with null sound alias prefix fails to port", "[porting][iw3][iw4][physpreset]")
    {
        auto source = CreateSourceZone(GameId::IW3, "PhysPresetNullPrefixIW3ToIW4Source");
        AddIW3PhysPreset(*source, "broken", 5.0f, nullptr);

        Destination destination(GameId::IW4, "PhysPresetNullPrefixIW3ToIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto ported = porter.Port<IW3::AssetPhysPreset>("broken");
        REQUIRE(!ported);
        CHECK(ported.error().find("sndAliasPrefix") != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
    }
} // namespace
