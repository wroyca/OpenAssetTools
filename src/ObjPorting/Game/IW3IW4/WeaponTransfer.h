#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <array>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <type_traits>

namespace porting::iw3_iw4
{
    enum class WeaponType : std::uint8_t
    {
        BULLET,
        GRENADE,
        PROJECTILE,
        BINOCULARS,
        RIOTSHIELD,
    };

    enum class WeaponClass : std::uint8_t
    {
        RIFLE,
        SNIPER,
        MG,
        SMG,
        SPREAD,
        PISTOL,
        GRENADE,
        ROCKETLAUNCHER,
        TURRET,
        THROWINGKNIFE,
        NON_PLAYER,
        ITEM,
    };

    enum class WeaponImpact : std::uint8_t
    {
        NONE,
        BULLET_SMALL,
        BULLET_LARGE,
        BULLET_AP,
        BULLET_EXPLODE,
        SHOTGUN,
        SHOTGUN_EXPLODE,
        GRENADE_BOUNCE,
        GRENADE_EXPLODE,
        ROCKET_EXPLODE,
        PROJECTILE_DUD,
    };

    enum class WeaponInventory : std::uint8_t
    {
        PRIMARY,
        OFFHAND,
        ITEM,
        ALTMODE,
        EXCLUSIVE,
        SCAVENGER,
    };

    enum class WeaponFire : std::uint8_t
    {
        FULL_AUTO,
        SINGLE_SHOT,
        BURST_2,
        BURST_3,
        BURST_4,
        DOUBLE_BARREL,
    };

    enum class WeaponOffhand : std::uint8_t
    {
        NONE,
        FRAG_GRENADE,
        SMOKE_GRENADE,
        FLASH_GRENADE,
        THROWINGKNIFE,
        OTHER,
    };

    enum class WeaponStickiness : std::uint8_t
    {
        NONE,
        ALL,
        ALL_ORIENT,
        GROUND,
        GROUND_WITH_YAW,
        KNIFE,
    };

    enum class WeaponStance : std::uint8_t
    {
        STAND,
        DUCK,
        PRONE,
    };

    enum class WeaponPenetrate : std::uint8_t
    {
        NONE,
        SMALL,
        MEDIUM,
        LARGE,
    };

    enum class WeaponProjectileExplosion : std::uint8_t
    {
        GRENADE,
        ROCKET,
        FLASHBANG,
        NONE,
        DUD,
        SMOKE,
        HEAVY_EXPLOSIVE,
    };

    enum class WeaponOverlayReticle : std::uint8_t
    {
        NONE,
        CROSSHAIR,
    };

    enum class WeaponOverlayInterface : std::uint8_t
    {
        NONE,
        JAVELIN,
        TURRET_SCOPE,
    };

    enum class WeaponActiveReticle : std::uint8_t
    {
        NONE,
        PIP_ON_A_STICK,
        BOUNCING_DIAMOND,
    };

    enum class WeaponGuidedMissile : std::uint8_t
    {
        NONE,
        SIDEWINDER,
        HELLFIRE,
        JAVELIN,
    };

    enum class WeaponAmmoCounterClip : std::uint8_t
    {
        NONE,
        MAGAZINE,
        SHORT_MAGAZINE,
        SHOTGUN,
        ROCKET,
        BELTFED,
        ALT_WEAPON,
    };

    enum class WeaponIconRatio : std::uint8_t
    {
        RATIO_1_TO_1,
        RATIO_2_TO_1,
        RATIO_4_TO_1,
    };

    enum class PlayerAnimType : std::uint8_t
    {
        NONE,
        OTHER,
        PISTOL,
        SMG,
        AUTORIFLE,
        MG,
        SNIPER,
        ROCKETLAUNCHER,
        EXPLOSIVE,
        GRENADE,
        TURRET,
        C4,
        M203,
        HOLD,
        BRIEFCASE,
        RIOTSHIELD,
        LAPTOP,
        THROWINGKNIFE,
    };

