#include "PhysicsSoundTransfer.h"

#include "Game/IW3/IW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/MaterialConstantsIW4.h"
#include "Porting/PortingState.h"
#include "Utils/StringUtils.h"

#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        struct GameSounds
        {
            GameId m_game;
            const char* m_short_name;
            asset_type_t m_sound_type;
            std::span<const char* const> m_surfaces;
        };

        const GameSounds IW3_SOUNDS{GameId::IW3, "iw3", IW3::ASSET_TYPE_SOUND, IW3::surfaceTypeNames};
        const GameSounds IW4_SOUNDS{GameId::IW4, "iw4", IW4::ASSET_TYPE_SOUND, IW4::surfaceTypeNames};

        bool SharesSoundSet(const std::string_view stored, const std::string_view compared)
        {
            if (stored.size() > MAX_PHYSICS_SOUND_PREFIX)
                return compared.size() <= MAX_PHYSICS_SOUND_PREFIX && utils::StringEqualsIgnoreCase(stored.substr(0u, MAX_PHYSICS_SOUND_PREFIX), compared);

            return utils::StringEqualsIgnoreCase(stored, compared);
        }

        template<typename PresetAsset_t>
        std::optional<std::string> PresetSharingSoundSet(const std::vector<const Zone*>& zones, const std::string& prefix, const bool allowSamePrefix = false)
        {
            for (const auto* zone : zones)
            {
                for (const auto* preset : zone->m_pools.template PoolAssets<PresetAsset_t>())
                {
                    if (preset->IsReference() || !preset->Asset()->sndAliasPrefix)
                        continue;
                    const std::string_view other = preset->Asset()->sndAliasPrefix;
                    if (allowSamePrefix && utils::StringEqualsIgnoreCase(other, prefix))
                        continue;
                    if (SharesSoundSet(other, prefix) || SharesSoundSet(prefix, other))
                        return std::format(R"(preset "{}" of zone "{}" with the sound prefix "{}")", preset->m_name, zone->m_name, other);
                }
            }

            return std::nullopt;
        }

        std::string AliasName(const std::string& prefix, const char* surface)
        {
            return std::format("{}_{}", prefix, surface);
        }

        template<typename DestinationPresetAsset_t, typename InNamespace_t>
        std::string DestinationPrefix(const GameSounds& source,
                                      const GameSounds& destination,
                                      const std::string& prefix,
                                      const InNamespace_t& inNamespace,
                                      const std::vector<const Zone*>& namespaceZones)
        {
            auto namespaceHasAlias = inNamespace(destination.m_sound_type, AliasName(prefix, "default"));
            for (auto surface = 1uz; surface < destination.m_surfaces.size() && !namespaceHasAlias; surface++)
                namespaceHasAlias = inNamespace(destination.m_sound_type, AliasName(prefix, destination.m_surfaces[surface]));

            const auto keepsPrefix = !namespaceHasAlias && !PresetSharingSoundSet<DestinationPresetAsset_t>(namespaceZones, prefix);
            return keepsPrefix ? prefix : GeneratedPhysicsSoundPrefix(source.m_game, prefix);
        }

        template<typename DestinationPresetAsset_t>
        std::expected<PhysicsSound, std::string> TransferPhysicsSound(ConversionContext& conversion,
                                                                      const GameSounds& source,
                                                                      const GameSounds& destination,
                                                                      const std::string& prefix,
                                                                      const bool perSurface,
                                                                      GenericAssetRegistration& registration)
        {
            const auto lookup = conversion.SourceLookup();
            const auto defaultName = AliasName(prefix, "default");
            const auto* sourceDefault = lookup(source.m_sound_type, defaultName);
            if (!sourceDefault)
            {
                return std::unexpected(std::format(R"(its sound alias "{}" is not in the source scope, so the scope can't tell whether the source game plays )"
                                                   R"(nothing, because no zone loaded with the preset defines it, or a zone the scope lacks defines it)",
                                                   defaultName));
            }

            std::vector<const XAssetInfoGeneric*> selection(destination.m_surfaces.size(), nullptr);
            for (auto surface = 1uz; surface < destination.m_surfaces.size() && surface < source.m_surfaces.size(); surface++)
            {
                if (perSurface)
                    selection[surface] = lookup(source.m_sound_type, AliasName(prefix, source.m_surfaces[surface]));
            }

            const auto& namespaceZones = conversion.DestinationNamespaceZones();
            const auto destinationPrefix = DestinationPrefix<DestinationPresetAsset_t>(
                source,
                destination,
                prefix,
                [&conversion](const asset_type_t type, const std::string& name)
                {
                    return !conversion.FindDestinationNamespace(type, name).empty();
                },
                namespaceZones);
            const auto keepsPrefix = destinationPrefix == prefix;

            if (destinationPrefix.size() > MAX_PHYSICS_SOUND_PREFIX)
            {
                return std::unexpected(std::format(R"(its sound prefix would become "{}", longer than the {} characters both engines keep )"
                                                   R"(when they share sound sets between presets)",
                                                   destinationPrefix,
                                                   MAX_PHYSICS_SOUND_PREFIX));
            }
            if (!keepsPrefix)
            {
                if (const auto sharing = PresetSharingSoundSet<DestinationPresetAsset_t>(namespaceZones, destinationPrefix))
                {
                    return std::unexpected(std::format(
                        R"(its sound prefix would become "{}", which shares its sound set with the destination namespace's {})", destinationPrefix, *sharing));
                }
            }
            if (const auto sharing = PresetSharingSoundSet<DestinationPresetAsset_t>({&conversion.GetDestinationZone()}, destinationPrefix, true))
                return std::unexpected(std::format(R"(its sound prefix "{}" shares its sound set with the converted {})", destinationPrefix, *sharing));

            auto names = std::make_shared<NameMapping>();
            names->m_asset_type = destination.m_sound_type;
            names->m_identity = std::format(R"(the physics sounds "{}" from {})", destinationPrefix, DescribeAsset(*sourceDefault));
            names->m_destination_names.emplace(XAssetInfoGeneric::NormalizeAssetName(sourceDefault->m_name), AliasName(destinationPrefix, "default"));

            auto perSurfaceAliases = false;
            for (auto surface = 1uz; surface < destination.m_surfaces.size(); surface++)
            {
                const auto destinationName = AliasName(destinationPrefix, destination.m_surfaces[surface]);
                if (!selection[surface])
                {
                    names->m_reserved_names.emplace_back(destinationName);
                    continue;
                }

                perSurfaceAliases = true;
                names->m_identity += std::format(", {}", DescribeAsset(*selection[surface]));
                names->m_destination_names.emplace(XAssetInfoGeneric::NormalizeAssetName(selection[surface]->m_name), destinationName);
            }

            if (auto error = conversion.ReserveNames(names))
                return std::unexpected(std::format(R"(its sound aliases can't take the prefix "{}": {})", destinationPrefix, *error));

            std::vector<const XAssetInfoGeneric*> aliases{sourceDefault};
            for (const auto* alias : selection)
            {
                if (alias)
                    aliases.emplace_back(alias);
            }

            for (const auto* alias : aliases)
            {
                const auto ported = conversion.PortNamedDependency(source.m_sound_type, alias->m_name, destination.m_sound_type, names, registration);
                if (!ported)
                {
                    return std::unexpected(std::format(R"(its sound alias "{}" can't be ported as "{}": {})",
                                                       alias->m_name,
                                                       names->DestinationNameOf(alias->m_name).value_or(alias->m_name),
                                                       ported.error()));
                }
            }

            return PhysicsSound{conversion.GetMemory().Dup(destinationPrefix.c_str()), perSurfaceAliases};
        }
    } // namespace

    std::string GeneratedPhysicsSoundPrefix(const GameId sourceGame, const std::string& sourcePrefix)
    {
        auto prefix = std::format("porting_{}_{}", sourceGame == GameId::IW3 ? IW3_SOUNDS.m_short_name : IW4_SOUNDS.m_short_name, sourcePrefix);
        utils::MakeStringLowerCase(prefix);
        return prefix;
    }

    std::vector<std::pair<std::string, std::string>> PlannedPhysicsSoundsIW3ToIW4(const IdentityQuery& query, const std::string& prefix)
    {
        std::vector<std::pair<std::string, std::string>> sounds;
        if (prefix.empty())
            return sounds;

        const auto& stock = query.GetDestinationStock();
        const auto destinationPrefix = DestinationPrefix<IW4::AssetPhysPreset>(
            IW3_SOUNDS,
            IW4_SOUNDS,
            prefix,
            [&stock](const asset_type_t type, const std::string& name)
            {
                return !stock.FindInNamespace(type, name).empty();
            },
            stock.GetNamespaceZones());

        sounds.emplace_back(AliasName(prefix, "default"), AliasName(destinationPrefix, "default"));
        for (auto surface = 1uz; surface < IW4_SOUNDS.m_surfaces.size() && surface < IW3_SOUNDS.m_surfaces.size(); surface++)
        {
            const auto name = AliasName(prefix, IW3_SOUNDS.m_surfaces[surface]);
            if (query.GetSourceScope().Resolve(IW3_SOUNDS.m_sound_type, name))
                sounds.emplace_back(name, AliasName(destinationPrefix, IW4_SOUNDS.m_surfaces[surface]));
        }
        return sounds;
    }

    std::expected<PhysicsSound, std::string>
        TransferPhysicsSoundIW3ToIW4(ConversionContext& conversion, const char* prefix, GenericAssetRegistration& registration)
    {
        if (!prefix[0])
            return PhysicsSound{conversion.GetMemory().Dup(""), true};

        return TransferPhysicsSound<IW4::AssetPhysPreset>(conversion, IW3_SOUNDS, IW4_SOUNDS, prefix, true, registration);
    }

    std::expected<PhysicsSound, std::string>
        TransferPhysicsSoundIW4ToIW3(ConversionContext& conversion, const char* prefix, const bool perSurface, GenericAssetRegistration& registration)
    {
        if (!prefix[0])
            return PhysicsSound{conversion.GetMemory().Dup(""), perSurface};

        for (const auto* zone : conversion.SourceZones())
        {
            for (const auto* preset : zone->m_pools.PoolAssets<IW4::AssetPhysPreset>())
            {
                const auto& other = *preset->Asset();
                if (preset->IsReference() || !other.sndAliasPrefix || !utils::StringEqualsIgnoreCase(other.sndAliasPrefix, prefix))
                    continue;
                if (other.perSurfaceSndAlias != perSurface)
                {
                    return std::unexpected(std::format(R"(IW4 preset "{}" shares its sound prefix "{}" with perSurfaceSndAlias {}, )"
                                                       R"(and the preset IW4 registers first, by name hash, decides for all of them)",
                                                       preset->m_name,
                                                       prefix,
                                                       other.perSurfaceSndAlias ? "on" : "off"));
                }
            }
        }

        return TransferPhysicsSound<IW3::AssetPhysPreset>(conversion, IW4_SOUNDS, IW3_SOUNDS, prefix, perSurface, registration);
    }
} // namespace porting::iw3_iw4
