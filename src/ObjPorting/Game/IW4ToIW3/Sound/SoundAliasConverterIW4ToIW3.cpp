#include "SoundAliasConverterIW4ToIW3.h"

#include "Game/IW3IW4/SoundAliasTransfer.h"
#include "Game/IW3IW4/SoundCurveTransfer.h"
#include "Game/IW3IW4/SpeakerMapTransfer.h"
#include "Game/IW3IW4/StreamedSoundTransfer.h"

#include <algorithm>
#include <format>
#include <unordered_map>

namespace porting::iw4_to_iw3
{
    namespace
    {
        std::string DescribeEntry(const int index, const IW4::snd_alias_t& alias)
        {
            const auto* soundFile = alias.soundFile;
            if (soundFile && soundFile->type == IW4::SAT_LOADED && soundFile->u.loadSnd && soundFile->u.loadSnd->name)
                return std::format(R"(its entry {} ("{}"))", index, soundFile->u.loadSnd->name);
            if (soundFile && soundFile->type == IW4::SAT_STREAMED)
            {
                return std::format(R"(its entry {} ("{}/{}"))",
                                   index,
                                   soundFile->u.streamSnd.dir ? soundFile->u.streamSnd.dir : "",
                                   soundFile->u.streamSnd.name ? soundFile->u.streamSnd.name : "");
            }

            return std::format("its entry {}", index);
        }

        class AliasListConversion
        {
        public:
            AliasListConversion(ConversionContext& conversion, AssetRegistration<IW3::AssetSound>& registration)
                : m_conversion(conversion),
                  m_memory(conversion.GetMemory()),
                  m_registration(registration)
            {
            }

            std::optional<std::string> ConvertEntry(const IW4::snd_alias_t& source, IW3::snd_alias_t& destination)
            {
                if (!source.aliasName)
                    return "it has no name";

                const auto flags = iw3_iw4::RecoverAliasFlagsIW4(source.flags);
                if (!flags)
                    return flags.error();

                if (auto error = ConvertSoundFile(source, *flags, destination))
                    return error;

                if (source.sequence != 0)
                    return std::format("its sequence {} is playback state, which the linker always writes as 0", source.sequence);
                if (source.chainAliasName && source.chainAliasName[0])
                    return std::format(R"(it chains to "{}", a field no stock alias uses and no engine was seen reading)", source.chainAliasName);
                if (source.envelopMin != 0.0f || source.envelopMax != 0.0f || source.envelopPercentage != 0.0f)
                {
                    return std::format("its envelope {}, {}, {} is set, while the linker ignores the envelope columns and no stock alias has one",
                                       source.envelopMin,
                                       source.envelopMax,
                                       source.envelopPercentage);
                }
                if (auto error = iw3_iw4::CheckAliasPitch(source.pitchMin, source.pitchMax))
                    return error;
                if (source.mixerGroup)
                    return std::format(R"(its mixer group "{}" has no IW3 counterpart, and what IW4 does with it is not established)", source.mixerGroup);

                auto playback = *flags;
                const auto channel = iw3_iw4::FindSoundChannelIW4(playback.m_channel);
                const auto distanceChecked = (channel && channel->m_spatialized) || playback.m_min_distance_cull;
                if (playback.m_min_distance_cull)
                {
                    if (!channel || !channel->m_spatialized)
                        return std::format(R"(it doesn't start beyond its maximum distance on the unspatialized channel "{}", which IW3 can't express)",
                                           playback.m_channel);
                    if (source.distMin != 0.0f)
                        return std::format("it doesn't start within its minimum distance {}, which IW3 can't express", source.distMin);
                    playback.m_min_distance_cull = false;
                }
                if (distanceChecked && source.velocityMin > 0.0f)
                    return std::format("it starts only while the listener moves at {} units per second or faster, which IW3 can't express", source.velocityMin);

                auto builtFlags = iw3_iw4::BuildAliasFlagsIW3(playback);
                if (!builtFlags)
                    return builtFlags.error();

                if (!source.volumeFalloffCurve)
                    return "it has no volume falloff curve, which both engines read for spatialized playback";
                auto curve = m_conversion.PortIsolatedDependency<IW4::AssetSoundCurve, IW3::AssetSoundCurve>(
                    source.volumeFalloffCurve, iw3_iw4::CurveIsolation<IW4::SndCurve, IW3::SndCurve>(), m_registration);
                if (!curve)
                    return std::format("its volume falloff curve can't be ported: {}", curve.error());

                if (!source.speakerMap)
                    return "it has no speaker map, which both engines read for unspatialized playback";
                auto speakerMap = ConvertSpeakerMap(*source.speakerMap);
                if (!speakerMap)
                    return speakerMap.error();

                if (source.secondaryAliasName)
                {
                    auto secondary = m_conversion.PortNamedDependency<IW4::AssetSound, IW3::AssetSound>(source.secondaryAliasName, m_registration);
                    if (!secondary)
                        return std::format(R"(its secondary alias "{}" can't be ported: {})", source.secondaryAliasName, secondary.error());
                    destination.secondaryAliasName = m_memory.Dup(secondary->c_str());
                }

                destination.aliasName = m_memory.Dup(source.aliasName);
                destination.subtitle = source.subtitle ? m_memory.Dup(source.subtitle) : nullptr;
                destination.chainAliasName = nullptr;
                destination.sequence = 0;
                destination.volMin = source.volMin;
                destination.volMax = source.volMax;
                destination.pitchMin = source.pitchMin;
                destination.pitchMax = source.pitchMax;
                destination.distMin = source.distMin;
                destination.distMax = source.distMax;
                destination.flags = *builtFlags;
                destination.slavePercentage = source.slavePercentage;
                destination.probability = source.probability;
                destination.lfePercentage = source.lfePercentage;
                destination.centerPercentage = source.centerPercentage;
                destination.startDelay = source.startDelay;
                destination.volumeFalloffCurve = *curve;
                destination.envelopMin = 0.0f;
                destination.envelopMax = 0.0f;
                destination.envelopPercentage = 0.0f;
                destination.speakerMap = *speakerMap;

                return std::nullopt;
            }

