#include "Game/IW3IW4/WeaponTransfer.h"

#include "Game/IW3/Weapon/WeaponStrings.h"
#include "Game/IW3IW4/ImpactTableTransfer.h"
#include "Game/IW3IW4/WeaponDependencies.h"
#include "Game/IW4/InfoString/EnumStrings.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <set>
#include <string>

using namespace porting::iw3_iw4;
using namespace stock_test;

namespace
{
    template<typename Encoding_t, typename Names_t> void CheckNames(const WeaponGame game, const Names_t& names)
    {
        const auto encoding = WeaponEncoding<Encoding_t>(game);
        REQUIRE(encoding.size() == std::extent_v<Names_t>);
        for (auto index = 0u; index < encoding.size(); index++)
        {
            INFO(std::format("{} {} {}", WeaponGameName(game), Encoding_t::WHAT, index));
            CHECK(std::string(WeaponMeaningName<Encoding_t>(encoding[index])) == names[index]);
        }
    }

    template<typename Encoding_t> int Iw3ToIw4(const int value)
    {
        const auto result = TranslateWeaponValue<Encoding_t>(WeaponGame::IW3, WeaponGame::IW4, value);
        REQUIRE(result);
        return *result;
    }

    template<typename Encoding_t> int Iw4ToIw3(const int value)
    {
        const auto result = TranslateWeaponValue<Encoding_t>(WeaponGame::IW4, WeaponGame::IW3, value);
        REQUIRE(result);
        return *result;
    }

    template<typename Encoding_t> std::string Iw4ToIw3Refusal(const int value)
    {
        const auto result = TranslateWeaponValue<Encoding_t>(WeaponGame::IW4, WeaponGame::IW3, value);
        REQUIRE(!result);
        return result.error();
    }

    template<typename Encoding_t> std::string Iw3ToIw4Refusal(const int value)
    {
        const auto result = TranslateWeaponValue<Encoding_t>(WeaponGame::IW3, WeaponGame::IW4, value);
        REQUIRE(!result);
        return result.error();
    }

    template<typename Encoding_t> void CheckRoundTrip()
    {
        const auto iw3 = WeaponEncoding<Encoding_t>(WeaponGame::IW3);
        for (auto value = 0; value < static_cast<int>(iw3.size()); value++)
        {
            const auto there = TranslateWeaponValue<Encoding_t>(WeaponGame::IW3, WeaponGame::IW4, value);
            if (!there)
                continue;
            INFO(std::format("{} {}", Encoding_t::WHAT, value));
            CHECK(Iw4ToIw3<Encoding_t>(*there) == value);
        }
    }

