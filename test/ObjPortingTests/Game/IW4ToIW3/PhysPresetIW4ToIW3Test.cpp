#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace porting_test;

namespace
{
    TEST_CASE("IW4 phys preset with per surface sound aliases ports to IW3", "[porting][iw4][iw3][physpreset]")
    {
        auto source = CreateSourceZone(GameId::IW4, "PhysPresetIW4ToIW3Source");
        AddIW4PhysPreset(*source, "crate", 20.0f, "physics_wood", true);

        Destination destination(GameId::IW3, "PhysPresetIW4ToIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto ported = porter.Port<IW4::AssetPhysPreset>("crate");
        REQUIRE(ported);
        REQUIRE((*ported)->m_type == IW3::ASSET_TYPE_PHYSPRESET);

        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetPhysPreset>("crate");
        REQUIRE(loaded);

        const auto& preset = *loaded->Asset();
        CHECK(std::string(preset.name) == "crate");
        CHECK(preset.type == 0);
        CHECK(preset.mass == 20.0f);
        CHECK(preset.bounce == 0.25f);
        CHECK(preset.friction == 0.5f);
        CHECK(preset.bulletForceScale == 0.6f);
        CHECK(preset.explosiveForceScale == 0.18f);
        CHECK(std::string(preset.sndAliasPrefix) == "physics_wood");
        CHECK(preset.piecesSpreadFraction == 0.125f);
        CHECK(preset.piecesUpwardVelocity == 50.0f);
        CHECK(preset.tempDefaultToCylinder);
    }

    TEST_CASE("IW4 phys preset without sound alias prefix ports to IW3", "[porting][iw4][iw3][physpreset]")
    {
        auto source = CreateSourceZone(GameId::IW4, "PhysPresetNoPrefixIW4ToIW3Source");
        AddIW4PhysPreset(*source, "silent", 5.0f, "", false);

        Destination destination(GameId::IW3, "PhysPresetNoPrefixIW4ToIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        REQUIRE(porter.Port<IW4::AssetPhysPreset>("silent"));
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetPhysPreset>("silent");
        REQUIRE(loaded);
        CHECK(std::string(loaded->Asset()->sndAliasPrefix).empty());
    }

    TEST_CASE("IW4 phys preset playing the default alias on every surface ports to IW3 with that alias", "[porting][iw4][iw3][physpreset]")
    {
        auto source = CreateSourceZone(GameId::IW4, "PhysPresetDefaultAliasIW4ToIW3Source");
        AddIW4PhysPreset(*source, "barrel", 18.0f, "physics_metal", false);

        Destination destination(GameId::IW3, "PhysPresetDefaultAliasIW4ToIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(porter.Port<IW4::AssetPhysPreset>("barrel"));
        porter.Complete();
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetPhysPreset>("barrel");
        REQUIRE(loaded);
        CHECK(std::string(loaded->Asset()->sndAliasPrefix) == "physics_metal");
        CHECK(loadedZone->m_pools.GetAsset<IW3::AssetSound>("physics_metal_default"));
    }
} // namespace