        private:
            std::optional<std::string> ConvertSoundFile(const IW4::snd_alias_t& source, const iw3_iw4::AliasFlags& flags, IW3::snd_alias_t& destination)
            {
                const auto* soundFile = source.soundFile;
                if (!soundFile)
                    return "it has no sound file";
                if (static_cast<int>(soundFile->type) != static_cast<int>(flags.m_audio))
                {
                    return std::format("its sound file is {} while its flags say {}",
                                       iw3_iw4::DescribeAliasAudio(static_cast<iw3_iw4::AliasAudio>(soundFile->type)),
                                       iw3_iw4::DescribeAliasAudio(flags.m_audio));
                }
                if (soundFile->type == IW4::SAT_STREAMED)
                    return ConvertStreamedSoundFile(*soundFile, destination);
                if (soundFile->type != IW4::SAT_LOADED)
                    return std::format("its audio type {} is not established", static_cast<int>(soundFile->type));
                if (soundFile->exists != 1)
                    return std::format("its loaded sound is marked as missing ({})", static_cast<int>(soundFile->exists));
                if (!soundFile->u.loadSnd)
                    return "its loaded sound is missing";

                if (const auto existing = m_sound_files.find(soundFile); existing != m_sound_files.end())
                {
                    destination.soundFile = existing->second;
                    return std::nullopt;
                }

                auto loadedSound = m_conversion.PortIsolatedDependency<IW4::AssetLoadedSound, IW3::AssetLoadedSound>(
                    soundFile->u.loadSnd, IsolationRule{.m_max_name_length = 63u}, m_registration);
                if (!loadedSound)
                    return std::format("its loaded sound can't be ported: {}", loadedSound.error());
                if (!*loadedSound)
                    return "its loaded sound is missing";

                auto* converted = m_memory.Alloc<IW3::SoundFile>();
                converted->type = IW3::SAT_LOADED;
                converted->exists = 1;
                converted->u.loadSnd = *loadedSound;
                m_sound_files.emplace(soundFile, converted);
                destination.soundFile = converted;

                return std::nullopt;
            }