    TEST_CASE("Weapon encodings cover each game's enumeration", "[porting][iw3][iw4][weapon]")
    {
        STATIC_REQUIRE(WeaponTypeEncoding::IW3.size() == IW3::WEAPTYPE_NUM);
        STATIC_REQUIRE(WeaponTypeEncoding::IW4.size() == IW4::WEAPTYPE_NUM);
        STATIC_REQUIRE(WeaponClassEncoding::IW3.size() == IW3::WEAPCLASS_NUM);
        STATIC_REQUIRE(WeaponClassEncoding::IW4.size() == IW4::WEAPCLASS_NUM);
        STATIC_REQUIRE(WeaponImpactEncoding::IW3.size() == IW3::IMPACT_TYPE_NUM);
        STATIC_REQUIRE(WeaponImpactEncoding::IW4.size() == IW4::IMPACT_TYPE_COUNT);
        STATIC_REQUIRE(WeaponInventoryEncoding::IW3.size() == IW3::WEAPINVENTORY_NUM);
        STATIC_REQUIRE(WeaponInventoryEncoding::IW4.size() == IW4::WEAPINVENTORYCOUNT);
        STATIC_REQUIRE(WeaponFireEncoding::IW3.size() == IW3::WEAPON_FIRETYPE_NUM);
        STATIC_REQUIRE(WeaponFireEncoding::IW4.size() == IW4::WEAPON_FIRETYPECOUNT);
        STATIC_REQUIRE(WeaponOffhandEncoding::IW3.size() == IW3::OFFHAND_CLASS_NUM);
        STATIC_REQUIRE(WeaponOffhandEncoding::IW4.size() == IW4::OFFHAND_CLASS_COUNT);
        STATIC_REQUIRE(WeaponStickinessEncoding::IW3.size() == IW3::WEAPSTICKINESS_NUM);
        STATIC_REQUIRE(WeaponStickinessEncoding::IW4.size() == IW4::WEAPSTICKINESS_COUNT);
        STATIC_REQUIRE(WeaponStanceEncoding::IW3.size() == IW3::WEAPSTANCE_NUM);
        STATIC_REQUIRE(WeaponStanceEncoding::IW4.size() == IW4::WEAPSTANCE_NUM);
        STATIC_REQUIRE(WeaponPenetrateEncoding::IW3.size() == IW3::PENETRATE_TYPE_NUM);
        STATIC_REQUIRE(WeaponPenetrateEncoding::IW4.size() == IW4::PENETRATE_TYPE_COUNT);
        STATIC_REQUIRE(WeaponProjectileExplosionEncoding::IW3.size() == IW3::WEAPPROJEXP_NUM);
        STATIC_REQUIRE(WeaponProjectileExplosionEncoding::IW4.size() == IW4::WEAPPROJEXP_NUM);
        STATIC_REQUIRE(WeaponOverlayReticleEncoding::IW3.size() == IW3::WEAPOVERLAYRETICLE_NUM);
        STATIC_REQUIRE(WeaponOverlayReticleEncoding::IW4.size() == IW4::WEAPOVERLAYRETICLE_NUM);
        STATIC_REQUIRE(WeaponActiveReticleEncoding::IW3.size() == IW3::VEH_ACTIVE_RETICLE_NUM);
        STATIC_REQUIRE(WeaponActiveReticleEncoding::IW4.size() == IW4::VEH_ACTIVE_RETICLE_COUNT);
        STATIC_REQUIRE(WeaponGuidedMissileEncoding::IW3.size() == IW3::MISSILE_GUIDANCE_NUM);
        STATIC_REQUIRE(WeaponGuidedMissileEncoding::IW4.size() == IW4::MISSILE_GUIDANCE_COUNT);
        STATIC_REQUIRE(WeaponIconRatioEncoding::IW3.size() == IW3::WEAPON_ICON_RATIO_NUM);
        STATIC_REQUIRE(WeaponIconRatioEncoding::IW4.size() == IW4::WEAPON_ICON_RATIO_COUNT);
        STATIC_REQUIRE(WeaponAnimEncoding::IW3.size() == IW3::NUM_WEAP_ANIMS);
        STATIC_REQUIRE(WeaponAnimEncoding::IW4.size() == IW4::NUM_WEAP_ANIMS);
        STATIC_REQUIRE(HitLocationEncoding::IW3.size() == IW3::HITLOC_COUNT);
        STATIC_REQUIRE(HitLocationEncoding::IW4.size() == IW4::HITLOC_COUNT);
    }

