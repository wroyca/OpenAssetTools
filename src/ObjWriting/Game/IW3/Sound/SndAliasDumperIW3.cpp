#include "SndAliasDumperIW3.h"

#include "Csv/CsvStream.h"
#include "Game/IW3/Sound/SoundAliasConstantsIW3.h"
#include "Utils/Logging/Log.h"

#include <format>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace IW3;

namespace
{
    constexpr std::pair<unsigned, unsigned> SPEAKER_MAP_FILE_ORDER[]{
        {0u, 0u},
        {1u, 0u},
        {0u, 1u},
        {1u, 1u},
    };

    std::string AssetName(const char* name)
    {
        if (!name)
            return "";

        return name[0] == ',' ? name + 1 : name;
    }

    std::string FormatFloat(const float value)
    {
        return std::format("{}", value);
    }

    std::string GetSoundFileName(const SoundFile* soundFile)
    {
        if (!soundFile)
            return "";

        if (soundFile->type == SAT_LOADED)
            return soundFile->u.loadSnd ? AssetName(soundFile->u.loadSnd->name) : "";

        if (soundFile->type == SAT_STREAMED)
        {
            const auto& streamed = soundFile->u.streamSnd;
            if (streamed.dir && streamed.dir[0])
                return std::format("{}/{}", streamed.dir, streamed.name ? streamed.name : "");

            return streamed.name ? streamed.name : "";
        }

        return "";
    }

    std::string GetTypeName(const unsigned flags)
    {
        switch ((flags & SND_ALIAS_FLAG_TYPE_MASK) >> SND_ALIAS_FLAG_TYPE_SHIFT)
        {
        case SAT_LOADED:
            return "loaded";
        case SAT_STREAMED:
            return "streamed";
        default:
            return "";
        }
    }

    std::string GetChannelName(const unsigned flags)
    {
        const auto channel = (flags & SND_ALIAS_FLAG_CHANNEL_MASK) >> SND_ALIAS_FLAG_CHANNEL_SHIFT;
        if (channel < std::extent_v<decltype(SOUND_CHANNEL_NAMES)>)
            return SOUND_CHANNEL_NAMES[channel];

        return std::to_string(channel);
    }

    std::string GetLoopName(const unsigned flags)
    {
        if (flags & SND_ALIAS_FLAG_RANDOM_LOOPING)
            return "rlooping";
        if (flags & SND_ALIAS_FLAG_LOOPING)
            return "looping";

        return "nonlooping";
    }

    std::string GetMasterSlave(const snd_alias_t& alias)
    {
        if (alias.flags & SND_ALIAS_FLAG_MASTER)
            return "master";
        if (alias.flags & SND_ALIAS_FLAG_SLAVE)
            return FormatFloat(alias.slavePercentage);

        return "";
    }

    std::string GetReverb(const unsigned flags)
    {
        std::string result;
        if (flags & SND_ALIAS_FLAG_FULL_DRY_LEVEL)
            result = "fulldrylevel";
        if (flags & SND_ALIAS_FLAG_NO_WET_LEVEL)
            result += result.empty() ? "nowetlevel" : " nowetlevel";

        return result;
    }

    std::string GetColumnValue(const std::string& column, const snd_alias_t& alias)
    {
        if (column == "name")
            return alias.aliasName ? alias.aliasName : "";
        if (column == "sequence")
            return alias.sequence ? std::to_string(alias.sequence) : "";
        if (column == "file")
            return GetSoundFileName(alias.soundFile);
        if (column == "vol_min")
            return FormatFloat(alias.volMin);
        if (column == "vol_max")
            return FormatFloat(alias.volMax);
        if (column == "pitch_min")
            return FormatFloat(alias.pitchMin);
        if (column == "pitch_max")
            return FormatFloat(alias.pitchMax);
        if (column == "dist_min")
            return FormatFloat(alias.distMin);
        if (column == "dist_max")
            return FormatFloat(alias.distMax);
        if (column == "channel")
            return GetChannelName(alias.flags);
        if (column == "type")
            return GetTypeName(alias.flags);
        if (column == "probability")
            return FormatFloat(alias.probability);
        if (column == "loop")
            return GetLoopName(alias.flags);
        if (column == "masterslave")
            return GetMasterSlave(alias);
        if (column == "subtitle")
            return alias.subtitle ? alias.subtitle : "";
        if (column == "secondaryaliasname")
            return alias.secondaryAliasName ? alias.secondaryAliasName : "";
        if (column == "chainaliasname")
            return alias.chainAliasName ? alias.chainAliasName : "";
        if (column == "volumefalloffcurve")
            return alias.volumeFalloffCurve ? AssetName(alias.volumeFalloffCurve->filename) : "";
        if (column == "startdelay")
            return alias.startDelay ? std::to_string(alias.startDelay) : "";
        if (column == "speakermap")
            return alias.speakerMap && alias.speakerMap->name ? alias.speakerMap->name : "";
        if (column == "reverb")
            return GetReverb(alias.flags);
        if (column == "lfe percentage")
            return FormatFloat(alias.lfePercentage);
        if (column == "center percentage")
            return FormatFloat(alias.centerPercentage);
        if (column == "envelop_min")
            return FormatFloat(alias.envelopMin);
        if (column == "envelop_max")
            return FormatFloat(alias.envelopMax);
        if (column == "envelop percentage")
            return FormatFloat(alias.envelopPercentage);
        if (column == "slave percentage")
            return !(alias.flags & SND_ALIAS_FLAG_SLAVE) && alias.slavePercentage != 0.0f ? FormatFloat(alias.slavePercentage) : "";

        return "";
    }