    enum class WeaponAnim : std::uint8_t
    {
        ROOT,
        IDLE,
        EMPTY_IDLE,
        FIRE,
        HOLD_FIRE,
        LASTSHOT,
        RECHAMBER,
        MELEE,
        MELEE_CHARGE,
        RELOAD,
        RELOAD_EMPTY,
        RELOAD_START,
        RELOAD_END,
        RAISE,
        FIRST_RAISE,
        BREACH_RAISE,
        DROP,
        ALT_RAISE,
        ALT_DROP,
        QUICK_RAISE,
        QUICK_DROP,
        EMPTY_RAISE,
        EMPTY_DROP,
        SPRINT_IN,
        SPRINT_LOOP,
        SPRINT_OUT,
        STUNNED_START,
        STUNNED_LOOP,
        STUNNED_END,
        DETONATE,
        NIGHTVISION_WEAR,
        NIGHTVISION_REMOVE,
        ADS_FIRE,
        ADS_LASTSHOT,
        ADS_RECHAMBER,
        ADS_UP,
        ADS_DOWN,
    };

    enum class HitLocation : std::uint8_t
    {
        NONE,
        HELMET,
        HEAD,
        NECK,
        TORSO_UPPER,
        TORSO_LOWER,
        RIGHT_ARM_UPPER,
        LEFT_ARM_UPPER,
        RIGHT_ARM_LOWER,
        LEFT_ARM_LOWER,
        RIGHT_HAND,
        LEFT_HAND,
        RIGHT_LEG_UPPER,
        LEFT_LEG_UPPER,
        RIGHT_LEG_LOWER,
        LEFT_LEG_LOWER,
        RIGHT_FOOT,
        LEFT_FOOT,
        GUN,
        SHIELD,
    };

    struct WeaponTypeEncoding
    {
        using Meaning_t = WeaponType;
        static constexpr auto WHAT = "weapon type";
        static constexpr std::array NAMES{"bullet", "grenade", "projectile", "binoculars", "riotshield"};
        static constexpr std::array IW3{WeaponType::BULLET, WeaponType::GRENADE, WeaponType::PROJECTILE, WeaponType::BINOCULARS};
        static constexpr std::array IW4{WeaponType::BULLET, WeaponType::GRENADE, WeaponType::PROJECTILE, WeaponType::RIOTSHIELD};
    };

    struct WeaponClassEncoding
    {
        using Meaning_t = WeaponClass;
        static constexpr auto WHAT = "weapon class";
        static constexpr std::array NAMES{
            "rifle", "sniper", "mg", "smg", "spread", "pistol", "grenade", "rocketlauncher", "turret", "throwingknife", "non-player", "item"};
        static constexpr std::array IW3{WeaponClass::RIFLE,
                                        WeaponClass::MG,
                                        WeaponClass::SMG,
                                        WeaponClass::SPREAD,
                                        WeaponClass::PISTOL,
                                        WeaponClass::GRENADE,
                                        WeaponClass::ROCKETLAUNCHER,
                                        WeaponClass::TURRET,
                                        WeaponClass::NON_PLAYER,
                                        WeaponClass::ITEM};
        static constexpr std::array IW4{WeaponClass::RIFLE,
                                        WeaponClass::SNIPER,
                                        WeaponClass::MG,
                                        WeaponClass::SMG,
                                        WeaponClass::SPREAD,
                                        WeaponClass::PISTOL,
                                        WeaponClass::GRENADE,
                                        WeaponClass::ROCKETLAUNCHER,
                                        WeaponClass::TURRET,
                                        WeaponClass::THROWINGKNIFE,
                                        WeaponClass::NON_PLAYER,
                                        WeaponClass::ITEM};
    };

