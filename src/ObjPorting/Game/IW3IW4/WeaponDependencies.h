#pragma once

#include "Game/IAsset.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3/Weapon/WeaponFields.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/Weapon/WeaponFields.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace porting::iw3_iw4
{
    enum class WeaponReference : std::uint8_t
    {
        POINTER,
        NAME,
    };

    struct WeaponDependency
    {
        asset_type_t m_type;
        std::string m_name;
        std::string m_field;
        WeaponReference m_reference;
        const void* m_pointer;
    };

    template<typename Game_t> struct WeaponDependencyGame;

    template<> struct WeaponDependencyGame<IW3::WeaponDef>
    {
        using Def_t = IW3::WeaponDef;
        using Fx_t = IW3::FxEffectDef;
        using XModel_t = IW3::XModel;
        using Material_t = IW3::Material;
        using Sound_t = IW3::SndAliasCustom;
        using PhysCollmap_t = void;
        using Tracer_t = void;
        static constexpr auto SURFACES = static_cast<std::size_t>(IW3::SURF_TYPE_NUM);
        static constexpr auto FX = IW3::ASSET_TYPE_FX;
        static constexpr auto XMODEL = IW3::ASSET_TYPE_XMODEL;
        static constexpr auto MATERIAL = IW3::ASSET_TYPE_MATERIAL;
        static constexpr auto SOUND = IW3::ASSET_TYPE_SOUND;
        static constexpr auto XANIM = IW3::ASSET_TYPE_XANIMPARTS;
        static constexpr auto PHYS_COLLMAP = IW3::ASSET_TYPE_COUNT;
        static constexpr auto TRACER = IW3::ASSET_TYPE_COUNT;
        static constexpr auto CSPFT_FX = IW3::CSPFT_FX;
        static constexpr auto CSPFT_XMODEL = IW3::CSPFT_XMODEL;
        static constexpr auto CSPFT_MATERIAL = IW3::CSPFT_MATERIAL;
        static constexpr auto CSPFT_SOUND = IW3::CSPFT_SOUND;
        static constexpr auto CSPFT_PHYS_COLLMAP = -1;
        static constexpr auto CSPFT_TRACER = -1;
        static constexpr auto WFT_ANIM_NAME = IW3::WFT_ANIM_NAME;
        static constexpr auto WFT_BOUNCE_SOUND = IW3::WFT_BOUNCE_SOUND;

        static std::span<const IW3::cspField_t> Fields()
        {
            return IW3::weapon_fields;
        }
    };

    template<> struct WeaponDependencyGame<IW4::WeaponCompleteDef>
    {
        using Def_t = IW4::WeaponCompleteDef;
        using Fx_t = IW4::FxEffectDef;
        using XModel_t = IW4::XModel;
        using Material_t = IW4::Material;
        using Sound_t = IW4::SndAliasCustom;
        using PhysCollmap_t = IW4::PhysCollmap;
        using Tracer_t = IW4::TracerDef;
        static constexpr auto SURFACES = static_cast<std::size_t>(IW4::SURF_TYPE_NUM);
        static constexpr auto FX = IW4::ASSET_TYPE_FX;
        static constexpr auto XMODEL = IW4::ASSET_TYPE_XMODEL;
        static constexpr auto MATERIAL = IW4::ASSET_TYPE_MATERIAL;
        static constexpr auto SOUND = IW4::ASSET_TYPE_SOUND;
        static constexpr auto XANIM = IW4::ASSET_TYPE_XANIMPARTS;
        static constexpr auto PHYS_COLLMAP = IW4::ASSET_TYPE_PHYSCOLLMAP;
        static constexpr auto TRACER = IW4::ASSET_TYPE_TRACER;
        static constexpr auto CSPFT_FX = IW4::CSPFT_FX;
        static constexpr auto CSPFT_XMODEL = IW4::CSPFT_XMODEL;
        static constexpr auto CSPFT_MATERIAL = IW4::CSPFT_MATERIAL;
        static constexpr auto CSPFT_SOUND = IW4::CSPFT_SOUND;
        static constexpr auto CSPFT_PHYS_COLLMAP = IW4::CSPFT_PHYS_COLLMAP;
        static constexpr auto CSPFT_TRACER = IW4::CSPFT_TRACER;
        static constexpr auto WFT_ANIM_NAME = IW4::WFT_ANIM_NAME;
        static constexpr auto WFT_BOUNCE_SOUND = IW4::WFT_BOUNCE_SOUND;

        static std::span<const IW4::cspField_t> Fields()
        {
            return IW4::weapon_fields;
        }
    };

    inline std::unique_ptr<IW4::WeaponFullDef> FullWeaponDef(const IW4::WeaponCompleteDef& complete)
    {
        auto full = std::make_unique<IW4::WeaponFullDef>();
        full->weapCompleteDef = complete;
        if (complete.weapDef)
        {
            full->weapDef = *complete.weapDef;
            full->weapCompleteDef.weapDef = &full->weapDef;
        }
        const auto copy = [](auto& destination, const auto* source)
        {
            if (source)
                std::memcpy(destination, source, sizeof(destination));
        };
        copy(full->hideTags, complete.hideTags);
        copy(full->szXAnims, complete.szXAnims);
        if (complete.weapDef)
        {
            const auto& def = *complete.weapDef;
            copy(full->gunXModel, def.gunXModel);
            copy(full->szXAnimsRightHanded, def.szXAnimsRightHanded);
            copy(full->szXAnimsLeftHanded, def.szXAnimsLeftHanded);
            copy(full->notetrackSoundMapKeys, def.notetrackSoundMapKeys);
            copy(full->notetrackSoundMapValues, def.notetrackSoundMapValues);
            copy(full->notetrackRumbleMapKeys, def.notetrackRumbleMapKeys);
            copy(full->notetrackRumbleMapValues, def.notetrackRumbleMapValues);
            copy(full->worldModel, def.worldModel);
            copy(full->parallelBounce, def.parallelBounce);
            copy(full->perpendicularBounce, def.perpendicularBounce);
            copy(full->locationDamageMultipliers, def.locationDamageMultipliers);
        }
        return full;
    }

    template<typename Def_t> std::vector<WeaponDependency> WeaponDependencies(const Def_t& weapon)
    {
        using Game = WeaponDependencyGame<Def_t>;
        std::unique_ptr<IW4::WeaponFullDef> full;
        const char* base;
        if constexpr (std::is_same_v<Def_t, IW4::WeaponCompleteDef>)
        {
            full = FullWeaponDef(weapon);
            base = reinterpret_cast<const char*>(full.get());
        }
        else
            base = reinterpret_cast<const char*>(&weapon);

        std::vector<WeaponDependency> dependencies;
        const auto add = [&dependencies](const asset_type_t type, const char* name, const char* field, const WeaponReference reference, const void* pointer)
        {
            if (name && name[0] == ',')
                name++;
            if (name && name[0])
                dependencies.emplace_back(WeaponDependency{type, name, field, reference, pointer});
        };
        for (const auto& field : Game::Fields())
        {
            const auto* at = base + field.iOffset;
            const auto type = field.iFieldType;
            if (type == Game::CSPFT_FX)
            {
                if (const auto* fx = *reinterpret_cast<const typename Game::Fx_t* const*>(at))
                    add(Game::FX, fx->name, field.szName, WeaponReference::POINTER, fx);
            }
            else if (type == Game::CSPFT_XMODEL)
            {
                if (const auto* model = *reinterpret_cast<const typename Game::XModel_t* const*>(at))
                    add(Game::XMODEL, model->name, field.szName, WeaponReference::POINTER, model);
            }
            else if (type == Game::CSPFT_MATERIAL)
            {
                if (const auto* material = *reinterpret_cast<const typename Game::Material_t* const*>(at))
                    add(Game::MATERIAL, material->info.name, field.szName, WeaponReference::POINTER, material);
            }
            else if (type == Game::CSPFT_SOUND)
            {
                if (const auto* sound = reinterpret_cast<const typename Game::Sound_t*>(at)->name)
                    add(Game::SOUND, sound->soundName, field.szName, WeaponReference::NAME, nullptr);
            }
            else if (type == Game::CSPFT_PHYS_COLLMAP)
            {
                if constexpr (!std::is_void_v<typename Game::PhysCollmap_t>)
                {
                    if (const auto* collmap = *reinterpret_cast<const typename Game::PhysCollmap_t* const*>(at))
                        add(Game::PHYS_COLLMAP, collmap->name, field.szName, WeaponReference::POINTER, collmap);
                }
            }
            else if (type == Game::CSPFT_TRACER)
            {
                if constexpr (!std::is_void_v<typename Game::Tracer_t>)
                {
                    if (const auto* tracer = *reinterpret_cast<const typename Game::Tracer_t* const*>(at))
                        add(Game::TRACER, tracer->name, field.szName, WeaponReference::POINTER, tracer);
                }
            }
            else if (type == Game::WFT_ANIM_NAME)
                add(Game::XANIM, *reinterpret_cast<const char* const*>(at), field.szName, WeaponReference::NAME, nullptr);
            else if (type == Game::WFT_BOUNCE_SOUND)
            {
                if (const auto* bounce = *reinterpret_cast<const typename Game::Sound_t* const*>(at))
                {
                    for (auto surface = 0u; surface < Game::SURFACES; surface++)
                    {
                        if (bounce[surface].name)
                            add(Game::SOUND, bounce[surface].name->soundName, field.szName, WeaponReference::NAME, nullptr);
                    }
                }
            }
        }
        return dependencies;
    }
} // namespace porting::iw3_iw4
