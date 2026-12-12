#include "LoaderSoundIW3.h"

#include "Csv/CsvStream.h"
#include "Game/IW3/Sound/SoundAliasConstantsIW3.h"
#include "SearchPath/SearchPathSearchOptions.h"
#include "Utils/Logging/Log.h"
#include "Utils/StringUtils.h"

#include <algorithm>
#include <cfloat>
#include <expected>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace IW3;

namespace
{
    class AliasRow
    {
    public:
        AliasRow(const std::vector<std::string>& header, const std::vector<std::string>& row)
        {
            for (auto i = 0u; i < header.size() && i < row.size(); i++)
            {
                if (!row[i].empty())
                    m_values.emplace(header[i], row[i]);
            }
        }

        [[nodiscard]] const std::string* Get(const std::string& column) const
        {
            const auto found = m_values.find(column);
            return found != m_values.end() ? &found->second : nullptr;
        }

        [[nodiscard]] std::string GetString(const std::string& column) const
        {
            const auto* value = Get(column);
            return value ? *value : std::string();
        }

    private:
        std::unordered_map<std::string, std::string> m_values;
    };

    class LoaderSoundAlias final : public AssetCreator<AssetSound>
    {
    public:
        LoaderSoundAlias(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto fileName = std::format("soundaliases/{}.csv", assetName);
            if (m_search_path.Open(fileName).IsOpen())
                return LoadFile(fileName, nullptr, context);

            const auto aliasFile = FindAliasFile(assetName);
            if (!aliasFile)
                return AssetCreationResult::NoAction();

            return LoadFile(*aliasFile, &assetName, context);
        }

    private:
        std::optional<std::string> FindAliasFile(const std::string& aliasName)
        {
            if (!m_alias_files_indexed)
            {
                m_alias_files_indexed = true;

                std::vector<std::string> fileNames;
                m_search_path.Find(SearchPathSearchOptions().FilterPrefix("soundaliases/").FilterExtensions(".csv"),
                                   [&fileNames](const std::string& path)
                                   {
                                       fileNames.emplace_back(path);
                                   });

                for (auto& fileName : fileNames)
                {
                    std::ranges::replace(fileName, '\\', '/');
                    const auto file = m_search_path.Open(fileName);
                    if (!file.IsOpen())
                        continue;

                    const CsvInputStream csv(*file.m_stream);
                    std::vector<std::string> row;
                    while (csv.NextRow(row))
                    {
                        if (!row.empty() && !row[0].empty() && row[0][0] != '#' && row[0] != "name")
                            m_alias_files.try_emplace(row[0], fileName);
                    }
                }
            }

            const auto found = m_alias_files.find(aliasName);
            if (found == m_alias_files.end())
                return std::nullopt;

            return found->second;
        }

        struct AliasFile
        {
            std::vector<std::string> listOrder;
            std::unordered_map<std::string, std::vector<AliasRow>> lists;
        };

        std::expected<const AliasFile*, AssetCreationResult> ReadAliasFile(const std::string& fileName)
        {
            if (const auto cached = m_alias_file_cache.find(fileName); cached != m_alias_file_cache.end())
                return &cached->second;

            const auto file = m_search_path.Open(fileName);
            if (!file.IsOpen())
                return std::unexpected(AssetCreationResult::NoAction());

            const CsvInputStream csv(*file.m_stream);
            std::vector<std::string> header;
            std::vector<std::string> row;

            while (header.empty() && csv.NextRow(row))
            {
                if (!row.empty() && row[0] == "name")
                {
                    header = row;
                    for (auto& column : header)
                        utils::MakeStringLowerCase(column);
                }
            }

            if (header.empty())
            {
                con::error("Sound alias file {}: missing 'name' and/or 'file' columns", fileName);
                return std::unexpected(AssetCreationResult::Failure());
            }

            AliasFile aliasFile;
            while (csv.NextRow(row))
            {
                if (row.empty() || row[0].empty() || row[0][0] == '#')
                    continue;

                AliasRow alias(header, row);
                if (alias.GetString("file").empty())
                {
                    con::error("Sound alias file {}: alias '{}' is missing a file", fileName, row[0]);
                    return std::unexpected(AssetCreationResult::Failure());
                }

                auto [entry, inserted] = aliasFile.lists.try_emplace(row[0]);
                if (inserted)
                    aliasFile.listOrder.emplace_back(row[0]);

                entry->second.emplace_back(std::move(alias));
            }

            return &m_alias_file_cache.emplace(fileName, std::move(aliasFile)).first->second;
        }