    struct WeaponImpactEncoding
    {
        using Meaning_t = WeaponImpact;
        static constexpr auto WHAT = "impact type";
        static constexpr std::array NAMES{"none",
                                          "bullet_small",
                                          "bullet_large",
                                          "bullet_ap",
                                          "bullet_explode",
                                          "shotgun",
                                          "shotgun_explode",
                                          "grenade_bounce",
                                          "grenade_explode",
                                          "rocket_explode",
                                          "projectile_dud"};
        static constexpr std::array IW3{WeaponImpact::NONE,
                                        WeaponImpact::BULLET_SMALL,
                                        WeaponImpact::BULLET_LARGE,
                                        WeaponImpact::BULLET_AP,
                                        WeaponImpact::SHOTGUN,
                                        WeaponImpact::GRENADE_BOUNCE,
                                        WeaponImpact::GRENADE_EXPLODE,
                                        WeaponImpact::ROCKET_EXPLODE,
                                        WeaponImpact::PROJECTILE_DUD};
        static constexpr std::array IW4{WeaponImpact::NONE,
                                        WeaponImpact::BULLET_SMALL,
                                        WeaponImpact::BULLET_LARGE,
                                        WeaponImpact::BULLET_AP,
                                        WeaponImpact::BULLET_EXPLODE,
                                        WeaponImpact::SHOTGUN,
                                        WeaponImpact::SHOTGUN_EXPLODE,
                                        WeaponImpact::GRENADE_BOUNCE,
                                        WeaponImpact::GRENADE_EXPLODE,
                                        WeaponImpact::ROCKET_EXPLODE,
                                        WeaponImpact::PROJECTILE_DUD};
    };

    struct WeaponInventoryEncoding
    {
        using Meaning_t = WeaponInventory;
        static constexpr auto WHAT = "inventory type";
        static constexpr std::array NAMES{"primary", "offhand", "item", "altmode", "exclusive", "scavenger"};
        static constexpr std::array IW3{WeaponInventory::PRIMARY, WeaponInventory::OFFHAND, WeaponInventory::ITEM, WeaponInventory::ALTMODE};
        static constexpr std::array IW4{WeaponInventory::PRIMARY,
                                        WeaponInventory::OFFHAND,
                                        WeaponInventory::ITEM,
                                        WeaponInventory::ALTMODE,
                                        WeaponInventory::EXCLUSIVE,
                                        WeaponInventory::SCAVENGER};
    };

    struct WeaponFireEncoding
    {
        using Meaning_t = WeaponFire;
        static constexpr auto WHAT = "fire type";
        static constexpr std::array NAMES{"Full Auto", "Single Shot", "2-Round Burst", "3-Round Burst", "4-Round Burst", "Double Barrel"};
        static constexpr std::array IW3{WeaponFire::FULL_AUTO, WeaponFire::SINGLE_SHOT, WeaponFire::BURST_2, WeaponFire::BURST_3, WeaponFire::BURST_4};
        static constexpr std::array IW4{
            WeaponFire::FULL_AUTO, WeaponFire::SINGLE_SHOT, WeaponFire::BURST_2, WeaponFire::BURST_3, WeaponFire::BURST_4, WeaponFire::DOUBLE_BARREL};
    };

    struct WeaponOffhandEncoding
    {
        using Meaning_t = WeaponOffhand;
        static constexpr auto WHAT = "offhand class";
        static constexpr std::array NAMES{"None", "Frag Grenade", "Smoke Grenade", "Flash Grenade", "Throwing Knife", "Other"};
        static constexpr std::array IW3{WeaponOffhand::NONE, WeaponOffhand::FRAG_GRENADE, WeaponOffhand::SMOKE_GRENADE, WeaponOffhand::FLASH_GRENADE};
        static constexpr std::array IW4{WeaponOffhand::NONE,
                                        WeaponOffhand::FRAG_GRENADE,
                                        WeaponOffhand::SMOKE_GRENADE,
                                        WeaponOffhand::FLASH_GRENADE,
                                        WeaponOffhand::THROWINGKNIFE,
                                        WeaponOffhand::OTHER};
    };