            std::optional<std::string> ConvertStreamedSoundFile(const IW4::SoundFile& soundFile, IW3::snd_alias_t& destination)
            {
                if (soundFile.exists != 1)
                    return std::format("its streamed file is marked as missing ({})", static_cast<int>(soundFile.exists));

                if (const auto existing = m_sound_files.find(&soundFile); existing != m_sound_files.end())
                {
                    destination.soundFile = existing->second;
                    return std::nullopt;
                }

                const auto& streamed = soundFile.u.streamSnd;
                const auto location = iw3_iw4::TransferStreamedSound(m_conversion, streamed.dir, streamed.name);
                if (!location)
                    return location.error();

                auto* converted = m_memory.Alloc<IW3::SoundFile>();
                converted->type = IW3::SAT_STREAMED;
                converted->exists = 1;
                converted->u.streamSnd.dir = m_memory.Dup(location->m_directory.c_str());
                converted->u.streamSnd.name = m_memory.Dup(location->m_name.c_str());
                m_sound_files.emplace(&soundFile, converted);
                destination.soundFile = converted;

                return std::nullopt;
            }

            std::expected<IW3::SpeakerMap*, std::string> ConvertSpeakerMap(const IW4::SpeakerMap& source)
            {
                if (const auto existing = m_speaker_maps.find(&source); existing != m_speaker_maps.end())
                    return existing->second;

                const auto routing = iw3_iw4::RecoverSpeakerMap(source);
                if (!routing)
                    return std::unexpected(std::format(R"(its speaker map "{}" can't be converted: {})", source.name ? source.name : "", routing.error()));

                auto* converted = iw3_iw4::BuildSpeakerMapIW3(m_memory, *routing);
                m_speaker_maps.emplace(&source, converted);
                return converted;
            }

            ConversionContext& m_conversion;
            MemoryManager& m_memory;
            AssetRegistration<IW3::AssetSound>& m_registration;
            std::unordered_map<const IW4::SoundFile*, IW3::SoundFile*> m_sound_files;
            std::unordered_map<const IW4::SpeakerMap*, IW3::SpeakerMap*> m_speaker_maps;
        };
    } // namespace

    std::expected<XAssetInfo<IW3::snd_alias_list_t>*, std::string>
        SoundAliasConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::snd_alias_list_t>& sourceAsset, ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        if (source.count <= 0 || !source.head)
            return std::unexpected(std::format("it has {} entries, while the linker requires at least one", source.count));

        const auto& destinationName = conversion.GetDestinationName();
        if (source.count > 2 && conversion.IsPortedUnderAnotherName())
        {
            return std::unexpected(std::format(R"(its {} entries avoid the one played last through selection state kept in the list, )"
                                               R"(which "{}", a second port of it under another name, wouldn't share)",
                                               source.count,
                                               destinationName));
        }

        auto& memory = conversion.GetMemory();
        AssetRegistration<IW3::AssetSound> registration(destinationName);

        auto* destination = memory.Alloc<IW3::snd_alias_list_t>();
        destination->aliasName = memory.Dup(destinationName.c_str());
        destination->count = source.count;
        destination->head = memory.Alloc<IW3::snd_alias_t>(static_cast<std::size_t>(source.count));

        AliasListConversion entries(conversion, registration);
        for (auto i = 0; i < source.count; i++)
        {
            if (auto error = entries.ConvertEntry(source.head[i], destination->head[i]))
                return std::unexpected(std::format("{}: {}", DescribeEntry(i, source.head[i]), *error));
            if (source.aliasName && XAssetInfoGeneric::NormalizeAssetName(source.head[i].aliasName) == XAssetInfoGeneric::NormalizeAssetName(source.aliasName))
                destination->head[i].aliasName = destination->aliasName;
        }

        registration.SetAsset(destination);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<std::pair<asset_type_t, std::string>> SoundAliasConverterIW4ToIW3::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& list = *static_cast<const IW4::snd_alias_list_t*>(sourceAsset.m_ptr);
        for (auto index = 0; list.head && index < list.count; index++)
        {
            const auto* name = list.head[index].secondaryAliasName;
            if (!name || !name[0])
                continue;
            const std::pair<asset_type_t, std::string> dependency(IW4::ASSET_TYPE_SOUND, name);
            if (std::ranges::find(dependencies, dependency) == dependencies.end())
                dependencies.emplace_back(dependency);
        }
        return dependencies;
    }
} // namespace porting::iw4_to_iw3