    TEST_CASE("Weapon encodings agree with each game's own names", "[porting][iw3][iw4][weapon]")
    {
        CheckNames<WeaponTypeEncoding>(WeaponGame::IW3, IW3::szWeapTypeNames);
        CheckNames<WeaponTypeEncoding>(WeaponGame::IW4, IW4::szWeapTypeNames);
        CheckNames<WeaponClassEncoding>(WeaponGame::IW3, IW3::szWeapClassNames);
        CheckNames<WeaponClassEncoding>(WeaponGame::IW4, IW4::szWeapClassNames);
        CheckNames<WeaponImpactEncoding>(WeaponGame::IW3, IW3::impactTypeNames);
        CheckNames<WeaponImpactEncoding>(WeaponGame::IW4, IW4::impactTypeNames);
        CheckNames<WeaponInventoryEncoding>(WeaponGame::IW3, IW3::szWeapInventoryTypeNames);
        CheckNames<WeaponInventoryEncoding>(WeaponGame::IW4, IW4::szWeapInventoryTypeNames);
        CheckNames<WeaponFireEncoding>(WeaponGame::IW3, IW3::szWeapFireTypeNames);
        CheckNames<WeaponFireEncoding>(WeaponGame::IW4, IW4::szWeapFireTypeNames);
        CheckNames<WeaponOffhandEncoding>(WeaponGame::IW3, IW3::offhandClassNames);
        CheckNames<WeaponOffhandEncoding>(WeaponGame::IW4, IW4::offhandClassNames);
        CheckNames<WeaponStickinessEncoding>(WeaponGame::IW3, IW3::stickinessNames);
        CheckNames<WeaponStickinessEncoding>(WeaponGame::IW4, IW4::stickinessNames);
        CheckNames<WeaponStanceEncoding>(WeaponGame::IW3, IW3::szWeapStanceNames);
        CheckNames<WeaponStanceEncoding>(WeaponGame::IW4, IW4::szWeapStanceNames);
        CheckNames<WeaponPenetrateEncoding>(WeaponGame::IW3, IW3::penetrateTypeNames);
        CheckNames<WeaponPenetrateEncoding>(WeaponGame::IW4, IW4::penetrateTypeNames);
        CheckNames<WeaponProjectileExplosionEncoding>(WeaponGame::IW3, IW3::szProjectileExplosionNames);
        CheckNames<WeaponProjectileExplosionEncoding>(WeaponGame::IW4, IW4::szProjectileExplosionNames);
        CheckNames<WeaponOverlayReticleEncoding>(WeaponGame::IW3, IW3::szWeapOverlayReticleNames);
        CheckNames<WeaponOverlayReticleEncoding>(WeaponGame::IW4, IW4::szWeapOverlayReticleNames);
        CheckNames<WeaponOverlayInterfaceEncoding>(WeaponGame::IW3, IW3::overlayInterfaceNames);
        CheckNames<WeaponOverlayInterfaceEncoding>(WeaponGame::IW4, IW4::overlayInterfaceNames);
        CheckNames<WeaponActiveReticleEncoding>(WeaponGame::IW3, IW3::activeReticleNames);
        CheckNames<WeaponActiveReticleEncoding>(WeaponGame::IW4, IW4::activeReticleNames);
        CheckNames<WeaponGuidedMissileEncoding>(WeaponGame::IW3, IW3::guidedMissileNames);
        CheckNames<WeaponGuidedMissileEncoding>(WeaponGame::IW4, IW4::guidedMissileNames);
        CheckNames<WeaponAmmoCounterClipEncoding>(WeaponGame::IW3, IW3::ammoCounterClipNames);
        CheckNames<WeaponAmmoCounterClipEncoding>(WeaponGame::IW4, IW4::ammoCounterClipNames);
        CheckNames<WeaponIconRatioEncoding>(WeaponGame::IW3, IW3::weapIconRatioNames);
        CheckNames<WeaponIconRatioEncoding>(WeaponGame::IW4, IW4::weapIconRatioNames);
        CheckNames<PlayerAnimTypeEncoding>(WeaponGame::IW3, IW3::playerAnimTypeNames);
        CheckNames<PlayerAnimTypeEncoding>(WeaponGame::IW4, IW4::playerAnimTypeNames);
    }