    struct WeaponStickinessEncoding
    {
        using Meaning_t = WeaponStickiness;
        static constexpr auto WHAT = "stickiness";
        static constexpr std::array NAMES{
            "Don't stick", "Stick to all", "Stick to all, orient to surface", "Stick to ground", "Stick to ground, maintain yaw", "Knife"};
        static constexpr std::array IW3{WeaponStickiness::NONE, WeaponStickiness::ALL, WeaponStickiness::GROUND, WeaponStickiness::GROUND_WITH_YAW};
        static constexpr std::array IW4{WeaponStickiness::NONE,
                                        WeaponStickiness::ALL,
                                        WeaponStickiness::ALL_ORIENT,
                                        WeaponStickiness::GROUND,
                                        WeaponStickiness::GROUND_WITH_YAW,
                                        WeaponStickiness::KNIFE};
    };

    struct WeaponStanceEncoding
    {
        using Meaning_t = WeaponStance;
        static constexpr auto WHAT = "stance";
        static constexpr std::array NAMES{"stand", "duck", "prone"};
        static constexpr std::array IW3{WeaponStance::STAND, WeaponStance::DUCK, WeaponStance::PRONE};
        static constexpr std::array IW4{WeaponStance::STAND, WeaponStance::DUCK, WeaponStance::PRONE};
    };

    struct WeaponPenetrateEncoding
    {
        using Meaning_t = WeaponPenetrate;
        static constexpr auto WHAT = "penetrate type";
        static constexpr std::array NAMES{"none", "small", "medium", "large"};
        static constexpr std::array IW3{WeaponPenetrate::NONE, WeaponPenetrate::SMALL, WeaponPenetrate::MEDIUM, WeaponPenetrate::LARGE};
        static constexpr std::array IW4{WeaponPenetrate::NONE, WeaponPenetrate::SMALL, WeaponPenetrate::MEDIUM, WeaponPenetrate::LARGE};
    };

    struct WeaponProjectileExplosionEncoding
    {
        using Meaning_t = WeaponProjectileExplosion;
        static constexpr auto WHAT = "projectile explosion";
        static constexpr std::array NAMES{"grenade", "rocket", "flashbang", "none", "dud", "smoke", "heavy explosive"};
        static constexpr std::array IW3{WeaponProjectileExplosion::GRENADE,
                                        WeaponProjectileExplosion::ROCKET,
                                        WeaponProjectileExplosion::FLASHBANG,
                                        WeaponProjectileExplosion::NONE,
                                        WeaponProjectileExplosion::DUD,
                                        WeaponProjectileExplosion::SMOKE,
                                        WeaponProjectileExplosion::HEAVY_EXPLOSIVE};
        static constexpr auto IW4 = IW3;
    };

    struct WeaponOverlayReticleEncoding
    {
        using Meaning_t = WeaponOverlayReticle;
        static constexpr auto WHAT = "overlay reticle";
        static constexpr std::array NAMES{"none", "crosshair"};
        static constexpr std::array IW3{WeaponOverlayReticle::NONE, WeaponOverlayReticle::CROSSHAIR};
        static constexpr auto IW4 = IW3;
    };

    struct WeaponOverlayInterfaceEncoding
    {
        using Meaning_t = WeaponOverlayInterface;
        static constexpr auto WHAT = "overlay interface";
        static constexpr std::array NAMES{"None", "Javelin", "Turret Scope"};
        static constexpr std::array IW3{WeaponOverlayInterface::NONE, WeaponOverlayInterface::JAVELIN, WeaponOverlayInterface::TURRET_SCOPE};
        static constexpr auto IW4 = IW3;
    };

    struct WeaponActiveReticleEncoding
    {
        using Meaning_t = WeaponActiveReticle;
        static constexpr auto WHAT = "active reticle type";
        static constexpr std::array NAMES{"None", "Pip-On-A-Stick", "Bouncing diamond"};
        static constexpr std::array IW3{WeaponActiveReticle::NONE, WeaponActiveReticle::PIP_ON_A_STICK, WeaponActiveReticle::BOUNCING_DIAMOND};
        static constexpr auto IW4 = IW3;
    };

