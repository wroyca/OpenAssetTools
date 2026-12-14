#include "WeaponConverterIW4ToIW3.h"

#include "Game/IW3IW4/AmmoPools.h"
#include "Game/IW3IW4/DroppedClip.h"
#include "Game/IW3IW4/WeaponCompatibility.h"
#include "Game/IW3IW4/WeaponDependencies.h"
#include "Game/IW3IW4/WeaponFieldTransfer.h"
#include "Game/IW3IW4/WeaponTransfer.h"
#include "Porting/ScriptStringTranslation.h"

#include <format>

using namespace porting::iw3_iw4;

namespace porting::iw4_to_iw3
{
    namespace
    {
        constexpr std::array IW4_ONLY_KEYS_OMITTED{
            "tracerType",
            "stunnedTimeBegin",
            "stunnedTimeLoop",
            "stunnedTimeEnd",
            "stunnedAnimStart",
            "stunnedAnimLoop",
            "stunnedAnimEnd",
            "stunnedAnimStartL",
            "stunnedAnimLoopL",
            "stunnedAnimEndL",
            "stunnedAnimStartR",
            "stunnedAnimLoopR",
            "stunnedAnimEndR",
            "parallelRiotShieldBounce",
            "parallelSlushBounce",
            "perpendicularRiotShieldBounce",
            "perpendicularSlushBounce",
            "breachRaiseTime",
            "shareAmmo",
            "inheritsPerks",
            "noDualWield",
            "ricochetChance",
            "penetrateMultiplier",
            "rechamberTimeOneHanded",
            "dualWieldViewModelOffset",
            "bulletExplDmgMult",
            "bulletExplRadiusMult",
            "pickupIconRatio",
            "dpadIconShowsAmmo",
            "ammoDropClipPercentMin",
            "ammoDropClipPercentMax",
        };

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
            WeaponConversion(const IW4::WeaponCompleteDef& source,
                             const Zone& sourceZone,
                             ConversionContext& conversion,
                             AssetRegistration<IW3::AssetWeapon>& registration)
                : m_complete(source),
                  m_source_zone(sourceZone),
                  m_source(FullWeaponDef(source)),
                  m_conversion(conversion),
                  m_registration(registration),
                  m_memory(conversion.GetMemory()),
                  m_weapon(m_memory.Alloc<IW3::WeaponDef>())
            {
            }

            std::expected<IW3::WeaponDef*, std::string> Convert()
            {
                for (const auto& field : IW3::weapon_fields)
                {
                    if (field.iFieldType == IW3::CSPFT_STRING || field.iFieldType == IW3::WFT_ANIM_NAME)
                        WeaponFieldAt<const char*>(m_weapon, field.iOffset) = "";
                }

                if (auto error = CheckSource())
                    return std::unexpected(*error);

                if (auto error = PlanAmmoPools())
                    return std::unexpected(*error);

                for (const auto& field : IW4::weapon_fields)
                {
                    if (auto error = TransferField(field))
                        return std::unexpected(std::format("its {}: {}", field.szName, *error));
                }

                SetKeylessFields();
                return m_weapon;
            }

        private:
            [[nodiscard]] const IW4::WeaponCompleteDef& Complete() const
            {
                return m_source->weapCompleteDef;
            }

            [[nodiscard]] const IW4::WeaponDef& Def() const
            {
                return m_source->weapDef;
            }

