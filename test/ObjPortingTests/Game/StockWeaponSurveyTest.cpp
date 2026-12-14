#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/WeaponDependencies.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace porting_test;
using namespace stock_test;

namespace
{
    const std::vector<std::string> IW3_WEAPON_ZONES{
        "ac130",        "aftermath",   "airlift",          "airplane",         "ambush",          "armada",        "blackout",  "bog_a",
        "bog_b",        "cargoship",   "code_post_gfx",    "common",           "common_mp",       "coup",          "hunted",    "icbm",
        "jeepride",     "killhouse",   "launchfacility_a", "launchfacility_b", "mp_backlot",      "mp_carentan",   "mp_convoy", "mp_farm",
        "mp_overgrown", "mp_pipeline", "scoutsniper",      "sniperescape",     "village_assault", "village_defend"};
    const std::vector<std::string> IW4_WEAPON_ZONES{"af_caves",
                                                    "af_chase",
                                                    "airport",
                                                    "arcadia",
                                                    "boneyard",
                                                    "cliffhanger",
                                                    "code_post_gfx",
                                                    "co_hunted",
                                                    "common",
                                                    "common_mp",
                                                    "contingency",
                                                    "dcburning",
                                                    "dcemp",
                                                    "dc_whitehouse",
                                                    "ending",
                                                    "estate",
                                                    "favela",
                                                    "favela_escape",
                                                    "gulag",
                                                    "invasion",
                                                    "mp_brecourt",
                                                    "mp_checkpoint",
                                                    "mp_derail",
                                                    "mp_estate",
                                                    "mp_favela",
                                                    "mp_nightshift",
                                                    "mp_rundown",
                                                    "oilrig",
                                                    "patch_mp",
                                                    "roadkill",
                                                    "so_ac130_co_hunted",
                                                    "so_bridge",
                                                    "so_chopper_invasion",
                                                    "so_crossing_so_bridge",
                                                    "so_defense_invasion",
                                                    "so_defuse_favela_escape",
                                                    "so_demo_so_bridge",
                                                    "so_download_arcadia",
                                                    "so_escape_airport",
                                                    "so_ghillies",
                                                    "so_hidden_so_ghillies",
                                                    "so_intel_boneyard",
                                                    "so_juggernauts_favela",
                                                    "so_killspree_favela",
                                                    "so_killspree_invasion",
                                                    "so_rooftop_contingency",
                                                    "so_sabotage_cliffhanger",
                                                    "so_showers_gulag",
                                                    "so_snowrace1_cliffhanger",
                                                    "so_snowrace2_cliffhanger",
                                                    "so_takeover_estate",
                                                    "so_takeover_oilrig",
                                                    "trainer"};

    class Line
    {
    public:
        template<typename T> Line& operator()(const char* key, const T& value)
        {
            m_stream << '\t' << key << '=' << value;
            return *this;
        }

        Line& Float(const char* key, const float value)
        {
            m_stream << '\t' << key << '=' << std::format("{}", value) << '/' << std::format("{:08x}", std::bit_cast<uint32_t>(value));
            return *this;
        }

        Line& Text(const char* key, const char* value)
        {
            m_stream << '\t' << key << '=' << (value ? value : "(null)");
            return *this;
        }

        template<typename Sound_t> Line& Sound(const char* key, const Sound_t& sound)
        {
            return Text(key, sound.name ? sound.name->soundName : nullptr);
        }

        std::string m_text()
        {
            return m_stream.str();
        }

        std::ostringstream m_stream;
    };

