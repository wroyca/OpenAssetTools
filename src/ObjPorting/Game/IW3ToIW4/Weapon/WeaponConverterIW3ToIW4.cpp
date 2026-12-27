#include "WeaponConverterIW3ToIW4.h"

#include "Game/IW3IW4/AmmoPools.h"
#include "Game/IW3IW4/DroppedClip.h"
#include "Game/IW3IW4/NotetrackSoundCorrection.h"
#include "Game/IW3IW4/WeaponCompatibility.h"
#include "Game/IW3IW4/WeaponDependencies.h"
#include "Game/IW3IW4/WeaponFieldTransfer.h"
#include "Game/IW3IW4/WeaponTransfer.h"
#include "Porting/ScriptStringTranslation.h"

#include <cassert>
#include <cctype>
#include <format>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        std::string ScriptStringValue(const Zone& zone, const scr_string_t value)
        {
            if (!value || value >= zone.m_script_strings.Count())
                return {};
            auto isNull = false;
            const auto& text = zone.m_script_strings.Value(value, isNull);
            return isNull ? std::string() : text;
        }

        class WeaponConversion
        {
        public:
            WeaponConversion(const IW3::WeaponDef& source,
                             const Zone& sourceZone,
                             ConversionContext& conversion,
                             AssetRegistration<IW4::AssetWeapon>& registration)
                : m_source(source),
                  m_source_zone(sourceZone),
                  m_conversion(conversion),
                  m_registration(registration),
                  m_memory(conversion.GetMemory()),
                  m_weapon(m_memory.Alloc<IW4::WeaponFullDef>())
            {
            }

            std::expected<IW4::WeaponCompleteDef*, std::string> Convert()
            {
                Link();

                if (auto error = CheckSource())
                    return std::unexpected(*error);

                if (auto error = PlanAmmoPools())
                    return std::unexpected(*error);

                for (const auto& field : IW3::weapon_fields)
                {
                    if (auto error = TransferField(field))
                        return std::unexpected(std::format("its {}: {}", field.szName, *error));
                }

                if (auto error = SetDestinationOnlyFields())
                    return std::unexpected(*error);

                SetKeylessFields();
                return &m_weapon->weapCompleteDef;
            }

        private:
            void Link() const
            {
                auto& weapon = *m_weapon;
                weapon.weapCompleteDef.weapDef = &weapon.weapDef;
                weapon.weapCompleteDef.hideTags = weapon.hideTags;
                weapon.weapCompleteDef.szXAnims = weapon.szXAnims;
                weapon.weapDef.gunXModel = weapon.gunXModel;
                weapon.weapDef.szXAnimsRightHanded = weapon.szXAnimsRightHanded;
                weapon.weapDef.szXAnimsLeftHanded = weapon.szXAnimsLeftHanded;
                weapon.weapDef.notetrackSoundMapKeys = weapon.notetrackSoundMapKeys;
                weapon.weapDef.notetrackSoundMapValues = weapon.notetrackSoundMapValues;
                weapon.weapDef.notetrackRumbleMapKeys = weapon.notetrackRumbleMapKeys;
                weapon.weapDef.notetrackRumbleMapValues = weapon.notetrackRumbleMapValues;
                weapon.weapDef.worldModel = weapon.worldModel;
                weapon.weapDef.parallelBounce = weapon.parallelBounce;
                weapon.weapDef.perpendicularBounce = weapon.perpendicularBounce;
                weapon.weapDef.locationDamageMultipliers = weapon.locationDamageMultipliers;

                for (const auto& field : IW4::weapon_fields)
                {
                    if (field.iFieldType == IW4::CSPFT_STRING || field.iFieldType == IW4::WFT_ANIM_NAME)
                        WeaponFieldAt<const char*>(m_weapon, field.iOffset) = "";
                }
            }

            [[nodiscard]] std::optional<std::string> CheckSource()
            {
                const auto& source = m_source;
                const auto timing = CheckCompiledWeaponTiming({
                    source.iAdsTransInTime,
                    source.iAdsTransOutTime,
                    {source.fOOPosAnimLength[0], source.fOOPosAnimLength[1]},
                    source.fMinDamageRange,
                    source.fMaxDamageRange
                });
                if (!timing)
                    return timing.error();

                const auto type = DecodeWeaponValue<WeaponTypeEncoding>(WeaponGame::IW3, source.weapType);
                if (!type)
                    return type.error();
                if (*type == WeaponType::BULLET)
                {
                    if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_TRACER, IW4::ASSET_TYPE_WEAPON))
                        return std::format("it fires bullets: IW3 draws a tracer for a random share of them (cg_tracerchance), where IW4 draws one every "
                                           "drawInterval shots of the weapon's tracer, or none, and {}",
                                           *error);
                    m_compatibility.m_iw3_tracer = Iw3Tracer{IW3_TRACER_CHANCE, IW3_FIRST_PERSON_TRACER_CHANCE};
                }

                const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, source.weapClass);
                if (!weaponClass)
                    return weaponClass.error();
                if (*weaponClass == WeaponClass::TURRET)
                {
                    if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_TURRET_USE, IW4::ASSET_TYPE_WEAPON))
                        return std::format("it is a turret: IW4 refuses its use to a player standing more than 16 units above it (0x14018ECF8), which IW3 "
                                           "doesn't (0x4BD770), and {}",
                                           *error);
                    m_compatibility.m_iw3_turret_use = true;
                }

                const auto stickiness = DecodeWeaponValue<WeaponStickinessEncoding>(WeaponGame::IW3, source.stickiness);
                if (!stickiness)
                    return stickiness.error();
                if (*stickiness != WeaponStickiness::NONE)
                {
                    if (source.timedDetonation)
                        return std::format("its stickiness \"{}\" with a timed detonation: IW4 draws the grenade indicator of a sticky grenade by other "
                                           "rules (0x1400A8224), IW3 draws it as for any grenade (0x42B300)",
                                           WeaponMeaningName<WeaponStickinessEncoding>(*stickiness));
                    if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_STICKINESS, IW4::ASSET_TYPE_WEAPON))
                        return std::format("its stickiness \"{}\": IW4 records a client it hits as the projectile's ground entity, so that a projectile "
                                           "sticking to all explodes on the next frame (0x1401722BD), where IW3 records no client (0x4BECA1), and {}",
                                           WeaponMeaningName<WeaponStickinessEncoding>(*stickiness),
                                           *error);
                    m_compatibility.m_iw3_stickiness = true;
                }

                if (auto error = CheckAdsZoomFov(source.fAdsZoomFov, source.aimDownSight))
                    return error;

                if (auto error = CheckDestabilization(*type))
                    return error;

                if (auto error = CheckMissileFire(*type))
                    return error;

                if (source.aiVsAiAccuracyGraphKnots || source.aiVsPlayerAccuracyGraphKnots || source.originalAiVsAiAccuracyGraphKnots
                    || source.originalAiVsPlayerAccuracyGraphKnots)
                    return "it has accuracy graphs, whose consumers are not compared";

                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> PlanAmmoPools()
            {
                AmmoPoolScope scope{.m_source_game = "iw3", .m_destination_zone = m_conversion.GetDestinationZone().m_name, .m_namespace_zones = {}};
                for (const auto* zone : m_conversion.DestinationNamespaceZones())
                {
                    if (zone)
                        scope.m_namespace_zones.emplace_back(zone->m_name);
                }

                auto names = Iw3AmmoPoolNames(m_source, m_conversion.SourceZones(), scope);
                if (!names)
                    return std::format("its ammunition pools: {}", names.error());

                for (const auto& zones : {m_conversion.DestinationStockZones(), m_conversion.DestinationNamespaceZones()})
                {
                    for (const auto* zone : zones)
                    {
                        if (!zone)
                            continue;
                        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
                        {
                            if (asset->IsReference() || !asset->Asset() || !asset->Asset()->weapDef)
                                continue;
                            const auto& other = *asset->Asset()->weapDef;
                            for (const auto* used : {other.szAmmoName, other.szClipName, other.szSharedAmmoCapName})
                            {
                                if (!used)
                                    continue;
                                const auto folded = FoldPoolName(used);
                                for (const auto* planned : {&names->m_ammo, &names->m_clip, &names->m_shared_ammo_cap})
                                {
                                    if (!planned->empty() && FoldPoolName(*planned) == folded)
                                        return std::format("its ammunition pool \"{}\" is already a pool of IW4 weapon \"{}\" of zone \"{}\"",
                                                           *planned,
                                                           asset->m_name,
                                                           zone->m_name);
                                }
                            }
                        }
                    }
                }

                m_pools = std::move(*names);
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> CheckDestabilization(const WeaponType type)
            {
                const auto& source = m_source;
                const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, source.weapClass);
                if (!weaponClass)
                    return weaponClass.error();
                const auto guided = DecodeWeaponValue<WeaponGuidedMissileEncoding>(WeaponGame::IW3, source.guidedMissileType);
                if (!guided)
                    return guided.error();

                const auto rocket = type == WeaponType::PROJECTILE && *weaponClass != WeaponClass::GRENADE;
                const auto destabilizes = *guided == WeaponGuidedMissile::NONE && source.destabilizationRateTime != 0.0f;
                const auto iw3Destabilizes = destabilizes && rocket;
                const auto iw4Destabilizes = destabilizes && *weaponClass == WeaponClass::ROCKETLAUNCHER && (rocket || type == WeaponType::GRENADE);
                if (iw3Destabilizes && !iw4Destabilizes)
                    return "its missiles destabilize in IW3, which destabilizes every unguided rocket, where IW4 destabilizes only those of rocket "
                           "launchers";
                if (iw4Destabilizes && !iw3Destabilizes)
                    return "its grenades would destabilize in IW4, which destabilizes every unguided missile of a rocket launcher, where IW3 destabilizes "
                           "only rockets";
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> CheckMissileFire(const WeaponType type)
            {
                const auto& source = m_source;
                const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, source.weapClass);
                if (!weaponClass)
                    return weaponClass.error();

                const auto rocket = type == WeaponType::PROJECTILE && *weaponClass != WeaponClass::GRENADE;
                const auto grenade = type == WeaponType::GRENADE || (type == WeaponType::PROJECTILE && *weaponClass == WeaponClass::GRENADE);
                if (!rocket && !(grenade && source.iProjectileActivateDist != 0))
                    return std::nullopt;

                if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_MISSILE_FIRE, IW4::ASSET_TYPE_WEAPON))
                    return std::format("IW4 notifies its owner's scripts of every {} it fires (\"missile_fire\"), which IW3 doesn't, and {}",
                                       rocket ? "rocket" : "grenade that arms at a distance",
                                       *error);
                m_compatibility.m_iw3_missile_fire = true;
                return std::nullopt;
            }

            [[nodiscard]] bool IsComparedForSource(const std::string_view key) const
            {
                const auto type = DecodeWeaponValue<WeaponTypeEncoding>(WeaponGame::IW3, m_source.weapType);
                const auto guided = DecodeWeaponValue<WeaponGuidedMissileEncoding>(WeaponGame::IW3, m_source.guidedMissileType);
                if (key == "maxSteeringAccel")
                    return guided && *guided == WeaponGuidedMissile::NONE;
                if (IsComparedIw3WeaponKey(key))
                    return true;
                if (IsComparedIw3TurretWeaponKey(key))
                {
                    const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, m_source.weapClass);
                    return weaponClass && *weaponClass == WeaponClass::TURRET;
                }
                return false;
            }

            [[nodiscard]] std::optional<std::string> TransferField(const IW3::cspField_t& field)
            {
                const auto key = std::string_view(field.szName);
                const auto* destinationField = FindIw4WeaponField(key);
                if (!destinationField)
                    return "IW4 has no such key";

                const auto zero = IsZeroIw3WeaponField(&m_source, field);
                if (key == "adsAimPitch" && !zero)
                {
                    if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_ADS_CROSSHAIR, IW4::ASSET_TYPE_WEAPON))
                        return std::format("IW3 also moves the crosshair by it while aiming down the sight (0x42F1B0), which IW4 doesn't, and {}", *error);
                    m_compatibility.m_iw3_ads_crosshair = true;
                }
                if (IsOpenWeaponKey(key) && !zero && !IsComparedForSource(key))
                    return "its consumers in the two engines are not compared";
                if (auto error = CheckAdsBobFactor(key, zero, m_source.overlayReticle != 0))
                    return error;

                const auto* from = reinterpret_cast<const char*>(&m_source) + field.iOffset;
                auto* to = reinterpret_cast<char*>(m_weapon) + destinationField->iOffset;

                if (const auto kind = Iw3WeaponEnumKind(field.iFieldType))
                {
                    if (Iw4WeaponEnumKind(destinationField->iFieldType) != kind)
                        return "its IW4 key has another type";
                    if (auto result = TranslateWeaponEnumField(*kind, WeaponGame::IW3, WeaponGame::IW4, from, to); !result)
                        return result.error();
                    return std::nullopt;
                }

                switch (field.iFieldType)
                {
                case IW3::CSPFT_STRING:
                case IW3::CSPFT_STRING_MAX_STRING_CHARS:
                case IW3::CSPFT_STRING_MAX_QPATH:
                case IW3::CSPFT_STRING_MAX_OSPATH:
                    return TransferString(key, *reinterpret_cast<const char* const*>(from), *reinterpret_cast<const char**>(to));

                case IW3::CSPFT_INT:
                case IW3::CSPFT_MILLISECONDS:
                case IW3::CSPFT_FLOAT:
                    if (destinationField->iFieldType
                        != (field.iFieldType == IW3::CSPFT_INT            ? IW4::CSPFT_INT
                            : field.iFieldType == IW3::CSPFT_MILLISECONDS ? IW4::CSPFT_MILLISECONDS
                                                                          : IW4::CSPFT_FLOAT))
                        return "its IW4 key has another type";
                    std::memcpy(to, from, sizeof(int));
                    return std::nullopt;

                case IW3::CSPFT_QBOOLEAN:
                    if (destinationField->iFieldType != IW4::CSPFT_BOOL)
                        return "its IW4 key has another type";
                    *reinterpret_cast<bool*>(to) = *reinterpret_cast<const int*>(from) != 0;
                    return std::nullopt;

                case IW3::CSPFT_FX:
                    return TransferPointer<IW3::AssetFx, IW4::AssetFx>(from, to);

                case IW3::CSPFT_XMODEL:
                    return TransferPointer<IW3::AssetXModel, IW4::AssetXModel>(from, to);

                case IW3::CSPFT_MATERIAL:
                    return TransferPointer<IW3::AssetMaterial, IW4::AssetMaterial>(from, to);

                case IW3::CSPFT_SOUND:
                    return TransferSound(*reinterpret_cast<const IW3::SndAliasCustom*>(from), *reinterpret_cast<IW4::SndAliasCustom*>(to));

                case IW3::WFT_ANIM_NAME:
                    return TransferAnimation(*reinterpret_cast<const char* const*>(from), *reinterpret_cast<const char**>(to));

                case IW3::WFT_BOUNCE_SOUND:
                    return TransferBounceSounds(*reinterpret_cast<IW3::SndAliasCustom* const*>(from), *reinterpret_cast<IW4::SndAliasCustom**>(to));

                case IW3::WFT_HIDETAGS:
                    if (zero)
                        return std::nullopt;
                    return TransferHideTags();

                case IW3::WFT_NOTETRACKSOUNDMAP:
                    if (zero)
                        return std::nullopt;
                    return TransferNotetrackSounds();

                default:
                    return std::format("its field type {} is not handled", field.iFieldType);
                }
            }

            [[nodiscard]] std::optional<std::string> TransferHideTags()
            {
                const ScriptStringTranslation scriptStrings(m_source_zone, m_conversion.GetDestinationZone());
                for (auto index = 0uz; index < std::extent_v<decltype(m_source.hideTags)>; index++)
                {
                    if (!m_source.hideTags[index])
                        continue;
                    if (auto error = CheckHideTag(index))
                        return error;
                    const auto tag = scriptStrings.Translate(m_source.hideTags[index]);
                    if (!tag)
                        return std::format("tag {}: {}", index, tag.error());
                    m_weapon->hideTags[index] = *tag;
                    m_registration.AddScriptString(*tag);
                }
                return std::nullopt;
            }

            [[nodiscard]] bool IsHideTag(const std::string_view name) const
            {
                return std::ranges::any_of(m_source.hideTags,
                                           [this, name](const scr_string_t tag)
                                           {
                                               return tag && ScriptStringValue(m_source_zone, tag) == name;
                                           });
            }

            [[nodiscard]] std::optional<std::string> CheckHideTag(const std::size_t index)
            {
                const auto name = ScriptStringValue(m_source_zone, m_source.hideTags[index]);
                for (const auto* model : m_source.worldModel)
                {
                    if (!model)
                        continue;
                    for (auto bone = 0u; bone < model->numBones; bone++)
                    {
                        if (ScriptStringValue(m_source_zone, model->boneNames[bone]) == name)
                            return std::format("tag {} (\"{}\") is a bone of its world model {}, which IW4 hides on a dropped weapon and IW3 doesn't",
                                               index,
                                               name,
                                               model->name);
                    }
                }

                for (const auto* model : m_source.gunXModel)
                {
                    if (!model)
                        continue;
                    for (auto bone = static_cast<unsigned>(model->numRootBones); bone < model->numBones; bone++)
                    {
                        auto ancestor = bone;
                        while (ancestor >= model->numRootBones && model->parentList[ancestor - model->numRootBones] != 0)
                        {
                            ancestor -= model->parentList[ancestor - model->numRootBones];
                            if (ScriptStringValue(m_source_zone, model->boneNames[ancestor]) == name)
                                break;
                        }
                        const auto child = ScriptStringValue(m_source_zone, model->boneNames[bone]);
                        if (ScriptStringValue(m_source_zone, model->boneNames[ancestor]) != name || IsHideTag(child))
                            continue;
                        if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_HIDE_TAGS, IW4::ASSET_TYPE_WEAPON))
                            return std::format("tag {} (\"{}\") has the bone {} below it in its view model {}, which IW4 hides with it and IW3 doesn't, and {}",
                                               index,
                                               name,
                                               child,
                                               model->name,
                                               *error);
                        m_compatibility.m_iw3_hide_tags = true;
                    }
                }
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferNotetrackSounds()
            {
                const ScriptStringTranslation scriptStrings(m_source_zone, m_conversion.GetDestinationZone());
                auto& destinationStrings = m_conversion.GetDestinationZone().m_script_strings;
                for (auto index = 0uz; index < std::extent_v<decltype(m_source.notetrackSoundMapKeys)>; index++)
                {
                    if (!m_source.notetrackSoundMapKeys[index])
                        continue;
                    const auto key = scriptStrings.Translate(m_source.notetrackSoundMapKeys[index]);
                    if (!key)
                        return std::format("note {}: {}", index, key.error());
                    m_weapon->notetrackSoundMapKeys[index] = *key;
                    m_registration.AddScriptString(*key);

                    const auto alias = iw3_iw4::CorrectedNotetrackSound(ScriptStringValue(m_source_zone, m_source.notetrackSoundMapValues[index]));
                    if (alias.empty())
                        continue;
                    auto name = m_conversion.PortNamedDependency<IW3::AssetSound, IW4::AssetSound>(alias, m_registration);
                    if (!name)
                        return std::format("note {}: {}", index, name.error());
                    const auto value = destinationStrings.AddOrGetScriptString(*name);
                    m_weapon->notetrackSoundMapValues[index] = value;
                    m_registration.AddScriptString(value);
                }
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferString(const std::string_view key, const char* from, const char*& to)
            {
                if (std::ranges::find(IW3_PC_UNREAD_RUMBLE_KEYS, key) != IW3_PC_UNREAD_RUMBLE_KEYS.end())
                {
                    to = "";
                    return std::nullopt;
                }

                if (key == "altWeapon")
                {
                    if (IsEmptyWeaponString(from))
                    {
                        to = "";
                        return std::nullopt;
                    }
                    auto name = m_conversion.PortNamedDependency<IW3::AssetWeapon, IW4::AssetWeapon>(from, m_registration);
                    if (!name)
                        return std::format("its alt weapon \"{}\": {}", from, name.error());
                    to = m_memory.Dup(name->c_str());
                    return std::nullopt;
                }

                if (IsPoolNameKey(key))
                {
                    const auto& name = key == "ammoName" ? m_pools.m_ammo : key == "clipName" ? m_pools.m_clip : m_pools.m_shared_ammo_cap;
                    to = name.empty() ? "" : m_memory.Dup(name.c_str());
                    return std::nullopt;
                }

                if ((key == "displayName" || key == "useHintString" || key == "dropHintString") && !IsEmptyWeaponString(from))
                {
                    auto localized = TransferLocalization(from);
                    if (!localized)
                        return std::move(localized).error();
                    to = *localized;
                    return std::nullopt;
                }

                to = IsEmptyWeaponString(from) ? "" : m_memory.Dup(from);
                return std::nullopt;
            }

            [[nodiscard]] std::expected<const char*, std::string> TransferLocalization(const char* key)
            {
                const auto* source = m_conversion.SourceLookup()(IW3::ASSET_TYPE_LOCALIZE_ENTRY, key);
                if (!source || !source->m_ptr)
                    return std::unexpected(std::format("its localized text {} is not in the source scope", key));
                const auto* sourceValue = static_cast<const IW3::LocalizeEntry*>(source->m_ptr)->value;
                const auto text = std::string_view(sourceValue ? sourceValue : "");

                const auto destination = m_conversion.FindDestinationStock(IW4::ASSET_TYPE_LOCALIZE_ENTRY, key);
                const auto same = std::ranges::all_of(destination,
                                                      [text](const XAssetInfoGeneric* entry)
                                                      {
                                                          const auto* value = static_cast<const IW4::LocalizeEntry*>(entry->m_ptr)->value;
                                                          return std::string_view(value ? value : "") == text;
                                                      });
                if (!destination.empty() && same)
                    return m_memory.Dup(key);

                auto name = m_conversion.GetDestinationName();
                std::ranges::transform(name,
                                       name.begin(),
                                       [](const unsigned char character)
                                       {
                                           return static_cast<char>(std::toupper(character));
                                       });
                if (auto error = m_conversion.ReserveOutput(IW4::ASSET_TYPE_LOCALIZE_ENTRY, name))
                    return std::unexpected(std::format("its localized text {} can't be given the private key {}: {}", key, name, *error));

                auto* entry = m_memory.Alloc<IW4::LocalizeEntry>();
                entry->name = m_memory.Dup(name.c_str());
                entry->value = m_memory.Dup(std::string(text).c_str());
                auto added = m_conversion.AddOutput(name, AssetRegistration<IW4::AssetLocalize>(name, entry));
                if (!added)
                    return std::unexpected(std::format("its localized text {} could not be added as {}: {}", key, name, added.error()));
                return entry->name;
            }

            template<AssetDefinition SourceAsset_t, AssetDefinition DestinationAsset_t>
            [[nodiscard]] std::optional<std::string> TransferPointer(const char* from, char* to)
            {
                const auto* source = *reinterpret_cast<const typename SourceAsset_t::Type* const*>(from);
                if (!source)
                    return std::nullopt;
                auto ported = m_conversion.PortDependency<SourceAsset_t, DestinationAsset_t>(source, m_registration);
                if (!ported)
                    return std::move(ported).error();
                *reinterpret_cast<typename DestinationAsset_t::Type**>(to) = *ported;
                return std::nullopt;
            }

            [[nodiscard]] std::expected<IW4::snd_alias_list_name*, std::string> PortSoundName(const IW3::snd_alias_list_name* from)
            {
                if (!from || IsEmptyWeaponString(from->soundName))
                    return nullptr;
                auto name = m_conversion.PortNamedDependency<IW3::AssetSound, IW4::AssetSound>(from->soundName, m_registration);
                if (!name)
                    return std::unexpected(std::move(name).error());
                auto* destination = m_memory.Alloc<IW4::snd_alias_list_name>();
                destination->soundName = m_memory.Dup(name->c_str());
                return destination;
            }

            [[nodiscard]] std::optional<std::string> TransferSound(const IW3::SndAliasCustom& from, IW4::SndAliasCustom& to)
            {
                auto name = PortSoundName(from.name);
                if (!name)
                    return std::move(name).error();
                to.name = *name;
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferAnimation(const char* from, const char*& to)
            {
                if (IsEmptyWeaponString(from))
                {
                    to = "";
                    return std::nullopt;
                }
                auto name = m_conversion.PortNamedDependency<IW3::AssetXAnim, IW4::AssetXAnim>(from, m_registration);
                if (!name)
                    return std::move(name).error();
                to = m_memory.Dup(name->c_str());
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferBounceSounds(const IW3::SndAliasCustom* from, IW4::SndAliasCustom*& to)
            {
                if (!from)
                {
                    to = nullptr;
                    return std::nullopt;
                }
                to = m_memory.Alloc<IW4::SndAliasCustom>(IW4::SURF_TYPE_NUM);
                for (auto surface = 0u; surface < static_cast<unsigned>(IW3::SURF_TYPE_NUM); surface++)
                {
                    auto name = PortSoundName(from[surface].name);
                    if (!name)
                        return std::format("surface {}: {}", surface, name.error());
                    to[surface].name = *name;
                }
                for (auto surface = static_cast<unsigned>(IW3::SURF_TYPE_NUM); surface < static_cast<unsigned>(IW4::SURF_TYPE_NUM); surface++)
                    to[surface].name = to[0].name;
                return std::nullopt;
            }

            template<typename T> T& Destination(const std::string_view key) const
            {
                const auto* field = FindIw4WeaponField(key);
                assert(field && IsIw4WeaponFieldOf<T>(field->iFieldType));
                return WeaponFieldAt<T>(m_weapon, field->iOffset);
            }

            [[nodiscard]] std::optional<std::string> SetDestinationOnlyFields()
            {
                auto& def = m_weapon->weapDef;

                Destination<bool>("inheritsPerks") = true;
                Destination<bool>("noDualWield") = true;
                Destination<bool>("shareAmmo") = !m_pools.m_ammo.empty();
                Destination<float>("penetrateMultiplier") = 1.0f;
                Destination<float>("ricochetChance") = 0.0f;
                Destination<bool>("dpadIconShowsAmmo") = true;
                Destination<int>("rechamberTimeOneHanded") = m_source.iRechamberTime;

                const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW4, def.weapClass);
                if (!weaponClass)
                    return weaponClass.error();
                const auto stun = Iw4ClassStunMilliseconds(*weaponClass);
                Destination<int>("stunnedTimeBegin") = stun;
                Destination<int>("stunnedTimeLoop") = stun;
                Destination<int>("stunnedTimeEnd") = stun;

                Destination<float>("parallelRiotShieldBounce") = Destination<float>("parallelDefaultBounce");
                Destination<float>("parallelSlushBounce") = Destination<float>("parallelDefaultBounce");
                Destination<float>("perpendicularRiotShieldBounce") = Destination<float>("perpendicularDefaultBounce");
                Destination<float>("perpendicularSlushBounce") = Destination<float>("perpendicularDefaultBounce");

                const DroppedStock stock{m_source.iClipSize, m_source.iDropAmmoMin, m_source.iDropAmmoMax};
                if (const auto percentages = FindIw4DroppedClipPercentages(stock))
                {
                    def.ammoDropClipPercentMin = percentages->first;
                    def.ammoDropClipPercentMax = percentages->second;
                }
                else
                {
                    if (auto error = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_DROPPED_CLIP, IW4::ASSET_TYPE_WEAPON))
                        return std::format("no IW4 clip percentages reproduce the IW3 dropped clip of clip size {} with {} to {} dropped rounds, and {}",
                                           stock.m_clip_size,
                                           stock.Low(),
                                           stock.High(),
                                           *error);
                    def.ammoDropClipPercentMin = IW4X_IW3_CLIP_FALLBACK_PERCENT_MIN;
                    def.ammoDropClipPercentMax = IW4X_IW3_CLIP_FALLBACK_PERCENT_MAX;
                    m_compatibility.m_iw3_dropped_clip = true;
                }

                return std::nullopt;
            }

            void SetKeylessFields() const
            {
                auto& complete = m_weapon->weapCompleteDef;
                auto& def = m_weapon->weapDef;

                complete.szInternalName = m_memory.Dup(m_conversion.GetDestinationName().c_str());
                complete.altWeaponIndex = 0;
                complete.aiVsAiAccuracyGraphKnots = nullptr;
                complete.aiVsPlayerAccuracyGraphKnots = nullptr;
                complete.aiVsAiAccuracyGraphKnotCount = 0;
                complete.aiVsPlayerAccuracyGraphKnotCount = 0;

                def.iAmmoIndex = 0;
                def.iClipIndex = 0;
                def.iSharedAmmoCapIndex = 0;
                def.iUseHintStringIndex = 0;
                def.dropHintStringIndex = 0;
                def.iDamageType = m_source.iDamageType;
                def.fAdsViewScatterMin = m_source.fAdsViewScatterMin;
                def.fAdsViewScatterMax = m_source.fAdsViewScatterMax;
                def.fHipViewScatterMin = m_source.fHipViewScatterMin;
                def.fHipViewScatterMax = m_source.fHipViewScatterMax;
                def.fOOPosAnimLength[0] = m_source.fOOPosAnimLength[0];
                def.fOOPosAnimLength[1] = m_source.fOOPosAnimLength[1];
                def.originalAiVsAiAccuracyGraphKnots = nullptr;
                def.originalAiVsPlayerAccuracyGraphKnots = nullptr;
                def.originalAiVsAiAccuracyGraphKnotCount = 0;
                def.originalAiVsPlayerAccuracyGraphKnotCount = 0;
            }

        public:
            [[nodiscard]] const WeaponCompatibility& Compatibility() const
            {
                return m_compatibility;
            }

        private:
            WeaponCompatibility m_compatibility;
            Iw4AmmoPools m_pools;
            const IW3::WeaponDef& m_source;
            const Zone& m_source_zone;
            ConversionContext& m_conversion;
            AssetRegistration<IW4::AssetWeapon>& m_registration;
            MemoryManager& m_memory;
            IW4::WeaponFullDef* m_weapon;
        };

        std::optional<std::string> AddTracer(IW4::WeaponCompleteDef& weapon, ConversionContext& conversion, AssetRegistration<IW4::AssetWeapon>& registration)
        {
            const auto& name = conversion.GetDestinationName();
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_TRACER, name))
                return std::format("its tracer can't be created: {}", *error);

            auto& memory = conversion.GetMemory();
            auto* tracer = memory.Alloc<IW4::TracerDef>();
            tracer->name = memory.Dup(name.c_str());
            AssetRegistration<IW4::AssetTracer> tracerRegistration(name);
            auto materialName = conversion.PortNamedDependency<IW3::AssetMaterial, IW4::AssetMaterial>(IW3_TRACER_MATERIAL, tracerRegistration);
            if (!materialName)
                return std::format("its tracer material: {}", materialName.error());
            auto* material = conversion.GetCreationContext().LoadDependency<IW4::AssetMaterial>(*materialName);
            if (!material)
                return std::format("its tracer material {} could not be loaded", *materialName);
            tracerRegistration.AddDependency(material);
            tracer->material = material->Asset();
            tracer->drawInterval = 1;
            tracer->speed = IW3_TRACER_SPEED;
            tracer->beamLength = IW3_TRACER_LENGTH;
            tracer->beamWidth = IW3_TRACER_WIDTH;
            tracer->screwRadius = IW3_TRACER_SCREW_RADIUS;
            tracer->screwDist = IW3_TRACER_SCREW_DIST;
            for (auto& color : tracer->colors)
                std::ranges::fill(color, 1.0f);

            tracerRegistration.SetAsset(tracer);
            auto added = conversion.AddOutput(name, std::move(tracerRegistration));
            if (!added)
                return std::format("its tracer could not be added: {}", added.error());
            registration.AddDependency(*added);
            weapon.weapDef->tracerType = tracer;
            return std::nullopt;
        }

        std::optional<std::string> AddCompatibilityOutputs(const WeaponCompatibility& compatibility,
                                                           IW4::WeaponCompleteDef& weapon,
                                                           ConversionContext& conversion,
                                                           AssetRegistration<IW4::AssetWeapon>& registration)
        {
            if (compatibility.m_iw3_tracer)
            {
                if (auto error = AddTracer(weapon, conversion, registration))
                    return error;
            }

            if (compatibility.Empty())
                return std::nullopt;

            const auto recordName = WeaponCompatibilityRecordName(conversion.GetDestinationName());
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, recordName))
                return std::format("its compatibility record can't be created: {}", *error);

            auto& memory = conversion.GetMemory();
            const auto text = WriteWeaponCompatibility(compatibility);
            auto* record = memory.Alloc<IW4::RawFile>();
            record->name = memory.Dup(recordName.c_str());
            record->compressedLen = 0;
            record->len = static_cast<int>(text.size());
            record->data.buffer = memory.Dup(text.c_str());

            AssetRegistration<IW4::AssetRawFile> recordRegistration(recordName, record);
            if (auto added = conversion.AddOutput(recordName, std::move(recordRegistration)); !added)
                return std::format("its compatibility record could not be added: {}", added.error());
            return std::nullopt;
        }
    } // namespace

    std::string WeaponConverterIW3ToIW4::PrivateNameSuffix() const
    {
        return "_mp";
    }

    std::vector<std::pair<asset_type_t, std::string>> WeaponConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& weapon = *static_cast<const IW3::WeaponDef*>(sourceAsset.m_ptr);
        for (auto index = 0uz; sourceAsset.m_zone && index < std::extent_v<decltype(weapon.notetrackSoundMapValues)>; index++)
        {
            const auto alias = iw3_iw4::CorrectedNotetrackSound(ScriptStringValue(*sourceAsset.m_zone, weapon.notetrackSoundMapValues[index]));
            const std::pair<asset_type_t, std::string> named(IW3::ASSET_TYPE_SOUND, alias);
            if (!alias.empty() && std::ranges::find(dependencies, named) == dependencies.end())
                dependencies.emplace_back(named);
        }
        const auto type = DecodeWeaponValue<WeaponTypeEncoding>(WeaponGame::IW3, weapon.weapType);
        if (type && *type == WeaponType::BULLET)
            dependencies.emplace_back(IW3::ASSET_TYPE_MATERIAL, IW3_TRACER_MATERIAL);
        if (!IsEmptyWeaponString(weapon.szAltWeaponName))
            dependencies.emplace_back(IW3::ASSET_TYPE_WEAPON, weapon.szAltWeaponName);
        for (const auto& dependency : WeaponDependencies(weapon))
        {
            const std::pair<asset_type_t, std::string> named(dependency.m_type, dependency.m_name);
            if (std::ranges::find(dependencies, named) == dependencies.end())
                dependencies.emplace_back(named);
        }
        return dependencies;
    }

    std::expected<XAssetInfo<IW4::WeaponCompleteDef>*, std::string> WeaponConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::WeaponDef>& sourceAsset,
                                                                                                          ConversionContext& conversion) const
    {
        if (XAssetInfoGeneric::NormalizeAssetName(sourceAsset.m_name) == "none")
            return std::unexpected("it is the engine's sentinel for no weapon, not a weapon: IW3 resolves the name to weapon index 0 without looking "
                                   "it up (0x415370) and loads it as that index itself (0x41C2A0), as IW4 does with its own (0x14009C8B9)");

        AssetRegistration<IW4::AssetWeapon> registration(conversion.GetDestinationName());
        WeaponConversion weapon(*sourceAsset.Asset(), *sourceAsset.m_zone, conversion, registration);
        auto converted = weapon.Convert();
        if (!converted)
            return std::unexpected(std::move(converted).error());
        if (auto error = AddCompatibilityOutputs(weapon.Compatibility(), **converted, conversion, registration))
            return std::unexpected(std::move(*error));

        registration.SetAsset(*converted);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw3_to_iw4