        AssetCreationResult LoadFile(const std::string& fileName, const std::string* aliasName, AssetCreationContext& context)
        {
            auto aliasFileResult = ReadAliasFile(fileName);
            if (!aliasFileResult)
                return std::move(aliasFileResult.error());

            m_file_name = fileName;
            const auto& listOrder = (*aliasFileResult)->listOrder;
            const auto& lists = (*aliasFileResult)->lists;

            auto result = AssetCreationResult::NoAction();
            for (const auto& listName : listOrder)
            {
                if (aliasName && listName != *aliasName)
                    continue;

                if (!m_created_aliases.emplace(listName).second)
                    continue;

                auto listResult = CreateAliasList(listName, lists.at(listName), context);
                if (!listResult.HasBeenSuccessful())
                    return listResult;

                if (!aliasName || listName == *aliasName)
                    result = std::move(listResult);
            }

            return result;
        }

        AssetCreationResult CreateAliasList(const std::string& name, const std::vector<AliasRow>& rows, AssetCreationContext& context)
        {
            AssetRegistration<AssetSound> registration(name);

            auto* aliasList = m_memory.Alloc<snd_alias_list_t>();
            aliasList->aliasName = m_memory.Dup(name.c_str());
            aliasList->count = static_cast<int>(rows.size());
            aliasList->head = m_memory.Alloc<snd_alias_t>(rows.size());

            for (auto i = 0u; i < rows.size(); i++)
            {
                if (!ReadAlias(aliasList->head[i], aliasList->aliasName, rows[i], registration, context))
                    return AssetCreationResult::Failure();
            }

            registration.SetAsset(aliasList);
            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

        bool ReadFloat(const AliasRow& row, const std::string& column, float& out, const float min, const float max) const
        {
            const auto* value = row.Get(column);
            if (!value)
                return true;

            const CsvCell cell(*value);
            if (!cell.AsFloat(out))
            {
                con::error("Sound alias file {}: {} '{}' is not a number", m_file_name, column, *value);
                return false;
            }

            if (out < min || out > max)
            {
                con::error("Sound alias file {}: {} '{}' is not within the range of '{}'-'{}'", m_file_name, column, *value, min, max);
                return false;
            }

            return true;
        }

        bool ReadInt(const AliasRow& row, const std::string& column, int& out) const
        {
            const auto* value = row.Get(column);
            if (!value)
                return true;

            const CsvCell cell(*value);
            if (!cell.AsInt32(out))
            {
                con::error("Sound alias file {}: {} '{}' is not an integer", m_file_name, column, *value);
                return false;
            }

            return true;
        }

        bool ReadChannel(const AliasRow& row, unsigned& flags) const
        {
            const auto value = row.GetString("channel");
            if (value.empty())
                return true;

            for (auto i = 0u; i < std::extent_v<decltype(SOUND_CHANNEL_NAMES)>; i++)
            {
                if (utils::StringEqualsIgnoreCase(value, SOUND_CHANNEL_NAMES[i]))
                {
                    flags |= i << SND_ALIAS_FLAG_CHANNEL_SHIFT;
                    return true;
                }
            }

            con::error("Sound alias file {}: Unknown sound channel '{}'", m_file_name, value);
            return false;
        }

        bool ReadType(const AliasRow& row, snd_alias_type_t& type) const
        {
            const auto value = row.GetString("type");
            if (value.empty() || utils::StringEqualsIgnoreCase(value, "loaded"))
                type = SAT_LOADED;
            else if (utils::StringEqualsIgnoreCase(value, "streamed") || utils::StringEqualsIgnoreCase(value, "primed"))
                type = SAT_STREAMED;
            else
            {
                con::error("Sound alias file {}: Unknown sound type '{}'; should be primed, streamed or loaded", m_file_name, value);
                return false;
            }

            return true;
        }

        bool ReadLoop(const AliasRow& row, unsigned& flags) const
        {
            const auto value = row.GetString("loop");
            if (value.empty() || utils::StringEqualsIgnoreCase(value, "nonlooping"))
                return true;

            if (utils::StringEqualsIgnoreCase(value, "looping"))
                flags |= SND_ALIAS_FLAG_LOOPING;
            else if (utils::StringEqualsIgnoreCase(value, "rlooping"))
                flags |= SND_ALIAS_FLAG_LOOPING | SND_ALIAS_FLAG_RANDOM_LOOPING;
            else
            {
                con::error("Sound alias file {}: Unknown sound looping type '{}'; valid values are 'looping, rlooping, nonlooping'", m_file_name, value);
                return false;
            }

            return true;
        }

        bool ReadMasterSlave(const AliasRow& row, snd_alias_t& alias, unsigned& flags) const
        {
            const auto value = row.GetString("masterslave");
            if (value.empty())
                return true;

            if (utils::StringEqualsIgnoreCase(value, "master"))
            {
                flags |= SND_ALIAS_FLAG_MASTER;
                return true;
            }

            flags |= SND_ALIAS_FLAG_SLAVE;
            return ReadFloat(row, "masterslave", alias.slavePercentage, 0.0f, 1.0f);
        }

        bool ReadStaleSlavePercentage(const AliasRow& row, snd_alias_t& alias, const unsigned flags) const
        {
            if (flags & SND_ALIAS_FLAG_SLAVE || row.GetString("slave percentage").empty())
                return true;

            return ReadFloat(row, "slave percentage", alias.slavePercentage, 0.0f, 1.0f);
        }

        static void ReadReverb(const AliasRow& row, unsigned& flags)
        {
            const auto value = row.GetString("reverb");
            if (value.find("fulldrylevel") != std::string::npos)
                flags |= SND_ALIAS_FLAG_FULL_DRY_LEVEL;
            if (value.find("nowetlevel") != std::string::npos)
                flags |= SND_ALIAS_FLAG_NO_WET_LEVEL;
        }

        const char* DupOrNull(const std::string& value) const
        {
            return value.empty() ? nullptr : m_memory.Dup(value.c_str());
        }

        SoundFile* CreateSoundFile(const std::string& fileName,
                                   const snd_alias_type_t type,
                                   const bool ownFile,
                                   AssetRegistration<AssetSound>& registration,
                                   AssetCreationContext& context)
        {
            XAssetInfo<LoadedSound>* loadedSound = nullptr;
            if (type == SAT_LOADED)
            {
                loadedSound = context.LoadDependency<AssetLoadedSound>(fileName);
                if (!loadedSound)
                {
                    con::error("Sound alias file {}: Failed to load sound '{}'", m_file_name, fileName);
                    return nullptr;
                }

                registration.AddDependency(loadedSound);
            }

            auto& soundFile = m_sound_files[std::format("{}:{}", static_cast<int>(type), fileName)];
            if (soundFile && !ownFile)
                return soundFile;

            soundFile = m_memory.Alloc<SoundFile>();
            soundFile->type = static_cast<char>(type);
            soundFile->exists = true;

            if (loadedSound)
                soundFile->u.loadSnd = loadedSound->Asset();
            else
            {
                const auto separator = fileName.find_last_of("/\\");
                if (separator == std::string::npos)
                {
                    soundFile->u.streamSnd.dir = nullptr;
                    soundFile->u.streamSnd.name = m_memory.Dup(fileName.c_str());
                }
                else
                {
                    soundFile->u.streamSnd.dir = m_memory.Dup(fileName.substr(0, separator).c_str());
                    soundFile->u.streamSnd.name = m_memory.Dup(fileName.substr(separator + 1).c_str());
                }
            }

            return soundFile;
        }

        bool ReadAlias(
            snd_alias_t& alias, const char* aliasName, const AliasRow& row, AssetRegistration<AssetSound>& registration, AssetCreationContext& context)
        {
            alias.aliasName = aliasName;
            alias.subtitle = DupOrNull(row.GetString("subtitle"));
            alias.secondaryAliasName = DupOrNull(row.GetString("secondaryaliasname"));
            alias.chainAliasName = DupOrNull(row.GetString("chainaliasname"));

            alias.volMin = 1.0f;
            alias.pitchMin = 1.0f;
            alias.distMin = 120.0f;
            alias.distMax = 600.0f;
            alias.probability = 1.0f;

            if (!ReadInt(row, "sequence", alias.sequence) || !ReadFloat(row, "vol_min", alias.volMin, 0.0f, 1.0f)
                || !ReadFloat(row, "pitch_min", alias.pitchMin, -FLT_MAX, FLT_MAX))
                return false;

            alias.volMax = alias.volMin;
            alias.pitchMax = alias.pitchMin;

            if (!ReadFloat(row, "vol_max", alias.volMax, 0.0f, 1.0f) || !ReadFloat(row, "pitch_max", alias.pitchMax, -FLT_MAX, FLT_MAX)
                || !ReadFloat(row, "dist_min", alias.distMin, -FLT_MAX, FLT_MAX) || !ReadFloat(row, "dist_max", alias.distMax, -FLT_MAX, FLT_MAX)
                || !ReadFloat(row, "probability", alias.probability, -FLT_MAX, FLT_MAX) || !ReadInt(row, "startdelay", alias.startDelay)
                || !ReadFloat(row, "lfe percentage", alias.lfePercentage, 0.0f, 1.0f)
                || !ReadFloat(row, "center percentage", alias.centerPercentage, 0.0f, 1.0f)
                || !ReadFloat(row, "envelop_min", alias.envelopMin, -FLT_MAX, FLT_MAX) || !ReadFloat(row, "envelop_max", alias.envelopMax, -FLT_MAX, FLT_MAX)
                || !ReadFloat(row, "envelop percentage", alias.envelopPercentage, -FLT_MAX, FLT_MAX))
                return false;

            if (alias.pitchMin <= 0.0f)
            {
                con::error("Sound alias file {}: sound alias '{}' has pitch_min {} <= 0", m_file_name, aliasName, alias.pitchMin);
                return false;
            }

            if (alias.distMin <= 0.0f || alias.distMin >= alias.distMax)
            {
                con::error(
                    "Sound alias file {}: sound alias '{}' has invalid dist_min {} and dist_max {}", m_file_name, aliasName, alias.distMin, alias.distMax);
                return false;
            }

            auto flags = 0u;
            snd_alias_type_t type;
            if (!ReadChannel(row, flags) || !ReadType(row, type) || !ReadLoop(row, flags) || !ReadMasterSlave(row, alias, flags)
                || !ReadStaleSlavePercentage(row, alias, flags))
                return false;

            ReadReverb(row, flags);
            flags |= static_cast<unsigned>(type) << SND_ALIAS_FLAG_TYPE_SHIFT;
            alias.flags = static_cast<int>(flags);

            alias.soundFile = CreateSoundFile(row.GetString("file"), type, row.GetString("own file") == "1", registration, context);
            if (!alias.soundFile)
                return false;

            const auto curveName = row.GetString("volumefalloffcurve");
            auto* curve = context.LoadDependency<AssetSoundCurve>(curveName);
            if (curve)
            {
                registration.AddDependency(curve);
                alias.volumeFalloffCurve = curve->Asset();
            }
            else if (!curveName.empty())
            {
                con::error("Sound alias file {}: Volume Falloff Curve '{}' not found.", m_file_name, curveName);
                return false;
            }

            const auto speakerMapName = row.GetString("speakermap");
            if (!speakerMapName.empty())
            {
                alias.speakerMap = GetSpeakerMap(speakerMapName);
                if (!alias.speakerMap)
                    return false;
            }
            else
                alias.speakerMap = GetDefaultSpeakerMap();

            return true;
        }

        SpeakerMap* GetDefaultSpeakerMap()
        {
            if (m_default_speaker_map)
                return m_default_speaker_map;

            auto* speakerMap = m_memory.Alloc<SpeakerMap>();
            speakerMap->isDefault = true;
            speakerMap->name = "";

            for (auto surround = 0; surround < 2; surround++)
            {
                auto& mono = speakerMap->channelMaps[0][surround];
                auto& stereo = speakerMap->channelMaps[1][surround];
                mono.speakerCount = surround ? 6 : 2;
                stereo.speakerCount = surround ? 6 : 2;

                for (auto speaker = 0; speaker < mono.speakerCount; speaker++)
                {
                    mono.speakers[speaker].speaker = speaker;
                    mono.speakers[speaker].numLevels = 1;
                    mono.speakers[speaker].levels[0] = speaker < 2 ? 0.5f : 0.0f;

                    stereo.speakers[speaker].speaker = speaker;
                    stereo.speakers[speaker].numLevels = 2;
                    stereo.speakers[speaker].levels[0] = speaker == 0 ? 1.0f : 0.0f;
                    stereo.speakers[speaker].levels[1] = speaker == 1 ? 1.0f : 0.0f;
                }
            }

            m_default_speaker_map = speakerMap;
            return speakerMap;
        }

        SpeakerMap* GetSpeakerMap(const std::string& name)
        {
            const auto existing = m_speaker_maps.find(name);
            if (existing != m_speaker_maps.end())
                return existing->second;

            const auto fileName = std::format("soundaliases/{}.spkrmap", name);
            const auto file = m_search_path.Open(fileName);
            if (!file.IsOpen())
            {
                con::error("Sound alias file {}: Speaker Map '{}' not found.", m_file_name, name);
                return nullptr;
            }

            std::vector<std::string> tokens;
            std::string token;
            while (*file.m_stream >> token)
                tokens.emplace_back(std::move(token));

            if (tokens.empty() || tokens[0] != SPEAKER_MAP_MAGIC)
            {
                con::error("\"{}\" does not appear to be a spkrmap file", fileName);
                return nullptr;
            }

            auto* speakerMap = m_memory.Alloc<SpeakerMap>();
            speakerMap->isDefault = false;
            speakerMap->name = m_memory.Dup(name.c_str());

            constexpr std::pair<unsigned, unsigned> mapOrder[]{
                {0u, 0u},
                {1u, 0u},
                {0u, 1u},
                {1u, 1u},
            };

            auto tokenIndex = 1u;
            for (const auto& [sourceIndex, surround] : mapOrder)
            {
                auto& channelMap = speakerMap->channelMaps[sourceIndex][surround];
                const auto speakerCount = surround ? 6u : 2u;
                const auto sourceCount = sourceIndex + 1u;

                channelMap.speakerCount = static_cast<int>(speakerCount);

                for (auto speaker = 0u; speaker < speakerCount; speaker++)
                {
                    auto& levels = channelMap.speakers[speaker];
                    levels.speaker = static_cast<int>(speaker);
                    levels.numLevels = static_cast<int>(sourceCount);

                    for (auto source = 0u; source < sourceCount; source++)
                    {
                        const auto* expectedSource = sourceCount == 1 ? SPEAKER_MAP_SOURCE_NAMES[0] : SPEAKER_MAP_SOURCE_NAMES[1 + source];
                        const auto* expectedSpeaker = SPEAKER_MAP_SPEAKER_NAMES[speaker];

                        if (tokenIndex + 3 > tokens.size() || tokens[tokenIndex] != expectedSource || tokens[tokenIndex + 1] != expectedSpeaker)
                        {
                            con::error("spkrMap parse failure on file \"{}\": expected '{} {}'", fileName, expectedSource, expectedSpeaker);
                            return nullptr;
                        }

                        const CsvCell volume(tokens[tokenIndex + 2]);
                        if (!volume.AsFloat(levels.levels[source]) || levels.levels[source] < 0.0f || levels.levels[source] > 1.0f)
                        {
                            con::error(
                                "spkrMap parse failure on file \"{}\": token '{}' is not a float value in the range 0-1", fileName, tokens[tokenIndex + 2]);
                            return nullptr;
                        }

                        tokenIndex += 3;
                    }
                }
            }

            m_speaker_maps.emplace(name, speakerMap);
            return speakerMap;
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
        std::string m_file_name;
        bool m_alias_files_indexed = false;
        std::unordered_map<std::string, std::string> m_alias_files;
        std::unordered_set<std::string> m_created_aliases;
        std::unordered_map<std::string, AliasFile> m_alias_file_cache;
        std::unordered_map<std::string, SpeakerMap*> m_speaker_maps;
        std::unordered_map<std::string, SoundFile*> m_sound_files;
        SpeakerMap* m_default_speaker_map = nullptr;
    };
} // namespace

namespace sound
{
    std::unique_ptr<AssetCreator<AssetSound>> CreateSoundAliasLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<LoaderSoundAlias>(memory, searchPath);
    }
} // namespace sound