    template<typename Def_t> void Common(Line& line, const Def_t& def)
    {
        line("weapType", def.weapType)("weapClass", def.weapClass)("inventoryType", def.inventoryType)("fireType", def.fireType);
        line("offhandClass", def.offhandClass)("stickiness", def.stickiness)("penetrateType", def.penetrateType);
        line("iAmmoIndex", def.iAmmoIndex)("iClipIndex", def.iClipIndex)("iSharedAmmoCapIndex", def.iSharedAmmoCapIndex);
        line("iUseHintStringIndex", def.iUseHintStringIndex)("dropHintStringIndex", def.dropHintStringIndex)("iDamageType", def.iDamageType);
        line.Float("fOOPos0", def.fOOPosAnimLength[0]).Float("fOOPos1", def.fOOPosAnimLength[1]);
        line.Float("fMinDamageRange", def.fMinDamageRange).Float("fMaxDamageRange", def.fMaxDamageRange);
        line.Float("fAdsViewScatterMin", def.fAdsViewScatterMin).Float("fAdsViewScatterMax", def.fAdsViewScatterMax);
        line.Float("fHipViewScatterMin", def.fHipViewScatterMin).Float("fHipViewScatterMax", def.fHipViewScatterMax);
        line("viewLastIsShell", def.viewLastShotEjectEffect == def.viewShellEjectEffect)("worldLastIsShell",
                                                                                         def.worldLastShotEjectEffect == def.worldShellEjectEffect);
        line("viewShell", def.viewShellEjectEffect != nullptr)("worldShell", def.worldShellEjectEffect != nullptr);
        line.Sound("raiseSound", def.raiseSound).Sound("putawaySound", def.putawaySound).Sound("pickupSound", def.pickupSound);
        line.Sound("ammoPickupSound", def.ammoPickupSound).Sound("emptyFireSound", def.emptyFireSound);
        line.Text("szAmmoName", def.szAmmoName).Text("szClipName", def.szClipName).Text("szSharedAmmoCapName", def.szSharedAmmoCapName);
        line.Text("szUseHintString", def.szUseHintString).Text("dropHintString", def.dropHintString);
        line.Text("aiVsAiAccuracyGraphName", def.aiVsAiAccuracyGraphName).Text("aiVsPlayerAccuracyGraphName", def.aiVsPlayerAccuracyGraphName);
        line("originalAiVsAiCount", def.originalAiVsAiAccuracyGraphKnotCount)("originalAiVsPlayerCount", def.originalAiVsPlayerAccuracyGraphKnotCount);
        auto values = 0;
        for (auto index = 0u; index < 16u; index++)
            values += def.notetrackSoundMapValues && def.notetrackSoundMapValues[index] ? 1 : 0;
        line("notetrackSoundMapValues", values);
        line("iProjectileSpeed", def.iProjectileSpeed);
    }

    template<typename Zone_t> fs::path ZoneDirectory(const char* variable)
    {
        const auto* root = std::getenv(variable);
        if (!root)
            SKIP(std::format("{} must be set", variable));
        return fs::path(root) / "zone" / "english";
    }