    TEST_CASE("Weapon classes translate by meaning", "[porting][iw3][iw4][weapon]")
    {
        CHECK(Iw3ToIw4<WeaponClassEncoding>(IW3::WEAPCLASS_RIFLE) == IW4::WEAPCLASS_RIFLE);
        CHECK(Iw3ToIw4<WeaponClassEncoding>(IW3::WEAPCLASS_MG) == IW4::WEAPCLASS_MG);
        CHECK(Iw3ToIw4<WeaponClassEncoding>(IW3::WEAPCLASS_TURRET) == IW4::WEAPCLASS_TURRET);
        CHECK(Iw3ToIw4<WeaponClassEncoding>(IW3::WEAPCLASS_NON_PLAYER) == IW4::WEAPCLASS_NON_PLAYER);
        CHECK(Iw3ToIw4<WeaponClassEncoding>(IW3::WEAPCLASS_ITEM) == IW4::WEAPCLASS_ITEM);
        CHECK(IW3::WEAPCLASS_MG == 1);
        CHECK(IW4::WEAPCLASS_MG == 2);
        CHECK(Iw4ToIw3Refusal<WeaponClassEncoding>(IW4::WEAPCLASS_SNIPER) == R"(its weapon class "sniper" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponClassEncoding>(IW4::WEAPCLASS_THROWINGKNIFE) == R"(its weapon class "throwingknife" has no IW3 counterpart)");
        CheckRoundTrip<WeaponClassEncoding>();
    }

    TEST_CASE("Weapon types with the same number but another meaning are refused", "[porting][iw3][iw4][weapon]")
    {
        CHECK(static_cast<int>(IW3::WEAPTYPE_BINOCULARS) == static_cast<int>(IW4::WEAPTYPE_RIOTSHIELD));
        CHECK(Iw3ToIw4Refusal<WeaponTypeEncoding>(IW3::WEAPTYPE_BINOCULARS) == R"(its weapon type "binoculars" has no IW4 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponTypeEncoding>(IW4::WEAPTYPE_RIOTSHIELD) == R"(its weapon type "riotshield" has no IW3 counterpart)");
        CHECK(Iw3ToIw4<WeaponTypeEncoding>(IW3::WEAPTYPE_PROJECTILE) == IW4::WEAPTYPE_PROJECTILE);
        CheckRoundTrip<WeaponTypeEncoding>();
    }

    TEST_CASE("Weapon impact types select the impact table rows of the same meaning", "[porting][iw3][iw4][weapon][impactfx]")
    {
        const std::map<int, unsigned> iw3Rows{
            {1, 0u },
            {2, 2u },
            {3, 6u },
            {4, 4u },
            {5, 8u },
            {6, 9u },
            {7, 10u},
            {8, 11u}
        };
        const std::map<int, unsigned> iw4Rows{
            {1,  0u },
            {2,  2u },
            {3,  8u },
            {4,  4u },
            {5,  5u },
            {6,  7u },
            {7,  10u},
            {8,  12u},
            {9,  13u},
            {10, 14u}
        };
        CHECK(Iw3ToIw4<WeaponImpactEncoding>(IW3::IMPACT_TYPE_NONE) == IW4::IMPACT_TYPE_NONE);
        for (const auto& [iw3Type, iw3Row] : iw3Rows)
        {
            INFO(std::format("IW3 impact type {}", iw3Type));
            const auto iw4Type = Iw3ToIw4<WeaponImpactEncoding>(iw3Type);
            REQUIRE(iw4Rows.contains(iw4Type));
            CHECK(IW3_TO_IW4_IMPACT_ROWS[iw3Row] == iw4Rows.at(iw4Type));
        }
        CHECK(Iw3ToIw4<WeaponImpactEncoding>(IW3::IMPACT_TYPE_SHOTGUN) == IW4::IMPACT_TYPE_SHOTGUN);
        CHECK(IW3::IMPACT_TYPE_SHOTGUN == 4);
        CHECK(IW4::IMPACT_TYPE_SHOTGUN == 5);
        CHECK(Iw4ToIw3Refusal<WeaponImpactEncoding>(IW4::IMPACT_TYPE_BULLET_EXPLODE) == R"(its impact type "bullet_explode" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponImpactEncoding>(IW4::IMPACT_TYPE_SHOTGUN_EXPLODE) == R"(its impact type "shotgun_explode" has no IW3 counterpart)");
        CheckRoundTrip<WeaponImpactEncoding>();
    }

    TEST_CASE("Weapon stickiness translates by meaning", "[porting][iw3][iw4][weapon]")
    {
        CHECK(Iw3ToIw4<WeaponStickinessEncoding>(IW3::WEAPSTICKINESS_ALL) == IW4::WEAPSTICKINESS_ALL);
        CHECK(Iw3ToIw4<WeaponStickinessEncoding>(IW3::WEAPSTICKINESS_GROUND) == IW4::WEAPSTICKINESS_GROUND);
        CHECK(Iw3ToIw4<WeaponStickinessEncoding>(IW3::WEAPSTICKINESS_GROUND_WITH_YAW) == IW4::WEAPSTICKINESS_GROUND_WITH_YAW);
        CHECK(IW3::WEAPSTICKINESS_GROUND_WITH_YAW == 3);
        CHECK(IW4::WEAPSTICKINESS_GROUND_WITH_YAW == 4);
        CHECK(Iw4ToIw3Refusal<WeaponStickinessEncoding>(IW4::WEAPSTICKINESS_ALL_ORIENT)
              == R"(its stickiness "Stick to all, orient to surface" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponStickinessEncoding>(IW4::WEAPSTICKINESS_KNIFE) == R"(its stickiness "Knife" has no IW3 counterpart)");
        CheckRoundTrip<WeaponStickinessEncoding>();
    }

    TEST_CASE("Weapon enumerations extended by IW4 keep their shared values", "[porting][iw3][iw4][weapon]")
    {
        CHECK(Iw4ToIw3Refusal<WeaponInventoryEncoding>(IW4::WEAPINVENTORY_EXCLUSIVE) == R"(its inventory type "exclusive" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponInventoryEncoding>(IW4::WEAPINVENTORY_SCAVENGER) == R"(its inventory type "scavenger" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponFireEncoding>(IW4::WEAPON_FIRETYPE_DOUBLEBARREL) == R"(its fire type "Double Barrel" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponOffhandEncoding>(IW4::OFFHAND_CLASS_THROWINGKNIFE) == R"(its offhand class "Throwing Knife" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponOffhandEncoding>(IW4::OFFHAND_CLASS_OTHER) == R"(its offhand class "Other" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<PlayerAnimTypeEncoding>(15) == R"(its player animation type "riotshield" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<HitLocationEncoding>(IW4::HITLOC_SHIELD) == R"(its hit location "shield" has no IW3 counterpart)");
        CHECK(Iw3ToIw4<WeaponFireEncoding>(IW3::WEAPON_FIRETYPE_BURSTFIRE3) == IW4::WEAPON_FIRETYPE_BURSTFIRE3);
        CHECK(Iw3ToIw4<HitLocationEncoding>(IW3::HITLOC_GUN) == IW4::HITLOC_GUN);
        CheckRoundTrip<WeaponInventoryEncoding>();
        CheckRoundTrip<WeaponFireEncoding>();
        CheckRoundTrip<WeaponOffhandEncoding>();
        CheckRoundTrip<WeaponStanceEncoding>();
        CheckRoundTrip<WeaponPenetrateEncoding>();
        CheckRoundTrip<WeaponProjectileExplosionEncoding>();
        CheckRoundTrip<WeaponOverlayReticleEncoding>();
        CheckRoundTrip<WeaponOverlayInterfaceEncoding>();
        CheckRoundTrip<WeaponActiveReticleEncoding>();
        CheckRoundTrip<WeaponGuidedMissileEncoding>();
        CheckRoundTrip<WeaponAmmoCounterClipEncoding>();
        CheckRoundTrip<WeaponIconRatioEncoding>();
        CheckRoundTrip<PlayerAnimTypeEncoding>();
        CheckRoundTrip<HitLocationEncoding>();
    }

    TEST_CASE("Weapon animation slots translate by meaning", "[porting][iw3][iw4][weapon]")
    {
        CHECK(Iw3ToIw4<WeaponAnimEncoding>(IW3::WEAP_ANIM_FIRST_RAISE) == IW4::WEAP_ANIM_FIRST_RAISE);
        CHECK(Iw3ToIw4<WeaponAnimEncoding>(IW3::WEAP_ANIM_DROP) == IW4::WEAP_ANIM_DROP);
        CHECK(IW3::WEAP_ANIM_DROP == 15);
        CHECK(IW4::WEAP_ANIM_DROP == 16);
        CHECK(Iw3ToIw4<WeaponAnimEncoding>(IW3::WEAP_ANIM_DETONATE) == IW4::WEAP_ANIM_DETONATE);
        CHECK(Iw3ToIw4<WeaponAnimEncoding>(IW3::WEAP_ANIM_ADS_DOWN) == IW4::WEAP_ANIM_ADS_DOWN);
        CHECK(Iw4ToIw3Refusal<WeaponAnimEncoding>(IW4::WEAP_ANIM_BREACH_RAISE) == R"(its weapon animation "breach raise" has no IW3 counterpart)");
        CHECK(Iw4ToIw3Refusal<WeaponAnimEncoding>(IW4::WEAP_ANIM_STUNNED_LOOP) == R"(its weapon animation "stunned loop" has no IW3 counterpart)");
        CheckRoundTrip<WeaponAnimEncoding>();
    }

    TEST_CASE("Weapon values a game doesn't define are refused", "[porting][iw3][iw4][weapon]")
    {
        CHECK(Iw3ToIw4Refusal<WeaponClassEncoding>(IW3::WEAPCLASS_NUM) == "its weapon class 10 is not one IW3 defines");
        CHECK(Iw4ToIw3Refusal<WeaponImpactEncoding>(-1) == "its impact type -1 is not one IW4 defines");
        CHECK(Iw4ToIw3Refusal<WeaponAnimEncoding>(IW4::NUM_WEAP_ANIMS) == "its weapon animation 37 is not one IW4 defines");
    }

    TEST_CASE("Weapon ADS transition scales follow the compiler", "[porting][iw3][iw4][weapon]")
    {
        CHECK(OOPosAnimLength(150, OO_POS_ANIM_LENGTH_IN_FALLBACK) == 1.0f / 150.0f);
        CHECK(OOPosAnimLength(0, OO_POS_ANIM_LENGTH_IN_FALLBACK) == OO_POS_ANIM_LENGTH_IN_FALLBACK);
        CHECK(OOPosAnimLength(-5, OO_POS_ANIM_LENGTH_OUT_FALLBACK) == OO_POS_ANIM_LENGTH_OUT_FALLBACK);
        CHECK(std::bit_cast<std::uint32_t>(OO_POS_ANIM_LENGTH_IN_FALLBACK) == 0x3b5a740eu);
        CHECK(std::bit_cast<std::uint32_t>(OO_POS_ANIM_LENGTH_OUT_FALLBACK) == 0x3b03126fu);
        CHECK(MIN_DAMAGE_RANGE_DEFAULT == 999999.125f);

        CompiledWeaponTiming timing{
            200, 0, {1.0f / 200.0f, OO_POS_ANIM_LENGTH_OUT_FALLBACK},
              1500.0f, MAX_DAMAGE_RANGE_DEFAULT
        };
        CHECK(CheckCompiledWeaponTiming(timing));
        timing.m_oo_pos_anim_length[1] = 1.0f / 300.0f;
        REQUIRE(!CheckCompiledWeaponTiming(timing));
        CHECK(CheckCompiledWeaponTiming(timing).error().starts_with("its ADS transition out scale"));
        timing.m_oo_pos_anim_length[1] = OO_POS_ANIM_LENGTH_OUT_FALLBACK;
        timing.m_min_damage_range = 0.0f;
        CHECK(CheckCompiledWeaponTiming(timing).error() == "its minimum damage range 0 is not positive, as its compiler leaves it");
    }

    template<typename Def_t> CompiledWeaponTiming TimingOf(const Def_t& def, const int in, const int out)
    {
        return CompiledWeaponTiming{
            in, out, {def.fOOPosAnimLength[0], def.fOOPosAnimLength[1]},
              def.fMinDamageRange, def.fMaxDamageRange
        };
    }

    TEST_CASE("Stock IW3 weapons follow the compile rules and translate to IW4", "[.stock][stockzones][porting][iw3][iw4][weapon]")
    {
        const auto* root = std::getenv("OAT_IW3_PATH");
        if (!root)
            SKIP("OAT_IW3_PATH must be set");
        const auto zone = LoadStockZone(std::filesystem::path(root) / "zone" / "english", "common_mp");
        auto weapons = 0u;
        std::map<std::string, unsigned> refusals;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetWeapon>())
        {
            const auto& def = *asset->Asset();
            INFO(asset->m_name);
            weapons++;
            if (asset->m_name != "none")
                CHECK(CheckCompiledWeaponTiming(TimingOf(def, def.iAdsTransInTime, def.iAdsTransOutTime)));
            CHECK(def.iAmmoIndex == 0);
            CHECK(def.iClipIndex == 0);
            CHECK(def.iSharedAmmoCapIndex == 0);
            CHECK(def.altWeaponIndex == 0u);
            CHECK(def.iUseHintStringIndex == 0);
            CHECK(def.dropHintStringIndex == 0);
            for (const auto& translation : {TranslateWeaponValue<WeaponTypeEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.weapType),
                                            TranslateWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.weapClass),
                                            TranslateWeaponValue<WeaponImpactEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.impactType),
                                            TranslateWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.inventoryType),
                                            TranslateWeaponValue<WeaponFireEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.fireType),
                                            TranslateWeaponValue<WeaponOffhandEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.offhandClass),
                                            TranslateWeaponValue<WeaponStickinessEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.stickiness),
                                            TranslateWeaponValue<PlayerAnimTypeEncoding>(WeaponGame::IW3, WeaponGame::IW4, def.playerAnimType)})
            {
                if (!translation)
                    refusals[translation.error()]++;
            }
            const auto dependencies = WeaponDependencies(def);
            if (def.handXModel)
                CHECK(std::ranges::any_of(dependencies,
                                          [](const WeaponDependency& dependency)
                                          {
                                              return dependency.m_field == "handModel" && dependency.m_name == "viewmodel_base_viewhands";
                                          }));
        }
        CHECK(weapons == 116u);
        CHECK(refusals == std::map<std::string, unsigned>{});
    }

    TEST_CASE("Stock IW4 weapons follow the compile rules and translate to IW3 by meaning", "[.stock][stockzones][porting][iw4][iw3][weapon]")
    {
        const auto* root = std::getenv("OAT_IW4_PATH");
        if (!root)
            SKIP("OAT_IW4_PATH must be set");
        const auto zone = LoadStockZone(std::filesystem::path(root) / "zone" / "english", "common_mp");
        auto weapons = 0u;
        std::set<const IW4::WeaponDef*> defs;
        std::map<std::string, unsigned> refusals;
        auto tracers = 0u;
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
        {
            const auto& complete = *asset->Asset();
            REQUIRE(complete.weapDef);
            const auto& def = *complete.weapDef;
            INFO(asset->m_name);
            weapons++;
            defs.emplace(complete.weapDef);
            if (asset->m_name != "none")
                CHECK(CheckCompiledWeaponTiming(TimingOf(def, complete.iAdsTransInTime, complete.iAdsTransOutTime)));
            CHECK(def.iAmmoIndex == 0);
            CHECK(complete.altWeaponIndex == 0u);
            CHECK(!def.sharedAmmo);
            for (const auto& translation : {TranslateWeaponValue<WeaponTypeEncoding>(WeaponGame::IW4, WeaponGame::IW3, def.weapType),
                                            TranslateWeaponValue<WeaponClassEncoding>(WeaponGame::IW4, WeaponGame::IW3, def.weapClass),
                                            TranslateWeaponValue<WeaponImpactEncoding>(WeaponGame::IW4, WeaponGame::IW3, complete.impactType),
                                            TranslateWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW4, WeaponGame::IW3, def.inventoryType),
                                            TranslateWeaponValue<WeaponFireEncoding>(WeaponGame::IW4, WeaponGame::IW3, def.fireType),
                                            TranslateWeaponValue<WeaponOffhandEncoding>(WeaponGame::IW4, WeaponGame::IW3, def.offhandClass),
                                            TranslateWeaponValue<WeaponStickinessEncoding>(WeaponGame::IW4, WeaponGame::IW3, def.stickiness)})
            {
                if (!translation)
                    refusals[translation.error()]++;
            }
            const auto dependencies = WeaponDependencies(complete);
            if (def.tracerType)
            {
                tracers++;
                CHECK(std::ranges::any_of(dependencies,
                                          [](const WeaponDependency& dependency)
                                          {
                                              return dependency.m_field == "tracerType" && dependency.m_type == IW4::ASSET_TYPE_TRACER;
                                          }));
            }
        }
        CHECK(weapons == 1194u);
        CHECK(defs.size() < weapons);
        CHECK(tracers > 0u);
        CHECK(refusals.contains(R"(its weapon class "sniper" has no IW3 counterpart)"));
        CHECK(refusals.contains(R"(its impact type "bullet_explode" has no IW3 counterpart)"));
        CHECK(refusals.contains(R"(its weapon type "riotshield" has no IW3 counterpart)"));
    }
} // namespace
