#include "SoundAliasConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/SoundCompatibility.h"
#include "Game/IW3IW4/SoundAliasTransfer.h"
#include "Game/IW3IW4/SoundCurveTransfer.h"
#include "Game/IW3IW4/SpeakerMapTransfer.h"
#include "Game/IW3IW4/StreamedSoundTransfer.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>
#include <unordered_map>

namespace porting::iw3_to_iw4
{
    namespace
    {
        std::string DescribeEntry(const int index, const IW3::snd_alias_t& alias)
        {
            const auto* soundFile = alias.soundFile;
            if (soundFile && soundFile->type == IW3::SAT_LOADED && soundFile->u.loadSnd && soundFile->u.loadSnd->name)
                return std::format(R"(its entry {} ("{}"))", index, soundFile->u.loadSnd->name);
            if (soundFile && soundFile->type == IW3::SAT_STREAMED)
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
            AliasListConversion(ConversionContext& conversion, AssetRegistration<IW4::AssetSound>& registration)
                : m_conversion(conversion),
                  m_memory(conversion.GetMemory()),
                  m_registration(registration)
            {
            }

            std::optional<std::string> ConvertEntry(const IW3::snd_alias_t& source, IW4::snd_alias_t& destination)
            {
                if (!source.aliasName)
                    return "it has no name";

                const auto flags = iw3_iw4::RecoverAliasFlagsIW3(source.flags);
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
                if (auto error = CheckPitch(source))
                    return error;

                auto builtFlags = iw3_iw4::BuildAliasFlagsIW4(*flags);
                if (!builtFlags)
                    return builtFlags.error();

                if (!source.volumeFalloffCurve)
                    return "it has no volume falloff curve, which both engines read for spatialized playback";
                auto curve = m_conversion.PortIsolatedDependency<IW3::AssetSoundCurve, IW4::AssetSoundCurve>(
                    source.volumeFalloffCurve, iw3_iw4::CurveIsolation<IW3::SndCurve, IW4::SndCurve>(), m_registration);
                if (!curve)
                    return std::format("its volume falloff curve can't be ported: {}", curve.error());

                if (!source.speakerMap)
                    return "it has no speaker map, which both engines read for unspatialized playback";
                auto speakerMap = ConvertSpeakerMap(*source.speakerMap);
                if (!speakerMap)
                    return speakerMap.error();

                if (source.secondaryAliasName)
                {
                    auto secondary = m_conversion.PortNamedDependency<IW3::AssetSound, IW4::AssetSound>(source.secondaryAliasName, m_registration);
                    if (!secondary)
                        return std::format(R"(its secondary alias "{}" can't be ported: {})", source.secondaryAliasName, secondary.error());
                    destination.secondaryAliasName = m_memory.Dup(secondary->c_str());
                }

                destination.aliasName = m_memory.Dup(source.aliasName);
                destination.subtitle = source.subtitle ? m_memory.Dup(source.subtitle) : nullptr;
                destination.chainAliasName = nullptr;
                destination.mixerGroup = nullptr;
                destination.sequence = 0;
                destination.volMin = source.volMin;
                destination.volMax = source.volMax;
                destination.pitchMin = source.pitchMin;
                destination.pitchMax = source.pitchMax;
                destination.distMin = source.distMin;
                destination.distMax = source.distMax;
                destination.velocityMin = 0.0f;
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

            [[nodiscard]] bool NeedsIw3Pitch() const
            {
                return m_iw3_pitch;
            }

        private:
            std::optional<std::string> CheckPitch(const IW3::snd_alias_t& source)
            {
                auto error = iw3_iw4::CheckAliasPitch(source.pitchMin, source.pitchMax);
                if (!error)
                    return std::nullopt;
                if (!std::isfinite(source.pitchMin) || !std::isfinite(source.pitchMax) || source.pitchMin > iw3_iw4::ALIAS_MAX_PITCH
                    || source.pitchMax > iw3_iw4::ALIAS_MAX_PITCH || !m_conversion.HasCapability(RuntimeCapability::IW4X_IW3_SOUND_PITCH))
                    return error;
                if (source.pitchMin < iw3_iw4::IW4X_IW3_MIN_PITCH || source.pitchMax < iw3_iw4::IW4X_IW3_MIN_PITCH)
                {
                    return std::format("its pitch range {} to {} goes below {}, the lowest frequency ratio XAudio2 plays, which IW4x can't lower its clamp past",
                                       source.pitchMin,
                                       source.pitchMax,
                                       iw3_iw4::IW4X_IW3_MIN_PITCH);
                }
                if (auto required = m_conversion.RequireCapability(RuntimeCapability::IW4X_IW3_SOUND_PITCH, IW4::ASSET_TYPE_SOUND))
                    return required;
                m_iw3_pitch = true;
                return std::nullopt;
            }

            std::optional<std::string> ConvertSoundFile(const IW3::snd_alias_t& source, const iw3_iw4::AliasFlags& flags, IW4::snd_alias_t& destination)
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
                if (soundFile->type == IW3::SAT_STREAMED)
                    return ConvertStreamedSoundFile(*soundFile, destination);
                if (soundFile->type != IW3::SAT_LOADED)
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

                auto loadedSound = m_conversion.PortIsolatedDependency<IW3::AssetLoadedSound, IW4::AssetLoadedSound>(
                    soundFile->u.loadSnd, IsolationOf(iw3_iw4::LoadedSoundNaming()), m_registration);
                if (!loadedSound)
                    return std::format("its loaded sound can't be ported: {}", loadedSound.error());
                if (!*loadedSound)
                    return "its loaded sound is missing";

                auto* converted = m_memory.Alloc<IW4::SoundFile>();
                converted->type = IW4::SAT_LOADED;
                converted->exists = 1;
                converted->u.loadSnd = *loadedSound;
                m_sound_files.emplace(soundFile, converted);
                destination.soundFile = converted;

                return std::nullopt;
            }

            std::optional<std::string> ConvertStreamedSoundFile(const IW3::SoundFile& soundFile, IW4::snd_alias_t& destination)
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

                auto* converted = m_memory.Alloc<IW4::SoundFile>();
                converted->type = IW4::SAT_STREAMED;
                converted->exists = 1;
                converted->u.streamSnd.dir = m_memory.Dup(location->m_directory.c_str());
                converted->u.streamSnd.name = m_memory.Dup(location->m_name.c_str());
                m_sound_files.emplace(&soundFile, converted);
                destination.soundFile = converted;

                return std::nullopt;
            }