            [[nodiscard]] std::optional<std::string> CheckSource() const
            {
                const auto& complete = Complete();
                const auto& def = Def();
                const auto timing = CheckCompiledWeaponTiming({
                    complete.iAdsTransInTime,
                    complete.iAdsTransOutTime,
                    {def.fOOPosAnimLength[0], def.fOOPosAnimLength[1]},
                    def.fMinDamageRange,
                    def.fMaxDamageRange
                });
                if (!timing)
                    return timing.error();

                const auto compatibility = SourceCompatibility();
                if (!compatibility)
                    return compatibility.error();

                const auto type = DecodeWeaponValue<WeaponTypeEncoding>(WeaponGame::IW4, def.weapType);
                if (!type)
                    return type.error();
                if (*type == WeaponType::BULLET)
                {
                    if (!compatibility->m_iw3_tracer)
                        return "it fires bullets: IW4 draws a tracer every drawInterval shots of its tracer, or none, where IW3 draws one for a random share "
                               "of "
                               "them (cg_tracerchance)";
                    if (auto error = CheckIw3Tracer(*compatibility->m_iw3_tracer, def.tracerType))
                        return error;
                }

                const auto stickiness = DecodeWeaponValue<WeaponStickinessEncoding>(WeaponGame::IW4, def.stickiness);
                if (!stickiness)
                    return stickiness.error();
                if (*stickiness != WeaponStickiness::NONE)
                    return std::format("its stickiness \"{}\" differs: IW4 records a client it hits as the projectile's ground entity, IW3 doesn't",
                                       WeaponMeaningName<WeaponStickinessEncoding>(*stickiness));

                if (complete.dpadIcon && !complete.dpadIconShowsAmmo)
                    return "it has a dpad icon without its ammunition count, which IW3 always draws";

                if (auto error = CheckAdsZoomFov(complete.fAdsZoomFov, def.aimDownSight))
                    return error;

                if (!def.inheritsPerks)
                    return "it doesn't inherit perks, and IW3 applies perks to every weapon";

                if (complete.aiVsAiAccuracyGraphKnots || complete.aiVsPlayerAccuracyGraphKnots || def.originalAiVsAiAccuracyGraphKnots
                    || def.originalAiVsPlayerAccuracyGraphKnots)
                    return "it has accuracy graphs, whose consumers are not compared";

                const DroppedStock stock{complete.iClipSize, def.ammoDropStockMin, complete.ammoDropStockMax};
                if (!compatibility->m_iw3_dropped_clip && !Iw4DroppedClipMatchesIw3(stock, def.ammoDropClipPercentMin, def.ammoDropClipPercentMax))
                    return std::format("its dropped clip ({}% to {}% of clip size {}, {} to {} dropped rounds) differs from every IW3 dropped clip",
                                       def.ammoDropClipPercentMin,
                                       def.ammoDropClipPercentMax,
                                       stock.m_clip_size,
                                       stock.Low(),
                                       stock.High());

                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> PlanAmmoPools()
            {
                AmmoPoolScope scope{.m_source_game = "iw4", .m_destination_zone = m_conversion.GetDestinationZone().m_name, .m_namespace_zones = {}};
                for (const auto* zone : m_conversion.DestinationNamespaceZones())
                {
                    if (zone)
                        scope.m_namespace_zones.emplace_back(zone->m_name);
                }

                auto names = Iw4AmmoPoolNames(m_complete, m_conversion.SourceZones(), scope);
                if (!names)
                    return std::format("its ammunition pools: {}", names.error());

                for (const auto& zones : {m_conversion.DestinationStockZones(), m_conversion.DestinationNamespaceZones()})
                {
                    for (const auto* zone : zones)
                    {
                        if (!zone)
                            continue;
                        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetWeapon>())
                        {
                            if (asset->IsReference() || !asset->Asset())
                                continue;
                            const auto& other = *asset->Asset();
                            for (const auto* used : {other.szAmmoName, other.szClipName, other.szSharedAmmoCapName})
                            {
                                if (!used)
                                    continue;
                                const auto folded = FoldPoolName(used);
                                for (const auto* planned : {&names->m_ammo, &names->m_clip, &names->m_shared_ammo_cap})
                                {
                                    if (!planned->empty() && FoldPoolName(*planned) == folded)
                                        return std::format("its ammunition pool \"{}\" is already a pool of IW3 weapon \"{}\" of zone \"{}\"",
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

            [[nodiscard]] std::expected<WeaponCompatibility, std::string> SourceCompatibility() const
            {
                const auto recordName = WeaponCompatibilityRecordName(Complete().szInternalName ? Complete().szInternalName : "");
                const auto* asset = m_conversion.SourceLookup()(IW4::ASSET_TYPE_RAWFILE, recordName);
                if (!asset || !asset->m_ptr)
                    return WeaponCompatibility{};

                const auto& record = *static_cast<const IW4::RawFile*>(asset->m_ptr);
                if (record.compressedLen > 0 || !record.data.buffer || record.len < 0)
                    return std::unexpected(std::format("its compatibility record \"{}\" is compressed or empty", recordName));
                auto compatibility = ReadWeaponCompatibility(std::string_view(record.data.buffer, static_cast<std::size_t>(record.len)));
                if (!compatibility)
                    return std::unexpected(std::format("its compatibility record \"{}\": {}", recordName, compatibility.error()));
                return compatibility;
            }

            [[nodiscard]] static std::optional<std::string> CheckIw3Tracer(const Iw3Tracer& rule, const IW4::TracerDef* tracer)
            {
                if (rule != Iw3Tracer{IW3_TRACER_CHANCE, IW3_FIRST_PERSON_TRACER_CHANCE})
                    return std::format("its IW3 tracer chances ({}, {}) differ from IW3's cg_tracerchance and cg_firstPersonTracerChance ({}, {})",
                                       rule.m_chance,
                                       rule.m_first_person_chance,
                                       IW3_TRACER_CHANCE,
                                       IW3_FIRST_PERSON_TRACER_CHANCE);
                if (!tracer || !tracer->material || std::string_view(tracer->material->info.name) != IW3_TRACER_MATERIAL)
                    return std::format("its tracer doesn't draw with \"{}\", the material IW3 draws every tracer with", IW3_TRACER_MATERIAL);
                const auto white = std::ranges::all_of(tracer->colors,
                                                       [](const float (&color)[4])
                                                       {
                                                           return std::ranges::all_of(color,
                                                                                      [](const float channel)
                                                                                      {
                                                                                          return channel == 1.0f;
                                                                                      });
                                                       });
                if (tracer->speed != IW3_TRACER_SPEED || tracer->beamLength != IW3_TRACER_LENGTH || tracer->beamWidth != IW3_TRACER_WIDTH
                    || tracer->screwRadius != IW3_TRACER_SCREW_RADIUS || tracer->screwDist != IW3_TRACER_SCREW_DIST || !white)
                    return "its tracer differs from the one IW3 draws with its cg_tracer dvars";
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferField(const IW4::cspField_t& field)
            {
                const auto key = std::string_view(field.szName);
                const auto zero = IsZeroIw4WeaponField(*m_source, field);
                const auto* destinationField = FindIw3WeaponField(key);
                if (!destinationField)
                {
                    if (zero || std::ranges::find(IW4_ONLY_KEYS_OMITTED, key) != IW4_ONLY_KEYS_OMITTED.end())
                        return std::nullopt;
                    return "IW3 has no such key, and its IW4 value has no IW3 equivalent";
                }

                if (IsOpenIw4ToIw3WeaponKey(key) && !zero)
                    return "its consumers in the two engines are not compared";
                if (auto error = CheckAdsBobFactor(key, zero, Def().overlayReticle != 0))
                    return error;

                const auto* from = reinterpret_cast<const char*>(m_source.get()) + field.iOffset;
                auto* to = reinterpret_cast<char*>(m_weapon) + destinationField->iOffset;

                if (const auto kind = Iw4WeaponEnumKind(field.iFieldType))
                {
                    if (Iw3WeaponEnumKind(destinationField->iFieldType) != kind)
                        return "its IW3 key has another type";
                    if (auto result = TranslateWeaponEnumField(*kind, WeaponGame::IW4, WeaponGame::IW3, from, to); !result)
                        return result.error();
                    return std::nullopt;
                }

                switch (field.iFieldType)
                {
                case IW4::CSPFT_STRING:
                case IW4::CSPFT_STRING_MAX_STRING_CHARS:
                case IW4::CSPFT_STRING_MAX_QPATH:
                case IW4::CSPFT_STRING_MAX_OSPATH:
                    return TransferString(key, *reinterpret_cast<const char* const*>(from), *reinterpret_cast<const char**>(to));

                case IW4::CSPFT_INT:
                case IW4::CSPFT_MILLISECONDS:
                case IW4::CSPFT_FLOAT:
                    if (destinationField->iFieldType
                        != (field.iFieldType == IW4::CSPFT_INT            ? IW3::CSPFT_INT
                            : field.iFieldType == IW4::CSPFT_MILLISECONDS ? IW3::CSPFT_MILLISECONDS
                                                                          : IW3::CSPFT_FLOAT))
                        return "its IW3 key has another type";
                    std::memcpy(to, from, sizeof(int));
                    return std::nullopt;

                case IW4::CSPFT_BOOL:
                    if (destinationField->iFieldType != IW3::CSPFT_QBOOLEAN)
                        return "its IW3 key has another type";
                    *reinterpret_cast<int*>(to) = *reinterpret_cast<const bool*>(from) ? 1 : 0;
                    return std::nullopt;

                case IW4::CSPFT_FX:
                    return TransferPointer<IW4::AssetFx, IW3::AssetFx>(from, to);

                case IW4::CSPFT_XMODEL:
                    return TransferPointer<IW4::AssetXModel, IW3::AssetXModel>(from, to);

                case IW4::CSPFT_MATERIAL:
                    return TransferPointer<IW4::AssetMaterial, IW3::AssetMaterial>(from, to);

                case IW4::CSPFT_SOUND:
                    return TransferSound(*reinterpret_cast<const IW4::SndAliasCustom*>(from), *reinterpret_cast<IW3::SndAliasCustom*>(to));

                case IW4::WFT_ANIM_NAME:
                    return TransferAnimation(*reinterpret_cast<const char* const*>(from), *reinterpret_cast<const char**>(to));

                case IW4::WFT_BOUNCE_SOUND:
                    return TransferBounceSounds(*reinterpret_cast<IW4::SndAliasCustom* const*>(from), *reinterpret_cast<IW3::SndAliasCustom**>(to));

                case IW4::WFT_HIDETAGS:
                    if (!zero)
                        return "its consumers in the two engines are not compared";
                    return std::nullopt;

                case IW4::WFT_NOTETRACKSOUNDMAP:
                    if (destinationField->iFieldType != IW3::WFT_NOTETRACKSOUNDMAP)
                        return "its IW3 key has another type";
                    if (zero)
                        return std::nullopt;
                    return TransferNotetrackSounds();

                default:
                    return std::format("its field type {} is not handled", field.iFieldType);
                }
            }

            [[nodiscard]] std::optional<std::string> TransferNotetrackSounds()
            {
                const ScriptStringTranslation scriptStrings(m_source_zone, m_conversion.GetDestinationZone());
                auto& destinationStrings = m_conversion.GetDestinationZone().m_script_strings;
                for (auto index = 0uz; index < std::extent_v<decltype(m_source->notetrackSoundMapKeys)>; index++)
                {
                    if (!m_source->notetrackSoundMapKeys[index])
                        continue;
                    const auto key = scriptStrings.Translate(m_source->notetrackSoundMapKeys[index]);
                    if (!key)
                        return std::format("note {}: {}", index, key.error());
                    m_weapon->notetrackSoundMapKeys[index] = *key;
                    m_registration.AddScriptString(*key);

                    const auto alias = ScriptStringValue(m_source_zone, m_source->notetrackSoundMapValues[index]);
                    if (alias.empty())
                        continue;
                    auto name = m_conversion.PortNamedDependency<IW4::AssetSound, IW3::AssetSound>(alias, m_registration);
                    if (!name)
                        return std::format("note {}: {}", index, name.error());
                    const auto value = destinationStrings.AddOrGetScriptString(*name);
                    m_weapon->notetrackSoundMapValues[index] = value;
                    m_registration.AddScriptString(value);
                }
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferString(const std::string_view key, const char* from, const char*& to) const
            {
                if (key == "altWeapon")
                {
                    if (!IsEmptyWeaponString(from))
                        return "alt weapons register as a pair and are planned together, which a single weapon conversion doesn't do";
                    to = "";
                    return std::nullopt;
                }

                if (IsPoolNameKey(key))
                {
                    const auto& pool = key == "ammoName" ? m_pools.m_ammo : key == "clipName" ? m_pools.m_clip : m_pools.m_shared_ammo_cap;
                    to = pool.empty() ? "" : m_memory.Dup(pool.c_str());
                    return std::nullopt;
                }

                if (key == "displayName" && !IsEmptyWeaponString(from))
                {
                    if (auto error = CheckLocalization(from))
                        return error;
                }

                to = IsEmptyWeaponString(from) ? "" : m_memory.Dup(from);
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> CheckLocalization(const char* key) const
            {
                const auto* source = m_conversion.SourceLookup()(IW4::ASSET_TYPE_LOCALIZE_ENTRY, key);
                if (!source)
                    return std::format("its localized text {} is not in the source scope", key);
                const auto destination = m_conversion.FindDestinationStock(IW3::ASSET_TYPE_LOCALIZE_ENTRY, key);
                if (destination.empty())
                    return std::format("the destination stock has no localized text {}", key);
                const auto* sourceValue = static_cast<const IW4::LocalizeEntry*>(source->m_ptr)->value;
                for (const auto* entry : destination)
                {
                    const auto* destinationValue = static_cast<const IW3::LocalizeEntry*>(entry->m_ptr)->value;
                    if (std::string_view(sourceValue ? sourceValue : "") != std::string_view(destinationValue ? destinationValue : ""))
                        return std::format("its localized text {} reads \"{}\" in the destination stock and \"{}\" in the source",
                                           key,
                                           destinationValue ? destinationValue : "",
                                           sourceValue ? sourceValue : "");
                }
                return std::nullopt;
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

            [[nodiscard]] std::expected<IW3::snd_alias_list_name*, std::string> PortSoundName(const IW4::snd_alias_list_name* from)
            {
                if (!from || IsEmptyWeaponString(from->soundName))
                    return nullptr;
                auto name = m_conversion.PortNamedDependency<IW4::AssetSound, IW3::AssetSound>(from->soundName, m_registration);
                if (!name)
                    return std::unexpected(std::move(name).error());
                auto* destination = m_memory.Alloc<IW3::snd_alias_list_name>();
                destination->soundName = m_memory.Dup(name->c_str());
                return destination;
            }

            [[nodiscard]] std::optional<std::string> TransferSound(const IW4::SndAliasCustom& from, IW3::SndAliasCustom& to)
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
                auto name = m_conversion.PortNamedDependency<IW4::AssetXAnim, IW3::AssetXAnim>(from, m_registration);
                if (!name)
                    return std::move(name).error();
                to = m_memory.Dup(name->c_str());
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::string> TransferBounceSounds(const IW4::SndAliasCustom* from, IW3::SndAliasCustom*& to)
            {
                if (!from)
                {
                    to = nullptr;
                    return std::nullopt;
                }
                to = m_memory.Alloc<IW3::SndAliasCustom>(IW3::SURF_TYPE_NUM);
                for (auto surface = 0u; surface < static_cast<unsigned>(IW3::SURF_TYPE_NUM); surface++)
                {
                    auto name = PortSoundName(from[surface].name);
                    if (!name)
                        return std::format("surface {}: {}", surface, name.error());
                    to[surface].name = *name;
                }
                return std::nullopt;
            }

            void SetKeylessFields() const
            {
                const auto& def = Def();
                auto& weapon = *m_weapon;

                weapon.szInternalName = m_memory.Dup(m_conversion.GetDestinationName().c_str());
                weapon.altWeaponIndex = 0;
                weapon.iAmmoIndex = 0;
                weapon.iClipIndex = 0;
                weapon.iSharedAmmoCapIndex = 0;
                weapon.iUseHintStringIndex = 0;
                weapon.dropHintStringIndex = 0;
                weapon.iDamageType = def.iDamageType;
                weapon.fAdsViewScatterMin = def.fAdsViewScatterMin;
                weapon.fAdsViewScatterMax = def.fAdsViewScatterMax;
                weapon.fHipViewScatterMin = def.fHipViewScatterMin;
                weapon.fHipViewScatterMax = def.fHipViewScatterMax;
                weapon.fOOPosAnimLength[0] = def.fOOPosAnimLength[0];
                weapon.fOOPosAnimLength[1] = def.fOOPosAnimLength[1];
            }

            const IW4::WeaponCompleteDef& m_complete;
            const Zone& m_source_zone;
            std::unique_ptr<IW4::WeaponFullDef> m_source;
            Iw4AmmoPools m_pools;
            ConversionContext& m_conversion;
            AssetRegistration<IW3::AssetWeapon>& m_registration;
            MemoryManager& m_memory;
            IW3::WeaponDef* m_weapon;
        };
    } // namespace

    std::vector<std::pair<asset_type_t, std::string>> WeaponConverterIW4ToIW3::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& weapon = *static_cast<const IW4::WeaponCompleteDef*>(sourceAsset.m_ptr);
        for (auto index = 0uz; sourceAsset.m_zone && weapon.weapDef && weapon.weapDef->notetrackSoundMapValues
                               && index < std::extent_v<decltype(IW4::WeaponFullDef::notetrackSoundMapValues)>;
             index++)
        {
            const auto alias = ScriptStringValue(*sourceAsset.m_zone, weapon.weapDef->notetrackSoundMapValues[index]);
            const std::pair<asset_type_t, std::string> named(IW4::ASSET_TYPE_SOUND, alias);
            if (!alias.empty() && std::ranges::find(dependencies, named) == dependencies.end())
                dependencies.emplace_back(named);
        }
        for (const auto& dependency : WeaponDependencies(weapon))
        {
            const std::pair<asset_type_t, std::string> named(dependency.m_type, dependency.m_name);
            if (std::ranges::find(dependencies, named) == dependencies.end())
                dependencies.emplace_back(named);
        }
        return dependencies;
    }

    std::expected<XAssetInfo<IW3::WeaponDef>*, std::string> WeaponConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::WeaponCompleteDef>& sourceAsset,
                                                                                                  ConversionContext& conversion) const
    {
        AssetRegistration<IW3::AssetWeapon> registration(conversion.GetDestinationName());
        if (!sourceAsset.m_zone)
            return std::unexpected("it belongs to no zone");
        WeaponConversion weapon(*sourceAsset.Asset(), *sourceAsset.m_zone, conversion, registration);
        auto converted = weapon.Convert();
        if (!converted)
            return std::unexpected(std::move(converted).error());

        registration.SetAsset(*converted);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
