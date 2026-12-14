#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace stock_test;

namespace
{
    std::uint64_t Fnv(const void* data, const std::size_t size)
    {
        auto hash = 0xcbf29ce484222325ull;
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (auto i = 0uz; i < size; i++)
        {
            hash ^= bytes[i];
            hash *= 0x100000001b3ull;
        }
        return hash;
    }

    std::string Head(const char* data, const std::size_t size)
    {
        std::string text;
        for (auto i = 0uz; i < std::min<std::size_t>(size, 16u); i++)
            text += std::format("{:02x}", static_cast<unsigned char>(data[i]));
        return text.empty() ? "-" : text;
    }

    std::string Pcm16(const char* data, const std::size_t size, const unsigned channels)
    {
        if (!data || size < 2u || channels == 0u)
            return "pcm=-";
        const auto count = size / 2u;
        auto minimum = 0;
        auto maximum = 0;
        auto zeros = 0uz;
        auto leading = 0uz;
        auto trailing = 0uz;
        auto seenNonZero = false;
        for (auto i = 0uz; i < count; i++)
        {
            std::int16_t value;
            std::memcpy(&value, data + i * 2u, sizeof(value));
            minimum = std::min<int>(minimum, value);
            maximum = std::max<int>(maximum, value);
            if (value == 0)
            {
                zeros++;
                if (!seenNonZero)
                    leading++;
                trailing++;
            }
            else
            {
                seenNonZero = true;
                trailing = 0;
            }
        }
        auto channelDifference = 0uz;
        if (channels == 2u)
        {
            for (auto i = 0uz; i + 1u < count; i += 2u)
            {
                std::int16_t left;
                std::int16_t right;
                std::memcpy(&left, data + i * 2u, sizeof(left));
                std::memcpy(&right, data + i * 2u + 2u, sizeof(right));
                channelDifference += left != right ? 1u : 0u;
            }
        }
        return std::format(
            "pcm=min:{},max:{},zeros:{},lead:{},trail:{},odd:{},chdiff:{}", minimum, maximum, zeros, leading, trailing, size % 2u, channelDifference);
    }

    void DumpPayload(const std::string& game, const std::string& zone, const std::string& name, const char* data, const std::size_t size)
    {
        const auto* directory = std::getenv("OAT_SURVEY_SOUND_DIR");
        if (!directory || !data)
            return;
        auto fileName = std::format("{}__{}__{}.bin", game, zone, name);
        std::ranges::replace(fileName, '/', '!');
        std::ofstream stream(fs::path(directory) / fileName, std::ios::binary);
        stream.write(data, static_cast<std::streamsize>(size));
    }

    std::vector<std::string> Shard(std::vector<std::string> names)
    {
        const auto* shard = std::getenv("OAT_SURVEY_SHARD");
        if (!shard)
            return names;
        unsigned index = 0;
        unsigned count = 1;
        if (std::sscanf(shard, "%u/%u", &index, &count) != 2 || count == 0)
            return names;
        std::vector<std::string> mine;
        for (auto i = 0uz; i < names.size(); i++)
        {
            if (i % count == index)
                mine.emplace_back(names[i]);
        }
        return mine;
    }

