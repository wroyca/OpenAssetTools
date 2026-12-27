#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3/Weapon/WeaponFields.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/Weapon/WeaponFields.h"
#include "WeaponTransfer.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace porting::iw3_iw4
{
    inline constexpr std::array OPEN_WEAPON_KEYS{
        "accuracy",
        "adsViewErrorMax",
        "adsViewErrorMin",
        "aimPadding",
        "AIOverlayDescription",
        "aiSpread",
        "aiVsAiAccuracyGraph",
        "aiVsPlayerAccuracyGraph",
        "animHorRotateInc",
        "autoAimRange",
        "bottomArc",
        "dropHintString",
        "hipReticleSidePos",
        "hipSpreadTurnAdd",
        "horizViewJitter",
        "leftArc",
        "maxRange",
        "maxSteeringAccel",
        "modeName",
        "pitchConvergenceTime",
        "playerPositionDist",
        "playerSpread",
        "projectileCurvature",
        "projIgnitionDelay",
        "proneMoveMinSpeed",
        "proneRotMinSpeed",
        "rightArc",
        "script",
        "suppressionTime",
        "timeToAccelerate",
        "topArc",
        "useHintString",
        "vertViewJitter",
        "yawConvergenceTime",
    };

    inline constexpr std::array IW3_TURRET_COMPARED_WEAPON_KEYS{
        "accuracy",
        "aiSpread",
        "animHorRotateInc",
        "autoAimRange",
        "bottomArc",
        "dropHintString",
        "horizViewJitter",
        "leftArc",
        "maxRange",
        "pitchConvergenceTime",
        "playerPositionDist",
        "playerSpread",
        "rightArc",
        "script",
        "suppressionTime",
        "topArc",
        "useHintString",
        "vertViewJitter",
        "yawConvergenceTime",
    };

    inline constexpr std::array IW3_COMPARED_WEAPON_KEYS{
        "aimPadding",
        "autoAimRange",
    };

    inline bool IsComparedIw3WeaponKey(const std::string_view key)
    {
        return std::ranges::find(IW3_COMPARED_WEAPON_KEYS, key) != IW3_COMPARED_WEAPON_KEYS.end();
    }

    inline bool IsComparedIw3TurretWeaponKey(const std::string_view key)
    {
        return std::ranges::find(IW3_TURRET_COMPARED_WEAPON_KEYS, key) != IW3_TURRET_COMPARED_WEAPON_KEYS.end();
    }

    inline std::optional<std::string> CheckAdsBobFactor(const std::string_view key, const bool zero, const bool overlayReticle)
    {
        if (key != "adsBobFactor" || zero || !overlayReticle)
            return std::nullopt;
        return "it has an overlay reticle, whose bob the two engines scale in ways not compared";
    }

    inline constexpr std::array IW3_PC_UNREAD_RUMBLE_KEYS{
        "fireRumble",
        "meleeImpactRumble",
    };

    inline bool IsOpenWeaponKey(const std::string_view key)
    {
        return std::ranges::find(OPEN_WEAPON_KEYS, key) != OPEN_WEAPON_KEYS.end();
    }

    inline constexpr std::array IW4_TO_IW3_OPEN_WEAPON_KEYS{
        "minVertTurnSpeed",
        "minPlayerDamage",
        "minHorTurnSpeed",
        "maxVertTurnSpeed",
        "maxHorTurnSpeed",
        "projectileSpeedForward",
        "hipGunKickReducedKickBullets",
        "adsSpread",
        "adsGunKickReducedKickBullets",
        "adsAimPitch",
        "destabilizationCurvatureMax",
        "destabilizationRateTime",
        "destabilizeDistance",
        "projectileActivateDist",
        "projectileBlue",
        "projectileGreen",
        "projectileLifetime",
        "projectileRed",
        "reloadAmmoAdd",
        "reloadEndTime",
        "reloadShowRocketTime",
        "reloadStartAdd",
        "reloadStartAddTime",
        "reloadStartTime",
    };

    inline bool IsOpenIw4ToIw3WeaponKey(const std::string_view key)
    {
        return IsOpenWeaponKey(key) || std::ranges::find(IW4_TO_IW3_OPEN_WEAPON_KEYS, key) != IW4_TO_IW3_OPEN_WEAPON_KEYS.end();
    }

    template<typename Field_t> const Field_t* FindWeaponField(const std::span<const Field_t> fields, const std::string_view name)
    {
        const auto found = std::ranges::find_if(fields,
                                                [name](const Field_t& field)
                                                {
                                                    return name == field.szName;
                                                });
        return found == fields.end() ? nullptr : &*found;
    }

    inline const IW3::cspField_t* FindIw3WeaponField(const std::string_view name)
    {
        return FindWeaponField<IW3::cspField_t>(IW3::weapon_fields, name);
    }

    inline const IW4::cspField_t* FindIw4WeaponField(const std::string_view name)
    {
        return FindWeaponField<IW4::cspField_t>(IW4::weapon_fields, name);
    }

    template<typename T> T& WeaponFieldAt(void* base, const int offset)
    {
        return *reinterpret_cast<T*>(static_cast<char*>(base) + offset);
    }

    template<typename T> const T& WeaponFieldAt(const void* base, const int offset)
    {
        return *reinterpret_cast<const T*>(static_cast<const char*>(base) + offset);
    }

    inline bool IsEmptyWeaponString(const char* value)
    {
        return !value || !value[0];
    }

    template<std::size_t Count> bool IsZeroScriptStrings(const void* at)
    {
        const auto* values = static_cast<const std::uint16_t*>(at);
        return std::all_of(values,
                           values + Count,
                           [](const std::uint16_t value)
                           {
                               return value == 0;
                           });
    }

    inline bool IsZeroIw3WeaponField(const void* base, const IW3::cspField_t& field)
    {
        const auto* at = static_cast<const char*>(base) + field.iOffset;
        switch (field.iFieldType)
        {
        case IW3::CSPFT_STRING:
        case IW3::CSPFT_STRING_MAX_STRING_CHARS:
        case IW3::CSPFT_STRING_MAX_QPATH:
        case IW3::CSPFT_STRING_MAX_OSPATH:
        case IW3::WFT_ANIM_NAME:
            return IsEmptyWeaponString(*reinterpret_cast<const char* const*>(at));
        case IW3::CSPFT_FLOAT:
            return *reinterpret_cast<const float*>(at) == 0.0f;
        case IW3::CSPFT_FX:
        case IW3::CSPFT_XMODEL:
        case IW3::CSPFT_MATERIAL:
        case IW3::WFT_BOUNCE_SOUND:
            return *reinterpret_cast<const void* const*>(at) == nullptr;
        case IW3::CSPFT_SOUND:
        {
            const auto* name = reinterpret_cast<const IW3::SndAliasCustom*>(at)->name;
            return !name || IsEmptyWeaponString(name->soundName);
        }
        case IW3::WFT_HIDETAGS:
            return IsZeroScriptStrings<std::extent_v<decltype(IW3::WeaponDef::hideTags)>>(at);
        case IW3::WFT_NOTETRACKSOUNDMAP:
            return IsZeroScriptStrings<std::extent_v<decltype(IW3::WeaponDef::notetrackSoundMapKeys)>>(at);
        default:
            return *reinterpret_cast<const int*>(at) == 0;
        }
    }

    inline bool IsZeroIw4WeaponField(const IW4::WeaponFullDef& base, const IW4::cspField_t& field)
    {
        const auto* at = reinterpret_cast<const char*>(&base) + field.iOffset;
        switch (field.iFieldType)
        {
        case IW4::CSPFT_STRING:
        case IW4::CSPFT_STRING_MAX_STRING_CHARS:
        case IW4::CSPFT_STRING_MAX_QPATH:
        case IW4::CSPFT_STRING_MAX_OSPATH:
        case IW4::WFT_ANIM_NAME:
            return IsEmptyWeaponString(*reinterpret_cast<const char* const*>(at));
        case IW4::CSPFT_BOOL:
            return !*reinterpret_cast<const bool*>(at);
        case IW4::CSPFT_FLOAT:
        case IW4::CSPFT_MPH_TO_INCHES_PER_SEC:
            return *reinterpret_cast<const float*>(at) == 0.0f;
        case IW4::CSPFT_FX:
        case IW4::CSPFT_XMODEL:
        case IW4::CSPFT_MATERIAL:
        case IW4::CSPFT_PHYS_COLLMAP:
        case IW4::CSPFT_TRACER:
        case IW4::WFT_BOUNCE_SOUND:
            return *reinterpret_cast<const void* const*>(at) == nullptr;
        case IW4::CSPFT_SOUND:
        {
            const auto* name = reinterpret_cast<const IW4::SndAliasCustom*>(at)->name;
            return !name || IsEmptyWeaponString(name->soundName);
        }
        case IW4::WFT_HIDETAGS:
            return IsZeroScriptStrings<std::extent_v<decltype(IW4::WeaponFullDef::hideTags)>>(at);
        case IW4::WFT_NOTETRACKSOUNDMAP:
        case IW4::WFT_NOTETRACKRUMBLEMAP:
            return IsZeroScriptStrings<std::extent_v<decltype(IW4::WeaponFullDef::notetrackSoundMapKeys)>>(at);
        default:
            return *reinterpret_cast<const int*>(at) == 0;
        }
    }

    template<typename Encoding_t>
    std::expected<void, std::string> TranslateWeaponField(const WeaponGame from, const WeaponGame to, const void* source, void* destination)
    {
        const auto value = TranslateWeaponValue<Encoding_t>(from, to, *static_cast<const int*>(source));
        if (!value)
            return std::unexpected(value.error());
        *static_cast<int*>(destination) = *value;
        return {};
    }

    enum class WeaponEnumKind : std::uint8_t
    {
        WEAPON_TYPE,
        WEAPON_CLASS,
        OVERLAY_RETICLE,
        PENETRATE,
        IMPACT,
        STANCE,
        PROJECTILE_EXPLOSION,
        OFFHAND,
        PLAYER_ANIM_TYPE,
        ACTIVE_RETICLE,
        GUIDED_MISSILE,
        STICKINESS,
        OVERLAY_INTERFACE,
        INVENTORY,
        FIRE,
        AMMO_COUNTER_CLIP,
        ICON_RATIO,
    };

    inline std::optional<WeaponEnumKind> Iw3WeaponEnumKind(const int fieldType)
    {
        switch (fieldType)
        {
        case IW3::WFT_WEAPONTYPE:
            return WeaponEnumKind::WEAPON_TYPE;
        case IW3::WFT_WEAPONCLASS:
            return WeaponEnumKind::WEAPON_CLASS;
        case IW3::WFT_OVERLAYRETICLE:
            return WeaponEnumKind::OVERLAY_RETICLE;
        case IW3::WFT_PENETRATE_TYPE:
            return WeaponEnumKind::PENETRATE;
        case IW3::WFT_IMPACT_TYPE:
            return WeaponEnumKind::IMPACT;
        case IW3::WFT_STANCE:
            return WeaponEnumKind::STANCE;
        case IW3::WFT_PROJ_EXPLOSION:
            return WeaponEnumKind::PROJECTILE_EXPLOSION;
        case IW3::WFT_OFFHAND_CLASS:
            return WeaponEnumKind::OFFHAND;
        case IW3::WFT_ANIMTYPE:
            return WeaponEnumKind::PLAYER_ANIM_TYPE;
        case IW3::WFT_ACTIVE_RETICLE_TYPE:
            return WeaponEnumKind::ACTIVE_RETICLE;
        case IW3::WFT_GUIDED_MISSILE_TYPE:
            return WeaponEnumKind::GUIDED_MISSILE;
        case IW3::WFT_STICKINESS:
            return WeaponEnumKind::STICKINESS;
        case IW3::WFT_OVERLAYINTERFACE:
            return WeaponEnumKind::OVERLAY_INTERFACE;
        case IW3::WFT_INVENTORYTYPE:
            return WeaponEnumKind::INVENTORY;
        case IW3::WFT_FIRETYPE:
            return WeaponEnumKind::FIRE;
        case IW3::WFT_AMMOCOUNTER_CLIPTYPE:
            return WeaponEnumKind::AMMO_COUNTER_CLIP;
        case IW3::WFT_ICONRATIO_HUD:
        case IW3::WFT_ICONRATIO_AMMOCOUNTER:
        case IW3::WFT_ICONRATIO_KILL:
        case IW3::WFT_ICONRATIO_DPAD:
            return WeaponEnumKind::ICON_RATIO;
        default:
            return std::nullopt;
        }
    }

    inline std::optional<WeaponEnumKind> Iw4WeaponEnumKind(const int fieldType)
    {
        switch (fieldType)
        {
        case IW4::WFT_WEAPONTYPE:
            return WeaponEnumKind::WEAPON_TYPE;
        case IW4::WFT_WEAPONCLASS:
            return WeaponEnumKind::WEAPON_CLASS;
        case IW4::WFT_OVERLAYRETICLE:
            return WeaponEnumKind::OVERLAY_RETICLE;
        case IW4::WFT_PENETRATE_TYPE:
            return WeaponEnumKind::PENETRATE;
        case IW4::WFT_IMPACT_TYPE:
            return WeaponEnumKind::IMPACT;
        case IW4::WFT_STANCE:
            return WeaponEnumKind::STANCE;
        case IW4::WFT_PROJ_EXPLOSION:
            return WeaponEnumKind::PROJECTILE_EXPLOSION;
        case IW4::WFT_OFFHAND_CLASS:
            return WeaponEnumKind::OFFHAND;
        case IW4::WFT_ANIMTYPE:
            return WeaponEnumKind::PLAYER_ANIM_TYPE;
        case IW4::WFT_ACTIVE_RETICLE_TYPE:
            return WeaponEnumKind::ACTIVE_RETICLE;
        case IW4::WFT_GUIDED_MISSILE_TYPE:
            return WeaponEnumKind::GUIDED_MISSILE;
        case IW4::WFT_STICKINESS:
            return WeaponEnumKind::STICKINESS;
        case IW4::WFT_OVERLAYINTERFACE:
            return WeaponEnumKind::OVERLAY_INTERFACE;
        case IW4::WFT_INVENTORYTYPE:
            return WeaponEnumKind::INVENTORY;
        case IW4::WFT_FIRETYPE:
            return WeaponEnumKind::FIRE;
        case IW4::WFT_AMMOCOUNTER_CLIPTYPE:
            return WeaponEnumKind::AMMO_COUNTER_CLIP;
        case IW4::WFT_ICONRATIO_HUD:
        case IW4::WFT_ICONRATIO_PICKUP:
        case IW4::WFT_ICONRATIO_AMMOCOUNTER:
        case IW4::WFT_ICONRATIO_KILL:
        case IW4::WFT_ICONRATIO_DPAD:
            return WeaponEnumKind::ICON_RATIO;
        default:
            return std::nullopt;
        }
    }

    inline std::expected<void, std::string>
        TranslateWeaponEnumField(const WeaponEnumKind kind, const WeaponGame from, const WeaponGame to, const void* source, void* destination)
    {
        switch (kind)
        {
        case WeaponEnumKind::WEAPON_TYPE:
            return TranslateWeaponField<WeaponTypeEncoding>(from, to, source, destination);
        case WeaponEnumKind::WEAPON_CLASS:
            return TranslateWeaponField<WeaponClassEncoding>(from, to, source, destination);
        case WeaponEnumKind::OVERLAY_RETICLE:
            return TranslateWeaponField<WeaponOverlayReticleEncoding>(from, to, source, destination);
        case WeaponEnumKind::PENETRATE:
            return TranslateWeaponField<WeaponPenetrateEncoding>(from, to, source, destination);
        case WeaponEnumKind::IMPACT:
            return TranslateWeaponField<WeaponImpactEncoding>(from, to, source, destination);
        case WeaponEnumKind::STANCE:
            return TranslateWeaponField<WeaponStanceEncoding>(from, to, source, destination);
        case WeaponEnumKind::PROJECTILE_EXPLOSION:
            return TranslateWeaponField<WeaponProjectileExplosionEncoding>(from, to, source, destination);
        case WeaponEnumKind::OFFHAND:
            return TranslateWeaponField<WeaponOffhandEncoding>(from, to, source, destination);
        case WeaponEnumKind::PLAYER_ANIM_TYPE:
            return TranslateWeaponField<PlayerAnimTypeEncoding>(from, to, source, destination);
        case WeaponEnumKind::ACTIVE_RETICLE:
            return TranslateWeaponField<WeaponActiveReticleEncoding>(from, to, source, destination);
        case WeaponEnumKind::GUIDED_MISSILE:
            return TranslateWeaponField<WeaponGuidedMissileEncoding>(from, to, source, destination);
        case WeaponEnumKind::STICKINESS:
            return TranslateWeaponField<WeaponStickinessEncoding>(from, to, source, destination);
        case WeaponEnumKind::OVERLAY_INTERFACE:
            return TranslateWeaponField<WeaponOverlayInterfaceEncoding>(from, to, source, destination);
        case WeaponEnumKind::INVENTORY:
            return TranslateWeaponField<WeaponInventoryEncoding>(from, to, source, destination);
        case WeaponEnumKind::FIRE:
            return TranslateWeaponField<WeaponFireEncoding>(from, to, source, destination);
        case WeaponEnumKind::AMMO_COUNTER_CLIP:
            return TranslateWeaponField<WeaponAmmoCounterClipEncoding>(from, to, source, destination);
        case WeaponEnumKind::ICON_RATIO:
            return TranslateWeaponField<WeaponIconRatioEncoding>(from, to, source, destination);
        }
        return std::unexpected("its enumeration kind is unknown");
    }

    inline bool IsPoolNameKey(const std::string_view key)
    {
        return key == "ammoName" || key == "clipName" || key == "sharedAmmoCapName";
    }

    inline int Iw4ClassStunMilliseconds(const WeaponClass weaponClass)
    {
        return weaponClass == WeaponClass::TURRET || weaponClass == WeaponClass::NON_PLAYER ? 0 : 500;
    }

    template<typename T> bool IsIw4WeaponFieldOf(const int fieldType)
    {
        if constexpr (std::is_same_v<T, bool>)
            return fieldType == IW4::CSPFT_BOOL;
        else if constexpr (std::is_same_v<T, float>)
            return fieldType == IW4::CSPFT_FLOAT;
        else if constexpr (std::is_same_v<T, int>)
            return fieldType == IW4::CSPFT_INT || fieldType == IW4::CSPFT_MILLISECONDS;
        else
            return false;
    }
} // namespace porting::iw3_iw4