    struct WeaponGuidedMissileEncoding
    {
        using Meaning_t = WeaponGuidedMissile;
        static constexpr auto WHAT = "guided missile type";
        static constexpr std::array NAMES{"None", "Sidewinder", "Hellfire", "Javelin"};
        static constexpr std::array IW3{
            WeaponGuidedMissile::NONE, WeaponGuidedMissile::SIDEWINDER, WeaponGuidedMissile::HELLFIRE, WeaponGuidedMissile::JAVELIN};
        static constexpr auto IW4 = IW3;
    };

    struct WeaponAmmoCounterClipEncoding
    {
        using Meaning_t = WeaponAmmoCounterClip;
        static constexpr auto WHAT = "ammo counter clip";
        static constexpr std::array NAMES{"None", "Magazine", "ShortMagazine", "Shotgun", "Rocket", "Beltfed", "AltWeapon"};
        static constexpr std::array IW3{WeaponAmmoCounterClip::NONE,
                                        WeaponAmmoCounterClip::MAGAZINE,
                                        WeaponAmmoCounterClip::SHORT_MAGAZINE,
                                        WeaponAmmoCounterClip::SHOTGUN,
                                        WeaponAmmoCounterClip::ROCKET,
                                        WeaponAmmoCounterClip::BELTFED,
                                        WeaponAmmoCounterClip::ALT_WEAPON};
        static constexpr auto IW4 = IW3;
    };

    struct WeaponIconRatioEncoding
    {
        using Meaning_t = WeaponIconRatio;
        static constexpr auto WHAT = "icon ratio";
        static constexpr std::array NAMES{"1:1", "2:1", "4:1"};
        static constexpr std::array IW3{WeaponIconRatio::RATIO_1_TO_1, WeaponIconRatio::RATIO_2_TO_1, WeaponIconRatio::RATIO_4_TO_1};
        static constexpr auto IW4 = IW3;
    };

    struct PlayerAnimTypeEncoding
    {
        using Meaning_t = PlayerAnimType;
        static constexpr auto WHAT = "player animation type";
        static constexpr std::array NAMES{"none",
                                          "other",
                                          "pistol",
                                          "smg",
                                          "autorifle",
                                          "mg",
                                          "sniper",
                                          "rocketlauncher",
                                          "explosive",
                                          "grenade",
                                          "turret",
                                          "c4",
                                          "m203",
                                          "hold",
                                          "briefcase",
                                          "riotshield",
                                          "laptop",
                                          "throwingknife"};
        static constexpr std::array IW3{PlayerAnimType::NONE,
                                        PlayerAnimType::OTHER,
                                        PlayerAnimType::PISTOL,
                                        PlayerAnimType::SMG,
                                        PlayerAnimType::AUTORIFLE,
                                        PlayerAnimType::MG,
                                        PlayerAnimType::SNIPER,
                                        PlayerAnimType::ROCKETLAUNCHER,
                                        PlayerAnimType::EXPLOSIVE,
                                        PlayerAnimType::GRENADE,
                                        PlayerAnimType::TURRET,
                                        PlayerAnimType::C4,
                                        PlayerAnimType::M203,
                                        PlayerAnimType::HOLD,
                                        PlayerAnimType::BRIEFCASE};
        static constexpr std::array IW4{PlayerAnimType::NONE,
                                        PlayerAnimType::OTHER,
                                        PlayerAnimType::PISTOL,
                                        PlayerAnimType::SMG,
                                        PlayerAnimType::AUTORIFLE,
                                        PlayerAnimType::MG,
                                        PlayerAnimType::SNIPER,
                                        PlayerAnimType::ROCKETLAUNCHER,
                                        PlayerAnimType::EXPLOSIVE,
                                        PlayerAnimType::GRENADE,
                                        PlayerAnimType::TURRET,
                                        PlayerAnimType::C4,
                                        PlayerAnimType::M203,
                                        PlayerAnimType::HOLD,
                                        PlayerAnimType::BRIEFCASE,
                                        PlayerAnimType::RIOTSHIELD,
                                        PlayerAnimType::LAPTOP,
                                        PlayerAnimType::THROWINGKNIFE};
    };