    std::vector<std::string> ZoneNames(const fs::path& directory)
    {
        std::vector<std::string> zoneNames;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            if (entry.path().extension() == ".ff")
                zoneNames.emplace_back(entry.path().stem().string());
        }
        std::ranges::sort(zoneNames);
        return Shard(std::move(zoneNames));
    }

    template<typename SourceAsset_t> void PortEach(const std::string& game, const std::string& zoneName, const Zone& zone, const GameId destinationGame)
    {
        if (!std::getenv("OAT_SURVEY_SOUND_PORT"))
            return;
        for (const auto* asset : zone.m_pools.PoolAssets<SourceAsset_t>())
        {
            if (asset->IsReference())
                continue;
            porting_test::Destination destination(destinationGame, "SoundSurvey");
            porting::AssetPorter porter(porting::SourceScope(zone), destination.m_context);
            const auto result = porter.Port(*asset);
            std::string reason;
            if (!result)
            {
                reason = result.error();
                std::ranges::replace(reason, '\t', ' ');
                std::ranges::replace(reason, '\n', ' ');
            }
            else
                porter.Complete();
            std::cout << std::format("SNDPORT\t{}\t{}\t{}\t{}\t{}\n", game, zoneName, asset->m_name, result ? "OK" : "FAIL", reason);
        }
    }

    class FamilyZones
    {
    public:
        explicit FamilyZones(const fs::path& directory)
            : m_directory(directory)
        {
        }

        std::vector<const Zone*> For(const std::string& zoneName)
        {
            const auto multiplayer = zoneName.ends_with("_mp") || zoneName.starts_with("mp_");
            const std::vector<std::string> names =
                multiplayer ? std::vector<std::string>{"localized_code_post_gfx_mp", "localized_common_mp", "code_post_gfx_mp", "common_mp"}
                            : std::vector<std::string>{"localized_code_post_gfx", "localized_common", "code_post_gfx", "common"};
            std::vector<const Zone*> zones;
            for (const auto& name : names)
            {
                if (name == zoneName || !fs::exists(m_directory / std::format("{}.ff", name)))
                    continue;
                auto loaded = m_zones.find(name);
                if (loaded == m_zones.end())
                    loaded = m_zones.emplace(name, LoadStockZone(m_directory, name)).first;
                zones.emplace_back(loaded->second.get());
            }
            return zones;
        }

    private:
        fs::path m_directory;
        std::map<std::string, std::unique_ptr<Zone>> m_zones;
    };

    template<typename SourceAsset_t>
    void PortListEach(const std::string& game,
                      const std::string& zoneName,
                      const Zone& zone,
                      FamilyZones& family,
                      const GameId destinationGame,
                      ISearchPath* sourceResources,
                      const porting::DestinationStock& stock)
    {
        if (!std::getenv("OAT_SURVEY_SOUND_LIST_PORT"))
            return;
        const porting::SourceScope scope(zone, family.For(zoneName), sourceResources);
        for (const auto* asset : zone.m_pools.PoolAssets<SourceAsset_t>())
        {
            if (asset->IsReference())
                continue;
            porting_test::Destination destination(destinationGame, "SoundSurvey");
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port(*asset);
            std::string reason;
            if (!result)
            {
                reason = result.error();
                std::ranges::replace(reason, '\t', ' ');
                std::ranges::replace(reason, '\n', ' ');
            }
            else
                porter.Complete();
            std::cout << std::format("SNDLISTPORT\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                     game,
                                     zoneName,
                                     static_cast<int>(SourceAsset_t::EnumEntry),
                                     asset->m_name,
                                     result ? "OK" : "FAIL",
                                     reason);
        }
    }

    template<typename Alias_t>
    void PrintAlias(const std::string& game, const std::string& zoneName, const char* listName, const int index, const Alias_t& alias)
    {
        std::string file = "-";
        auto type = -1;
        if (alias.soundFile)
        {
            type = static_cast<int>(alias.soundFile->type);
            if (type == 1)
                file = alias.soundFile->u.loadSnd && alias.soundFile->u.loadSnd->name ? alias.soundFile->u.loadSnd->name : "?";
            else if (type == 2)
                file = std::format("{}/{}",
                                   alias.soundFile->u.streamSnd.dir ? alias.soundFile->u.streamSnd.dir : "",
                                   alias.soundFile->u.streamSnd.name ? alias.soundFile->u.streamSnd.name : "");
        }
        std::string extra;
        if constexpr (requires { alias.mixerGroup; })
            extra = std::format("\tmixer={}\tvelocityMin={}", alias.mixerGroup ? alias.mixerGroup : "-", alias.velocityMin);
        std::cout << std::format(
            "SNDALIAS\t{}\t{}\t{}\t{}\ttype={}\texists={}\tfile={}\tflags={:#x}\tsequence={}\tvol={}:{}\tpitch={}:{}\tdist={}:{}\tslave={}\tprobability={}"
            "\tlfe={}\tcenter={}\tstartDelay={}\tcurve={}\tenvelop={}:{}:{}\tspeakerMap={}\tsecondary={}\tchain={}\tsubtitle={}{}\n",
            game,
            zoneName,
            listName ? listName : "",
            index,
            type,
            alias.soundFile ? static_cast<int>(alias.soundFile->exists) : -1,
            file,
            static_cast<unsigned>(alias.flags),
            alias.sequence,
            alias.volMin,
            alias.volMax,
            alias.pitchMin,
            alias.pitchMax,
            alias.distMin,
            alias.distMax,
            alias.slavePercentage,
            alias.probability,
            alias.lfePercentage,
            alias.centerPercentage,
            alias.startDelay,
            alias.volumeFalloffCurve && alias.volumeFalloffCurve->filename ? alias.volumeFalloffCurve->filename : "-",
            alias.envelopMin,
            alias.envelopMax,
            alias.envelopPercentage,
            alias.speakerMap ? std::format("{}{}", alias.speakerMap->name ? alias.speakerMap->name : "", alias.speakerMap->isDefault ? "(default)" : "") : "-",
            alias.secondaryAliasName ? alias.secondaryAliasName : "-",
            alias.chainAliasName ? alias.chainAliasName : "-",
            alias.subtitle ? 1 : 0,
            extra);
    }

    std::string SpeakerMapText(const IW3::SpeakerMap& map)
    {
        std::string text = std::format("{}|{}", map.name ? map.name : "", map.isDefault ? 1 : 0);
        for (auto input = 0; input < 2; input++)
        {
            for (auto output = 0; output < 2; output++)
            {
                const auto& channelMap = map.channelMaps[input][output];
                text += std::format("|{}.{}:{}", input, output, channelMap.speakerCount);
                for (auto i = 0; i < 6; i++)
                {
                    const auto& speaker = channelMap.speakers[i];
                    text += std::format(" s{}n{}={},{}", speaker.speaker, speaker.numLevels, speaker.levels[0], speaker.levels[1]);
                }
            }
        }
        return text;
    }

    std::string SpeakerMapText(const IW4::SpeakerMap& map)
    {
        std::string text = std::format("{}|{}", map.name ? map.name : "", map.isDefault ? 1 : 0);
        for (auto input = 0; input < 2; input++)
        {
            for (auto output = 0; output < 2; output++)
            {
                const auto& levels = map.channelMaps[input].speakers[output];
                text += std::format("|{}.{}:{}", input, output, levels.levelCount);
                for (const auto byte : levels.unknown_1)
                    text += std::format("{:02x}", byte);
                for (auto i = 0; i < levels.levelCount && levels.levels; i++)
                {
                    const auto& level = levels.levels[i];
                    text += std::format(" c{}s{}u{:02x}{:02x}={}", level.channel, level.speaker, level.unused[0], level.unused[1], level.gain);
                }
            }
        }
        return text;
    }

    template<typename Curve_t> std::string CurveText(const Curve_t& curve)
    {
        auto text = std::format("{}", static_cast<int>(curve.knotCount));
        for (const auto& knot : curve.knots)
            text += std::format(" {}:{}", knot[0], knot[1]);
        return text;
    }

    template<typename CurveAsset_t> void SurveyCurves(const std::string& game, const std::string& zoneName, const Zone& zone)
    {
        if (!std::getenv("OAT_SURVEY_SOUND_ALIAS"))
            return;
        for (const auto* asset : zone.m_pools.PoolAssets<CurveAsset_t>())
        {
            if (asset->IsReference())
            {
                std::cout << std::format("SNDCURVEREF\t{}\t{}\t{}\n", game, zoneName, asset->m_name);
                continue;
            }
            std::cout << std::format("SNDCURVE\t{}\t{}\t{}\t{}\n", game, zoneName, asset->m_name, CurveText(*asset->Asset()));
        }
    }

    template<typename SoundAsset_t> void SurveySpeakerMaps(const std::string& game, const std::string& zoneName, const Zone& zone)
    {
        if (!std::getenv("OAT_SURVEY_SOUND_ALIAS"))
            return;
        std::vector<const void*> seen;
        for (const auto* asset : zone.m_pools.PoolAssets<SoundAsset_t>())
        {
            if (asset->IsReference())
                continue;
            const auto& list = *asset->Asset();
            for (auto i = 0; i < list.count; i++)
            {
                const auto* map = list.head[i].speakerMap;
                if (!map)
                    continue;
                const auto known = std::ranges::find(seen, static_cast<const void*>(map)) != seen.end();
                if (!known)
                {
                    seen.emplace_back(map);
                    std::cout << std::format("SPKR\t{}\t{}\t{}\t{}\n", game, zoneName, seen.size() - 1u, SpeakerMapText(*map));
                }
                const auto index = std::ranges::find(seen, static_cast<const void*>(map)) - seen.begin();
                std::cout << std::format("SPKRUSE\t{}\t{}\t{}\t{}\t{}\n", game, zoneName, list.aliasName ? list.aliasName : "", i, index);
            }
        }
    }

    template<typename SoundAsset_t> void SurveyAliases(const std::string& game, const std::string& zoneName, const Zone& zone)
    {
        if (!std::getenv("OAT_SURVEY_SOUND_ALIAS"))
            return;
        for (const auto* asset : zone.m_pools.PoolAssets<SoundAsset_t>())
        {
            if (asset->IsReference())
                continue;
            const auto& list = *asset->Asset();
            for (auto i = 0; i < list.count; i++)
                PrintAlias(game, zoneName, list.aliasName, i, list.head[i]);
        }
    }

    struct SurveyResources
    {
        SurveyResources(const char* sourceVariable, const char* destinationVariable)
        {
            if (!std::getenv("OAT_SURVEY_SOUND_LIST_PORT") || !std::getenv(sourceVariable) || !std::getenv(destinationVariable))
                return;
            m_source = LoadResources(fs::path(std::getenv(sourceVariable)) / "main");
            m_destination = LoadResources(fs::path(std::getenv(destinationVariable)) / "main");
            m_stock = porting::DestinationStock({}, m_destination.get());
        }

        std::unique_ptr<SearchPaths> m_source;
        std::unique_ptr<SearchPaths> m_destination;
        porting::DestinationStock m_stock;
    };

    TEST_CASE("Stock IW3 loaded sounds", "[.stock][porting][iw3][sound][survey]")
    {
        const auto* root = std::getenv("OAT_IW3_PATH");
        if (!root)
            SKIP("OAT_IW3_PATH must be set");
        const auto directory = fs::path(root) / "zone" / "english";
        FamilyZones family(directory);
        const SurveyResources resources("OAT_IW3_PATH", "OAT_IW4_PATH");
        for (const auto& zoneName : ZoneNames(directory))
        {
            const auto zone = LoadStockZone(directory, zoneName);
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetLoadedSound>())
            {
                if (asset->IsReference())
                {
                    std::cout << std::format("SNDREF\tiw3\t{}\t{}\n", zoneName, asset->m_name);
                    continue;
                }
                const auto& sound = *asset->Asset();
                const auto& info = sound.sound.info;
                std::cout << std::format("SND\tiw3\t{}\t{}\tformat={}\tdata_ptr={:#x}\tdata_len={}\trate={}\tbits={}\tchannels={}\tsamples={}\tblock={}"
                                         "\tinitial_ptr={:#x}\thash={:016x}\thead={}\t{}\n",
                                         zoneName,
                                         asset->m_name,
                                         info.format,
                                         info.data_ptr,
                                         info.data_len,
                                         info.rate,
                                         info.bits,
                                         info.channels,
                                         info.samples,
                                         info.block_size,
                                         info.initial_ptr,
                                         sound.sound.data ? Fnv(sound.sound.data, info.data_len) : 0u,
                                         Head(sound.sound.data, sound.sound.data ? info.data_len : 0u),
                                         info.format == 1 && info.bits == 16 ? Pcm16(sound.sound.data, info.data_len, info.channels) : "pcm=-");
                DumpPayload("iw3", zoneName, asset->m_name, sound.sound.data, info.data_len);
            }
            PortEach<IW3::AssetLoadedSound>("iw3", zoneName, *zone, GameId::IW4);
            SurveyAliases<IW3::AssetSound>("iw3", zoneName, *zone);
            SurveyCurves<IW3::AssetSoundCurve>("iw3", zoneName, *zone);
            SurveySpeakerMaps<IW3::AssetSound>("iw3", zoneName, *zone);
            PortListEach<IW3::AssetSoundCurve>("iw3", zoneName, *zone, family, GameId::IW4, resources.m_source.get(), resources.m_stock);
            PortListEach<IW3::AssetSound>("iw3", zoneName, *zone, family, GameId::IW4, resources.m_source.get(), resources.m_stock);
        }
    }

    TEST_CASE("Stock IW4 loaded sounds", "[.stock][porting][iw4][sound][survey]")
    {
        const auto* root = std::getenv("OAT_IW4_PATH");
        if (!root)
            SKIP("OAT_IW4_PATH must be set");
        const auto directory = fs::path(root) / "zone" / "english";
        FamilyZones family(directory);
        const SurveyResources resources("OAT_IW4_PATH", "OAT_IW3_PATH");
        for (const auto& zoneName : ZoneNames(directory))
        {
            const auto zone = LoadStockZone(directory, zoneName);
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetLoadedSound>())
            {
                if (asset->IsReference())
                {
                    std::cout << std::format("SNDREF\tiw4\t{}\t{}\n", zoneName, asset->m_name);
                    continue;
                }
                const auto& sound = asset->Asset()->sound;
                std::cout << std::format("SND\tiw4\t{}\t{}\tformat={}\tchannels={}\trate={}\tavgbytes={}\tblockalign={}\tbits={}\tcbsize={}\tunknown={}\tdata_"
                                         "len={}\tplayBegin={}\tplayLength={}\tloopBegin={}\tloopLength={}\tloopCount={}\thash={:016x}\thead={}\t{}\n",
                                         zoneName,
                                         asset->m_name,
                                         sound.wFormatTag,
                                         sound.nChannels,
                                         sound.nSamplesPerSec,
                                         sound.nAvgBytesPerSec,
                                         sound.nBlockAlign,
                                         sound.wBitsPerSample,
                                         sound.cbSize,
                                         Head(reinterpret_cast<const char*>(sound.unknown_18), sizeof(sound.unknown_18)),
                                         sound.data_len,
                                         sound.playBegin,
                                         sound.playLength,
                                         sound.loopBegin,
                                         sound.loopLength,
                                         sound.loopCount,
                                         sound.data ? Fnv(sound.data, sound.data_len) : 0u,
                                         Head(sound.data, sound.data ? sound.data_len : 0u),
                                         sound.wFormatTag == 1 && sound.wBitsPerSample == 16 ? Pcm16(sound.data, sound.data_len, sound.nChannels) : "pcm=-");
                DumpPayload("iw4", zoneName, asset->m_name, sound.data, sound.data_len);
            }
            PortEach<IW4::AssetLoadedSound>("iw4", zoneName, *zone, GameId::IW3);
            SurveyAliases<IW4::AssetSound>("iw4", zoneName, *zone);
            SurveyCurves<IW4::AssetSoundCurve>("iw4", zoneName, *zone);
            SurveySpeakerMaps<IW4::AssetSound>("iw4", zoneName, *zone);
            PortListEach<IW4::AssetSoundCurve>("iw4", zoneName, *zone, family, GameId::IW3, resources.m_source.get(), resources.m_stock);
            PortListEach<IW4::AssetSound>("iw4", zoneName, *zone, family, GameId::IW3, resources.m_source.get(), resources.m_stock);
        }
    }
} // namespace

