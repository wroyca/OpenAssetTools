#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/VehicleTransfer.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    constexpr auto GUNSHIP_FILE = "vehicles/vt_gunship";
    constexpr auto GUNSHIP_NAME = "vt_gunship";
    constexpr auto TURRET = "frag_grenade_mp";
    constexpr auto REFUSED_TURRET = "cobra_20mm_mp";

    std::string GunshipText(const std::string& turret)
    {
        return std::format("VEHICLEFILE\\type\\helicopter\\texureScroll\\1\\maxSpeed\\55\\accel\\18\\rotRate\\100\\turretWeapon\\{}\\turretHorizSpanLeft\\70"
                           "\\turretRotRate\\60",
                           turret);
    }

    XAssetInfoGeneric* AddIW3RawFile(Zone& zone, const std::string& name, const std::string& text)
    {
        auto& memory = zone.Memory();
        auto* file = memory.Alloc<IW3::RawFile>();
        file->name = memory.Dup(name.c_str());
        file->len = static_cast<int>(text.size());
        file->buffer = memory.Dup(text.c_str());
        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
    }

    TEST_CASE("IW3 vehicle keys a file leaves out take the zero IW3's parser starts from", "[porting][iw3][iw4][vehicle]")
    {
        const auto vehicle = porting::iw3_iw4::TranslateIw3Vehicle("VEHICLEFILE\\type\\tank\\texureScroll\\1");
        REQUIRE(vehicle);
        const auto& def = vehicle->m_def;
        CHECK(def.type == IW4::VEH_TANK);
        CHECK(def.topSpeed == 0.0f);
        CHECK(def.maxSteeringAngle == 0.0f);
        CHECK(def.bulletDamage == 0);
        CHECK(def.health == 99999);
        CHECK(def.vehPhysDef.steeringAxle == IW4::VEH_AXLE_ALL);
        CHECK(vehicle->m_turret_weapon.empty());
        for (const auto& sound : vehicle->m_sounds)
            CHECK(sound.empty());
    }

    TEST_CASE("IW3 vehicle files are recognized by their directory and header only", "[porting][iw3][iw4][vehicle]")
    {
        CHECK(porting::iw3_iw4::IsIw3VehicleFile("vehicles/a", "VEHICLEFILE\\type\\tank"));
        CHECK(porting::iw3_iw4::IsIw3VehicleFile("vehicles/a", "VEHICLEFILE"));
        CHECK(!porting::iw3_iw4::IsIw3VehicleFile("vehicles/a", "type tank"));
        CHECK(!porting::iw3_iw4::IsIw3VehicleFile("vehicles/a", "VEHICLEFILEX"));
        CHECK(!porting::iw3_iw4::IsIw3VehicleFile("vehicles/", "VEHICLEFILE"));
        CHECK(!porting::iw3_iw4::IsIw3VehicleFile("maps/a", "VEHICLEFILE\\type\\tank"));
        CHECK(porting::iw3_iw4::Iw3VehicleType("vehicles/humvee") == "humvee");
    }

    TEST_CASE("IW3 sound aliases blend only under the engine's rules", "[porting][iw3][iw4][vehicle]")
    {
        IW3::LoadedSound loadedA{"veh/a.wav", {}};
        IW3::LoadedSound loadedB{"veh/b.wav", {}};
        IW3::SoundFile fileA{IW3::SAT_LOADED, 1, {.loadSnd = &loadedA}};
        IW3::SoundFile fileA2{IW3::SAT_LOADED, 1, {.loadSnd = &loadedA}};
        IW3::SoundFile fileB{IW3::SAT_LOADED, 1, {.loadSnd = &loadedB}};
        IW3::SndCurve curve{"veh_curve", 2, {}};
        const auto alias = [&curve](const char* name, IW3::SoundFile* file)
        {
            IW3::snd_alias_t entry{};
            entry.aliasName = name;
            entry.soundFile = file;
            entry.volumeFalloffCurve = &curve;
            entry.flags = 0x1;
            entry.volMin = entry.volMax = 0.8f;
            entry.pitchMin = entry.pitchMax = 1.0f;
            return entry;
        };
        auto low = alias("veh_low", &fileA);
        auto high = alias("veh_high", &fileA2);
        IW3::snd_alias_list_t lowList{"veh_low", &low, 1};
        IW3::snd_alias_list_t highList{"veh_high", &high, 1};
        CHECK(!porting::iw3_iw4::Iw3SoundBlendRefusal(lowList, highList));

        const auto refusal = [&lowList, &highList]
        {
            const auto text = porting::iw3_iw4::Iw3SoundBlendRefusal(lowList, highList);
            return text.value_or("");
        };
        high.soundFile = &fileB;
        CHECK(refusal().contains("they don't use the same sound file"));
        high.soundFile = &fileA2;
        high.flags = 0x1 | 0x100;
        CHECK(refusal().contains("they don't use the same channel"));
        high.flags = 0x1;
        high.pitchMin = 0.9f;
        CHECK(refusal().contains("they loop and at least one of them has a random pitch"));
        high.pitchMin = 1.0f;
        high.startDelay = 5;
        CHECK(refusal().contains("they don't have the same start delay"));
        high.startDelay = 0;
        CHECK(!porting::iw3_iw4::Iw3SoundBlendRefusal(lowList, highList));
    }

    TEST_CASE("An IW3 vehicle and its conflicting turret weapon share one private weapon identity after the source zones are gone, and a refused turret weapon refuses the vehicle",
              "[porting][iw3][iw4][vehicle][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto iw4Zones = fs::path(iw4Root) / "zone" / "english";
        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            stockPointers.emplace_back(stockZones.emplace_back(LoadStockZone(iw4Zones, name)).get());
        auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockPointers));
        if (!iw4x)
            FAIL(iw4x.error());
        stockPointers.emplace_back(iw4x->get());
        const auto destinationStock = porting::DestinationStock(stockPointers).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());
        REQUIRE(stockZones[1]->m_pools.GetAsset<IW4::AssetWeapon>(TURRET));

        Destination destination(GameId::IW4, "vt_map", true);
        std::string weaponName;
        {
            const auto iw3Zones = fs::path(iw3Root) / "zone" / "english";
            const auto resources = LoadResources(fs::path(iw3Root) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones("common_mp"))
                dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw3Zones, name)).get());
            dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw3Zones, "common_mp")).get());
            auto map = CreateSourceZone(GameId::IW3, "vt_map");
            auto* vehicle = AddIW3RawFile(*map, GUNSHIP_FILE, GunshipText(TURRET));
            const porting::SourceScope scope(*map, dependencyPointers, resources.get());

            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            const auto weapon = porter.PortPrivate<IW3::AssetWeapon>({TURRET});
            if (!weapon)
                FAIL(weapon.error());
            weaponName = weapon->front().second;
            CHECK(weaponName != TURRET);
            const auto ported = porter.Port(*vehicle);
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* vehicle = loaded->m_pools.GetAsset<IW4::AssetVehicle>(GUNSHIP_NAME);
        REQUIRE(vehicle);
        const auto& def = *vehicle->Asset();
        CHECK(def.type == IW4::VEH_HELICOPTER);
        CHECK(def.maxSteeringAngle == 0.0f);
        CHECK(def.turretHorizSpanLeft == 70.0f);
        REQUIRE(def.turretWeapon);
        CHECK(std::string(def.turretWeapon->szInternalName) == weaponName);
        CHECK(std::string(def.turretWeaponName) == std::format("mp/{}", weaponName));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetWeapon>(weaponName));
        CHECK(!loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_WEAPON, TURRET));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetRawFile>(GUNSHIP_FILE) == nullptr);

        {
            const auto iw3Zones = fs::path(iw3Root) / "zone" / "english";
            const auto resources = LoadResources(fs::path(iw3Root) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones("common_mp"))
                dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw3Zones, name)).get());
            dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw3Zones, "common_mp")).get());
            auto map = CreateSourceZone(GameId::IW3, "vt_refused");
            auto* refused = AddIW3RawFile(*map, GUNSHIP_FILE, GunshipText(REFUSED_TURRET));
            const porting::SourceScope scope(*map, dependencyPointers, resources.get());

            Destination refusedDestination(GameId::IW4, "vt_refused", true);
            porting::AssetPorter porter(scope, refusedDestination.m_context, destinationStock);
            const auto ported = porter.Port(*refused);
            REQUIRE(!ported);
            CHECK(ported.error().contains(std::format(R"(its turret weapon "{}" could not be ported)", REFUSED_TURRET)));
            CHECK(ported.error().contains("its ammunition name is empty"));
            CHECK(!refusedDestination.m_zone->IsValid());
            CHECK(refusedDestination.m_zone->m_pools.GetAsset<IW4::AssetVehicle>(GUNSHIP_NAME) == nullptr);
        }
    }
} // namespace