    struct WeaponAnimEncoding
    {
        using Meaning_t = WeaponAnim;
        static constexpr auto WHAT = "weapon animation";
        static constexpr std::array NAMES{
            "root",         "idle",          "empty idle",    "fire",         "hold fire",   "last shot",   "rechamber",        "melee",
            "melee charge", "reload",        "reload empty",  "reload start", "reload end",  "raise",       "first raise",      "breach raise",
            "drop",         "alt raise",     "alt drop",      "quick raise",  "quick drop",  "empty raise", "empty drop",       "sprint in",
            "sprint loop",  "sprint out",    "stunned start", "stunned loop", "stunned end", "detonate",    "nightvision wear", "nightvision remove",
            "ads fire",     "ads last shot", "ads rechamber", "ads up",       "ads down"};
        static constexpr std::array IW3{WeaponAnim::ROOT,         WeaponAnim::IDLE,         WeaponAnim::EMPTY_IDLE,       WeaponAnim::FIRE,
                                        WeaponAnim::HOLD_FIRE,    WeaponAnim::LASTSHOT,     WeaponAnim::RECHAMBER,        WeaponAnim::MELEE,
                                        WeaponAnim::MELEE_CHARGE, WeaponAnim::RELOAD,       WeaponAnim::RELOAD_EMPTY,     WeaponAnim::RELOAD_START,
                                        WeaponAnim::RELOAD_END,   WeaponAnim::RAISE,        WeaponAnim::FIRST_RAISE,      WeaponAnim::DROP,
                                        WeaponAnim::ALT_RAISE,    WeaponAnim::ALT_DROP,     WeaponAnim::QUICK_RAISE,      WeaponAnim::QUICK_DROP,
                                        WeaponAnim::EMPTY_RAISE,  WeaponAnim::EMPTY_DROP,   WeaponAnim::SPRINT_IN,        WeaponAnim::SPRINT_LOOP,
                                        WeaponAnim::SPRINT_OUT,   WeaponAnim::DETONATE,     WeaponAnim::NIGHTVISION_WEAR, WeaponAnim::NIGHTVISION_REMOVE,
                                        WeaponAnim::ADS_FIRE,     WeaponAnim::ADS_LASTSHOT, WeaponAnim::ADS_RECHAMBER,    WeaponAnim::ADS_UP,
                                        WeaponAnim::ADS_DOWN};
        static constexpr std::array IW4{WeaponAnim::ROOT,         WeaponAnim::IDLE,         WeaponAnim::EMPTY_IDLE,       WeaponAnim::FIRE,
                                        WeaponAnim::HOLD_FIRE,    WeaponAnim::LASTSHOT,     WeaponAnim::RECHAMBER,        WeaponAnim::MELEE,
                                        WeaponAnim::MELEE_CHARGE, WeaponAnim::RELOAD,       WeaponAnim::RELOAD_EMPTY,     WeaponAnim::RELOAD_START,
                                        WeaponAnim::RELOAD_END,   WeaponAnim::RAISE,        WeaponAnim::FIRST_RAISE,      WeaponAnim::BREACH_RAISE,
                                        WeaponAnim::DROP,         WeaponAnim::ALT_RAISE,    WeaponAnim::ALT_DROP,         WeaponAnim::QUICK_RAISE,
                                        WeaponAnim::QUICK_DROP,   WeaponAnim::EMPTY_RAISE,  WeaponAnim::EMPTY_DROP,       WeaponAnim::SPRINT_IN,
                                        WeaponAnim::SPRINT_LOOP,  WeaponAnim::SPRINT_OUT,   WeaponAnim::STUNNED_START,    WeaponAnim::STUNNED_LOOP,
                                        WeaponAnim::STUNNED_END,  WeaponAnim::DETONATE,     WeaponAnim::NIGHTVISION_WEAR, WeaponAnim::NIGHTVISION_REMOVE,
                                        WeaponAnim::ADS_FIRE,     WeaponAnim::ADS_LASTSHOT, WeaponAnim::ADS_RECHAMBER,    WeaponAnim::ADS_UP,
                                        WeaponAnim::ADS_DOWN};
    };