            std::expected<IW4::SpeakerMap*, std::string> ConvertSpeakerMap(const IW3::SpeakerMap& source)
            {
                if (const auto existing = m_speaker_maps.find(&source); existing != m_speaker_maps.end())
                    return existing->second;

                const auto routing = iw3_iw4::RecoverSpeakerMap(source);
                if (!routing)
                    return std::unexpected(std::format(R"(its speaker map "{}" can't be converted: {})", source.name ? source.name : "", routing.error()));

                auto* converted = iw3_iw4::BuildSpeakerMapIW4(m_memory, *routing);
                m_speaker_maps.emplace(&source, converted);
                return converted;
            }

            ConversionContext& m_conversion;
            MemoryManager& m_memory;
            AssetRegistration<IW4::AssetSound>& m_registration;
            std::unordered_map<const IW3::SoundFile*, IW4::SoundFile*> m_sound_files;
            std::unordered_map<const IW3::SpeakerMap*, IW4::SpeakerMap*> m_speaker_maps;
            bool m_iw3_pitch = false;
        };

        std::optional<std::string> AddCompatibilityRecord(const IW4::snd_alias_list_t& list, ConversionContext& conversion)
        {
            for (auto index = 0; index < list.count; index++)
            {
                if (std::string_view(list.head[index].aliasName) != std::string_view(list.aliasName))
                {
                    return std::format(R"(its entry {} is named "{}", while IW4x finds the record that lowers its pitch clamp by the name of the list, "{}")",
                                       index,
                                       list.head[index].aliasName,
                                       list.aliasName);
                }
            }

            const auto recordName = iw3_iw4::SoundCompatibilityRecordName(list.aliasName);
            if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, recordName))
                return std::format("its compatibility record can't be created: {}", *error);

            auto& memory = conversion.GetMemory();
            const auto text = iw3_iw4::WriteSoundCompatibility(iw3_iw4::SoundCompatibility{.m_iw3_pitch = true});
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

    std::expected<XAssetInfo<IW4::snd_alias_list_t>*, std::string>
        SoundAliasConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::snd_alias_list_t>& sourceAsset, ConversionContext& conversion) const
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
        AssetRegistration<IW4::AssetSound> registration(destinationName);

        auto* destination = memory.Alloc<IW4::snd_alias_list_t>();
        destination->aliasName = memory.Dup(destinationName.c_str());
        destination->count = source.count;
        destination->head = memory.Alloc<IW4::snd_alias_t>(static_cast<std::size_t>(source.count));

        AliasListConversion entries(conversion, registration);
        for (auto i = 0; i < source.count; i++)
        {
            if (auto error = entries.ConvertEntry(source.head[i], destination->head[i]))
                return std::unexpected(std::format("{}: {}", DescribeEntry(i, source.head[i]), *error));
            if (source.aliasName && XAssetInfoGeneric::NormalizeAssetName(source.head[i].aliasName) == XAssetInfoGeneric::NormalizeAssetName(source.aliasName))
                destination->head[i].aliasName = destination->aliasName;
        }

        if (entries.NeedsIw3Pitch())
        {
            if (auto error = AddCompatibilityRecord(*destination, conversion))
                return std::unexpected(*error);
        }

        registration.SetAsset(destination);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<std::pair<asset_type_t, std::string>> SoundAliasConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& list = *static_cast<const IW3::snd_alias_list_t*>(sourceAsset.m_ptr);
        for (auto index = 0; list.head && index < list.count; index++)
        {
            const auto* name = list.head[index].secondaryAliasName;
            if (!name || !name[0])
                continue;
            const std::pair<asset_type_t, std::string> dependency(IW3::ASSET_TYPE_SOUND, name);
            if (std::ranges::find(dependencies, dependency) == dependencies.end())
                dependencies.emplace_back(dependency);
        }
        return dependencies;
    }

    std::vector<std::string> SoundAliasConverterIW3ToIW4::ResourceDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::string> resources;
        const auto& list = *static_cast<const IW3::snd_alias_list_t*>(sourceAsset.m_ptr);
        for (auto index = 0; list.head && index < list.count; index++)
        {
            const auto* soundFile = list.head[index].soundFile;
            if (!soundFile || soundFile->type != IW3::SAT_STREAMED)
                continue;
            const auto path = iw3_iw4::StreamedSoundPath(soundFile->u.streamSnd.dir, soundFile->u.streamSnd.name);
            if (path && std::ranges::find(resources, *path) == resources.end())
                resources.emplace_back(*path);
        }
        return resources;
    }

    std::vector<DependencyIdentity> SoundAliasConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_SOUND_CURVE)
            return {Isolated(iw3_iw4::CurveNaming())};
        if (dependencyType == IW3::ASSET_TYPE_LOADED_SOUND)
            return {Isolated(iw3_iw4::LoadedSoundNaming())};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