    std::pair<unsigned, unsigned> Shard()
    {
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            return {static_cast<unsigned>(std::stoul(text.substr(0, text.find('/')))), static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)))};
        }
        return {0u, 1u};
    }

    TEST_CASE("Stock IW3 weapon survey", "[.stock][porting][iw3][weapon][survey]")
    {
        const auto directory = ZoneDirectory<int>("OAT_IW3_PATH");
        const auto [shardIndex, shardCount] = Shard();
        for (auto zoneIndex = 0u; zoneIndex < IW3_WEAPON_ZONES.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto& zoneName = IW3_WEAPON_ZONES[zoneIndex];
            const auto zone = LoadStockZone(directory, zoneName);
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetWeapon>())
            {
                if (asset->IsReference())
                    continue;
                const auto& def = *asset->Asset();
                Line line;
                line("zone", zoneName)("name", asset->m_name)("impactType", def.impactType);
                Common(line, def);
                line("altWeaponIndex", def.altWeaponIndex).Text("szAltWeaponName", def.szAltWeaponName);
                line("iAdsTransInTime", def.iAdsTransInTime)("iAdsTransOutTime", def.iAdsTransOutTime);
                line("aiVsAiCount", def.aiVsAiAccuracyGraphKnotCount)("aiVsPlayerCount", def.aiVsPlayerAccuracyGraphKnotCount);
                line("aiVsAiSame", def.aiVsAiAccuracyGraphKnots == def.originalAiVsAiAccuracyGraphKnots);
                line("aiVsPlayerSame", def.aiVsPlayerAccuracyGraphKnots == def.originalAiVsPlayerAccuracyGraphKnots);
                std::cout << "WEAPON3" << line.m_text() << '\n';
            }
        }
        std::cout << std::flush;
    }

    TEST_CASE("Stock IW4 weapon survey", "[.stock][porting][iw4][weapon][survey]")
    {
        const auto directory = ZoneDirectory<int>("OAT_IW4_PATH");
        const auto [shardIndex, shardCount] = Shard();
        for (auto zoneIndex = 0u; zoneIndex < IW4_WEAPON_ZONES.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto& zoneName = IW4_WEAPON_ZONES[zoneIndex];
            const auto zone = LoadStockZone(directory, zoneName);
            std::map<const IW4::WeaponDef*, std::string> owners;
            std::map<const IW4::WeaponDef*, unsigned> users;
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
            {
                if (!asset->IsReference() && asset->Asset()->weapDef)
                {
                    owners.emplace(asset->Asset()->weapDef, asset->m_name);
                    users[asset->Asset()->weapDef]++;
                }
            }
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
            {
                if (asset->IsReference())
                    continue;
                const auto& complete = *asset->Asset();
                Line line;
                line("zone", zoneName)("name", asset->m_name)("impactType", complete.impactType);
                if (!complete.weapDef)
                {
                    std::cout << "WEAPON4" << line.m_text() << "\tdef=(null)\n";
                    continue;
                }
                const auto& def = *complete.weapDef;
                line("defOwner", owners[complete.weapDef])("defUsers", users[complete.weapDef]);
                line.Text("szInternalNameSame", std::strcmp(complete.szInternalName, asset->m_name.c_str()) == 0 ? "1" : "0");
                Common(line, def);
                line("altWeaponIndex", complete.altWeaponIndex).Text("szAltWeaponName", complete.szAltWeaponName);
                line("iAdsTransInTime", complete.iAdsTransInTime)("iAdsTransOutTime", complete.iAdsTransOutTime);
                line("aiVsAiCount", complete.aiVsAiAccuracyGraphKnotCount)("aiVsPlayerCount", complete.aiVsPlayerAccuracyGraphKnotCount);
                line("aiVsAiSame", complete.aiVsAiAccuracyGraphKnots == def.originalAiVsAiAccuracyGraphKnots);
                line("aiVsPlayerSame", complete.aiVsPlayerAccuracyGraphKnots == def.originalAiVsPlayerAccuracyGraphKnots);
                auto rumble = 0;
                for (auto index = 0u; index < 16u; index++)
                    rumble += def.notetrackRumbleMapValues && def.notetrackRumbleMapValues[index] ? 1 : 0;
                line("notetrackRumbleMapValues", rumble)("fireAnimLength", complete.fireAnimLength)("iFireTime", complete.iFireTime);
                line("hideTagsShared", complete.hideTags != nullptr)("szXAnims", complete.szXAnims != nullptr);
                line("rightHanded", def.szXAnimsRightHanded != nullptr)("leftHanded", def.szXAnimsLeftHanded != nullptr);
                line("tracerType", def.tracerType != nullptr)("physCollmap", def.physCollmap != nullptr);
                std::cout << "WEAPON4" << line.m_text() << '\n';
            }
        }
        std::cout << std::flush;
    }

    template<typename SourceDef_t, typename SourceWeapon_t>
    void SurveyWeaponDependencies(const GameId sourceGame, const GameId destinationGame, const char* sourceVariable, const char* destinationVariable)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));
        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");
        const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");

        std::vector<std::unique_ptr<Zone>> stock;
        std::vector<const Zone*> stockZones;
        for (const auto& name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationZoneDirectory, name)).get());
        if (destinationGame == GameId::IW4 && std::getenv("OAT_WEAPON_IW4X"))
        {
            auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
            if (!iw4x)
                FAIL(iw4x.error());
            stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
        }
        auto destinationStock = porting::DestinationStock(stockZones, destinationResources.get());
        if (destinationGame == GameId::IW4 && std::getenv("OAT_WEAPON_IW4X"))
            destinationStock = destinationStock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

        std::vector<std::string> zones;
        for (const auto& entry : fs::directory_iterator(sourceZoneDirectory))
        {
            const auto stem = entry.path().stem().string();
            if (entry.path().extension() == ".ff" && (stem == "common_mp" || stem.starts_with("mp_")) && !stem.ends_with("_load"))
                zones.emplace_back(stem);
        }
        std::ranges::sort(zones);

        const auto [shardIndex, shardCount] = Shard();
        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;
        for (auto zoneIndex = 0u; zoneIndex < zones.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto& zoneName = zones[zoneIndex];
            std::vector<const Zone*> dependencies;
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency)
                    dependency = LoadStockZone(sourceZoneDirectory, dependencyName);
                dependencies.emplace_back(dependency.get());
            }
            const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
            const auto scope = porting::SourceScope(*source, dependencies, resources.get()).WithEngineDefaults();
            const auto* game = IGame::GetGameById(sourceGame);
            std::map<std::pair<asset_type_t, std::string>, std::string> results;
            for (const auto* asset : source->m_pools.template PoolAssets<SourceWeapon_t>())
            {
                if (asset->IsReference())
                    continue;
                for (const auto& dependency : porting::iw3_iw4::WeaponDependencies<SourceDef_t>(*asset->Asset()))
                {
                    const auto key = std::make_pair(dependency.m_type, dependency.m_name);
                    auto found = results.find(key);
                    if (found == results.end())
                    {
                        std::string status;
                        if (dependency.m_type == static_cast<asset_type_t>(porting::iw3_iw4::WeaponDependencyGame<SourceDef_t>::PHYS_COLLMAP)
                            || dependency.m_type == static_cast<asset_type_t>(porting::iw3_iw4::WeaponDependencyGame<SourceDef_t>::TRACER))
                            status = "FAIL\tno converter";
                        else
                        {
                            Destination destination(destinationGame, zoneName + "_weapon", true);
                            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
                            std::string error;
                            if (std::getenv("OAT_WEAPON_PUBLIC")
                                && dependency.m_type != static_cast<asset_type_t>(porting::iw3_iw4::WeaponDependencyGame<SourceDef_t>::FX))
                            {
                                if (const auto result = porter.Port(dependency.m_type, dependency.m_name); !result)
                                    error = result.error();
                            }
                            else if (const auto mapping = porter.PortPrivate(dependency.m_type, {dependency.m_name}); !mapping)
                                error = mapping.error();
                            std::ranges::replace(error, '\n', ' ');
                            std::ranges::replace(error, '\t', ' ');
                            status = error.empty() ? "OK\t" : "FAIL\t" + error;
                        }
                        found = results.emplace(key, status).first;
                    }
                    std::cout << std::format("WEAPDEP\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                             zoneName,
                                             asset->m_name,
                                             dependency.m_field,
                                             game->GetAssetTypeName(dependency.m_type).value_or("unknown"),
                                             dependency.m_name,
                                             found->second);
                }
                std::cout << std::format("WEAPDONE\t{}\t{}\n", zoneName, asset->m_name);

                Destination destination(destinationGame, zoneName + "_weapon", true);
                porting::AssetPorter porter(scope, destination.m_context, destinationStock);
                const auto converted = porter.PortPrivate(SourceWeapon_t::EnumEntry, {asset->m_name});
                std::string requirements;
                for (const auto& requirement : porter.RuntimeRequirements())
                {
                    if (!requirements.empty())
                        requirements += ',';
                    requirements += std::format("{}:{}", porting::RuntimeCapabilityName(requirement.m_capability), requirement.m_asset_name);
                }
                std::string error = converted ? "" : converted.error();
                std::ranges::replace(error, '\n', ' ');
                std::ranges::replace(error, '\t', ' ');
                std::cout << std::format("WEAPCONV\t{}\t{}\t{}\t{}\t{}\n", zoneName, asset->m_name, converted ? "OK" : "FAIL", requirements, error);
            }
        }
        std::cout << std::flush;
    }

    TEST_CASE("Stock IW3 weapon dependencies survey", "[.stock][porting][iw3][iw4][weapon][survey]")
    {
        SurveyWeaponDependencies<IW3::WeaponDef, IW3::AssetWeapon>(GameId::IW3, GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH");
    }

    TEST_CASE("Stock IW4 weapon dependencies survey", "[.stock][porting][iw4][iw3][weapon][survey]")
    {
        SurveyWeaponDependencies<IW4::WeaponCompleteDef, IW4::AssetWeapon>(GameId::IW4, GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH");
    }
} // namespace