    struct HitLocationEncoding
    {
        using Meaning_t = HitLocation;
        static constexpr auto WHAT = "hit location";
        static constexpr std::array NAMES{"none",
                                          "helmet",
                                          "head",
                                          "neck",
                                          "torso upper",
                                          "torso lower",
                                          "right arm upper",
                                          "left arm upper",
                                          "right arm lower",
                                          "left arm lower",
                                          "right hand",
                                          "left hand",
                                          "right leg upper",
                                          "left leg upper",
                                          "right leg lower",
                                          "left leg lower",
                                          "right foot",
                                          "left foot",
                                          "gun",
                                          "shield"};
        static constexpr std::array IW3{HitLocation::NONE,
                                        HitLocation::HELMET,
                                        HitLocation::HEAD,
                                        HitLocation::NECK,
                                        HitLocation::TORSO_UPPER,
                                        HitLocation::TORSO_LOWER,
                                        HitLocation::RIGHT_ARM_UPPER,
                                        HitLocation::LEFT_ARM_UPPER,
                                        HitLocation::RIGHT_ARM_LOWER,
                                        HitLocation::LEFT_ARM_LOWER,
                                        HitLocation::RIGHT_HAND,
                                        HitLocation::LEFT_HAND,
                                        HitLocation::RIGHT_LEG_UPPER,
                                        HitLocation::LEFT_LEG_UPPER,
                                        HitLocation::RIGHT_LEG_LOWER,
                                        HitLocation::LEFT_LEG_LOWER,
                                        HitLocation::RIGHT_FOOT,
                                        HitLocation::LEFT_FOOT,
                                        HitLocation::GUN};
        static constexpr std::array IW4{HitLocation::NONE,
                                        HitLocation::HELMET,
                                        HitLocation::HEAD,
                                        HitLocation::NECK,
                                        HitLocation::TORSO_UPPER,
                                        HitLocation::TORSO_LOWER,
                                        HitLocation::RIGHT_ARM_UPPER,
                                        HitLocation::LEFT_ARM_UPPER,
                                        HitLocation::RIGHT_ARM_LOWER,
                                        HitLocation::LEFT_ARM_LOWER,
                                        HitLocation::RIGHT_HAND,
                                        HitLocation::LEFT_HAND,
                                        HitLocation::RIGHT_LEG_UPPER,
                                        HitLocation::LEFT_LEG_UPPER,
                                        HitLocation::RIGHT_LEG_LOWER,
                                        HitLocation::LEFT_LEG_LOWER,
                                        HitLocation::RIGHT_FOOT,
                                        HitLocation::LEFT_FOOT,
                                        HitLocation::GUN,
                                        HitLocation::SHIELD};
    };

    enum class WeaponGame : std::uint8_t
    {
        IW3,
        IW4,
    };

    constexpr const char* WeaponGameName(const WeaponGame game)
    {
        return game == WeaponGame::IW3 ? "IW3" : "IW4";
    }

    template<typename Encoding_t> constexpr std::span<const typename Encoding_t::Meaning_t> WeaponEncoding(const WeaponGame game)
    {
        if (game == WeaponGame::IW3)
            return Encoding_t::IW3;
        return Encoding_t::IW4;
    }

    template<typename Encoding_t> constexpr const char* WeaponMeaningName(const typename Encoding_t::Meaning_t meaning)
    {
        return Encoding_t::NAMES[static_cast<std::size_t>(meaning)];
    }

    template<typename Encoding_t> std::expected<typename Encoding_t::Meaning_t, std::string> DecodeWeaponValue(const WeaponGame game, const int value)
    {
        const auto encoding = WeaponEncoding<Encoding_t>(game);
        if (value < 0 || static_cast<std::size_t>(value) >= encoding.size())
            return std::unexpected(std::format("its {} {} is not one {} defines", Encoding_t::WHAT, value, WeaponGameName(game)));
        return encoding[static_cast<std::size_t>(value)];
    }