namespace
{
    TEST_CASE("Stock IW3 sound curves of the same name", "[.stock][porting][iw3][sound][survey]")
    {
        if (!std::getenv("OAT_IW3_PATH"))
            SKIP("OAT_IW3_PATH must be set");

        const auto zoneDirectory = stock_test::fs::path(std::getenv("OAT_IW3_PATH")) / "zone" / "english";
        for (const auto* zoneName : {"mp_citystreets", "localized_common_mp", "localized_code_post_gfx_mp", "common_mp", "code_post_gfx_mp"})
        {
            const auto zone = stock_test::LoadStockZone(zoneDirectory, zoneName);
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetSoundCurve>())
            {
                if (asset->IsReference())
                    continue;
                std::string knots;
                for (auto i = 0; i < asset->Asset()->knotCount; i++)
                    knots += std::format(" ({}, {})", asset->Asset()->knots[i][0], asset->Asset()->knots[i][1]);
                std::cout << std::format("CURVE\t{}\t\"{}\"\t{}\t{}\n", zoneName, asset->m_name, asset->Asset()->knotCount, knots);
            }
        }
    }
} // namespace

namespace
{
    template<typename Image_t> void PrintSpecialImages(const std::string& game, const std::string& zoneName, const Zone& zone)
    {
        for (const auto* asset : zone.m_pools.PoolAssets<Image_t>())
        {
            const auto name = asset->IsReference() ? asset->m_name.substr(1) : asset->m_name;
            if (name.empty() || (name[0] != '$' && name[0] != '*'))
                continue;
            const auto* image = asset->Asset();
            const auto embedded = !asset->IsReference() && image->texture.loadDef && image->texture.loadDef->resourceSize > 0;
            std::string fields;
            if (!asset->IsReference() && image->texture.loadDef)
            {
                const auto& def = *image->texture.loadDef;
                fields =
                    std::format("map {} {}x{}x{} format {} levels {} semantic {} category {} noPicmip {} picmip {} {} track {} size {} hash {:x}",
                                static_cast<int>(image->mapType),
                                image->width,
                                image->height,
                                image->depth,
                                def.format,
                                static_cast<int>(def.levelCount),
                                static_cast<int>(image->semantic),
                                static_cast<int>(image->category),
                                static_cast<int>(image->noPicmip),
                                static_cast<int>(image->picmip.platform[0]),
                                static_cast<int>(image->picmip.platform[1]),
                                static_cast<int>(image->track),
                                static_cast<long long>(def.resourceSize),
                                std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(def.data),
                                                                               static_cast<size_t>(std::max(0LL, static_cast<long long>(def.resourceSize))))));
            }
            std::cout << std::format("SPECIALIMAGE\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                     game,
                                     zoneName,
                                     name,
                                     asset->IsReference() ? "reference" : "asset",
                                     embedded ? "embedded" : "external",
                                     fields);
        }
    }

    TEST_CASE("Stock engine-owned image names", "[.stock][porting][iw3][iw4][image][survey]")
    {
        if (!std::getenv("OAT_IW3_PATH") || !std::getenv("OAT_IW4_PATH"))
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto iw3 = stock_test::fs::path(std::getenv("OAT_IW3_PATH")) / "zone" / "english";
        const auto iw4 = stock_test::fs::path(std::getenv("OAT_IW4_PATH")) / "zone" / "english";
        for (const auto* zoneName : {"code_post_gfx_mp", "common_mp", "localized_code_post_gfx_mp", "mp_citystreets", "mp_crash"})
            PrintSpecialImages<IW3::AssetImage>("iw3", zoneName, *stock_test::LoadStockZone(iw3, zoneName));
        for (const auto* zoneName : {"code_post_gfx_mp", "common_mp", "localized_code_post_gfx_mp", "mp_brecourt", "mp_rust"})
            PrintSpecialImages<IW4::AssetImage>("iw4", zoneName, *stock_test::LoadStockZone(iw4, zoneName));
    }
} // namespace