    void DumpSpeakerMap(AssetDumpingContext& context, const SpeakerMap& speakerMap)
    {
        const auto file = context.OpenAssetFile(std::format("soundaliases/{}.spkrmap", speakerMap.name));
        if (!file)
            return;

        auto& stream = *file;
        stream << SPEAKER_MAP_MAGIC << "\n";

        for (const auto& [sourceIndex, surround] : SPEAKER_MAP_FILE_ORDER)
        {
            stream << "\n\n";

            const auto& channelMap = speakerMap.channelMaps[sourceIndex][surround];
            const auto speakerCount = surround ? 6u : 2u;
            const auto sourceCount = sourceIndex + 1u;

            for (auto speaker = 0u; speaker < speakerCount; speaker++)
            {
                for (auto source = 0u; source < sourceCount; source++)
                {
                    const auto* sourceName = sourceCount == 1 ? SPEAKER_MAP_SOURCE_NAMES[0] : SPEAKER_MAP_SOURCE_NAMES[1 + source];
                    const auto level = speaker < std::extent_v<decltype(MSSChannelMap::speakers)> ? channelMap.speakers[speaker].levels[source] : 0.0f;

                    stream << std::format("{}\t\t{}\t\t{:.4f}\n", sourceName, SPEAKER_MAP_SPEAKER_NAMES[speaker], level);
                }
            }
        }
    }
} // namespace

namespace sound
{
    void SndAliasDumperIW3::Dump(AssetDumpingContext& context)
    {
        std::vector<const XAssetInfo<snd_alias_list_t>*> aliasLists;
        for (const auto* assetInfo : context.m_zone.m_pools)
        {
            if (assetInfo->m_type == AssetSound::EnumEntry && !assetInfo->IsReference())
                aliasLists.emplace_back(static_cast<const XAssetInfo<snd_alias_list_t>*>(assetInfo));
        }

        if (aliasLists.empty())
            return;

        const auto assetFile = context.OpenAssetFile(std::format("soundaliases/{}.csv", context.m_zone.m_name));
        if (!assetFile)
        {
            con::error("Could not create sound alias file for zone '{}'", context.m_zone.m_name);
            return;
        }

        CsvOutputStream csv(*assetFile);
        for (const auto* column : SOUND_ALIAS_COLUMNS)
            csv.WriteColumn(column);
        csv.NextRow();

        std::unordered_set<std::string> dumpedSpeakerMaps;
        std::unordered_map<std::string, const SoundFile*> soundFiles;

        for (const auto* aliasListInfo : aliasLists)
        {
            const auto* aliasList = aliasListInfo->Asset();
            if (!aliasList->head)
                continue;

            for (auto i = 0; i < aliasList->count; i++)
            {
                const auto& alias = aliasList->head[i];

                auto ownFile = false;
                if (alias.soundFile)
                {
                    const auto key = std::format("{}:{}", static_cast<int>(alias.soundFile->type), GetSoundFileName(alias.soundFile));
                    const auto [existing, inserted] = soundFiles.try_emplace(key, alias.soundFile);
                    if (!inserted && existing->second != alias.soundFile)
                    {
                        ownFile = true;
                        existing->second = alias.soundFile;
                    }
                }

                for (const auto* column : SOUND_ALIAS_COLUMNS)
                    csv.WriteColumn(std::string_view(column) == "own file" ? (ownFile ? "1" : "") : GetColumnValue(column, alias));
                csv.NextRow();

                if (alias.speakerMap && alias.speakerMap->name && !alias.speakerMap->isDefault && dumpedSpeakerMaps.emplace(alias.speakerMap->name).second)
                {
                    DumpSpeakerMap(context, *alias.speakerMap);
                }
            }
        }

        context.IncrementProgress();
    }
} // namespace sound