    template<typename Encoding_t> std::expected<int, std::string> EncodeWeaponValue(const WeaponGame game, const typename Encoding_t::Meaning_t meaning)
    {
        const auto encoding = WeaponEncoding<Encoding_t>(game);
        for (auto index = 0u; index < encoding.size(); index++)
        {
            if (encoding[index] == meaning)
                return static_cast<int>(index);
        }
        return std::unexpected(
            std::format("its {} \"{}\" has no {} counterpart", Encoding_t::WHAT, WeaponMeaningName<Encoding_t>(meaning), WeaponGameName(game)));
    }

    template<typename Encoding_t> std::expected<int, std::string> TranslateWeaponValue(const WeaponGame from, const WeaponGame to, const int value)
    {
        const auto meaning = DecodeWeaponValue<Encoding_t>(from, value);
        if (!meaning)
            return std::unexpected(meaning.error());
        return EncodeWeaponValue<Encoding_t>(to, *meaning);
    }

    constexpr float OOPosAnimLength(const int transitionTime, const float fallback)
    {
        if (transitionTime <= 0)
            return fallback;
        return 1.0f / static_cast<float>(transitionTime);
    }

    constexpr float OO_POS_ANIM_LENGTH_IN_FALLBACK = 1.0f / 300.0f;
    constexpr float OO_POS_ANIM_LENGTH_OUT_FALLBACK = 1.0f / 500.0f;
    constexpr float CG_FOV_MINIMUM = 65.0f;

    inline std::optional<std::string> CheckAdsZoomFov(const float adsZoomFov, const bool aimDownSight)
    {
        if (!aimDownSight || adsZoomFov <= CG_FOV_MINIMUM)
            return std::nullopt;
        return std::format("it aims down the sight with an adsZoomFov of {}, above the cg_fov minimum of {}: IW4 zooms toward the lower of cg_fov "
                           "and adsZoomFov, IW3 toward adsZoomFov",
                           adsZoomFov,
                           CG_FOV_MINIMUM);
    }

    constexpr float MAX_DAMAGE_RANGE_DEFAULT = 999999.0f;
    constexpr float MIN_DAMAGE_RANGE_DEFAULT = 999999.12f;

    struct CompiledWeaponTiming
    {
        int m_ads_trans_in_time;
        int m_ads_trans_out_time;
        float m_oo_pos_anim_length[2];
        float m_min_damage_range;
        float m_max_damage_range;
    };

    inline std::expected<void, std::string> CheckCompiledWeaponTiming(const CompiledWeaponTiming& timing)
    {
        const auto in = OOPosAnimLength(timing.m_ads_trans_in_time, OO_POS_ANIM_LENGTH_IN_FALLBACK);
        const auto out = OOPosAnimLength(timing.m_ads_trans_out_time, OO_POS_ANIM_LENGTH_OUT_FALLBACK);
        if (timing.m_oo_pos_anim_length[0] != in)
            return std::unexpected(std::format("its ADS transition in scale {} is not 1 / {} ms as its compiler derives it ({})",
                                               timing.m_oo_pos_anim_length[0],
                                               timing.m_ads_trans_in_time,
                                               in));
        if (timing.m_oo_pos_anim_length[1] != out)
            return std::unexpected(std::format("its ADS transition out scale {} is not 1 / {} ms as its compiler derives it ({})",
                                               timing.m_oo_pos_anim_length[1],
                                               timing.m_ads_trans_out_time,
                                               out));
        if (!(timing.m_max_damage_range > 0.0f))
            return std::unexpected(std::format("its maximum damage range {} is not positive, as its compiler leaves it", timing.m_max_damage_range));
        if (!(timing.m_min_damage_range > 0.0f))
            return std::unexpected(std::format("its minimum damage range {} is not positive, as its compiler leaves it", timing.m_min_damage_range));
        return {};
    }
} // namespace porting::iw3_iw4
