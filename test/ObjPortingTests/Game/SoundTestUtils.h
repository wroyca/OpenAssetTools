#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/SoundAliasTransfer.h"
#include "Game/IW4/IW4.h"
#include "PortingTestUtils.h"
#include "SearchPath/ISearchPath.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace sound_test
{
    using Knots = std::vector<std::pair<float, float>>;

    struct RoutingGains
    {
        std::vector<float> m_mono_stereo;
        std::vector<float> m_mono_surround;
        std::vector<float> m_stereo_stereo;
        std::vector<float> m_stereo_surround;
    };

    inline const RoutingGains DEFAULT_ROUTING{
        {0.5f, 0.5f},
        {0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.0f, 1.0f},
        {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    };

    inline const RoutingGains RADIO_ROUTING{
        {0.5f, 0.5f},
        {0.45f, 0.45f, 0.1f, 0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.0f, 1.0f},
        {0.5f, 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    };

    inline const std::vector<float>& GainsOf(const RoutingGains& routing, const std::size_t input, const std::size_t output)
    {
        if (input == 0u)
            return output == 0u ? routing.m_mono_stereo : routing.m_mono_surround;
        return output == 0u ? routing.m_stereo_stereo : routing.m_stereo_surround;
    }

    inline unsigned ChannelIndex(const std::span<const porting::iw3_iw4::SoundChannel> channels, const std::string& name)
    {
        const auto channel = std::ranges::find(channels, name, &porting::iw3_iw4::SoundChannel::m_name);
        REQUIRE(channel != channels.end());
        return static_cast<unsigned>(channel - channels.begin());
    }

    inline int Iw3Flags(const std::string& channel, const unsigned low, const unsigned type = 1u)
    {
        return static_cast<int>(low | (type << 6u) | (ChannelIndex(porting::iw3_iw4::SoundChannelsIW3(), channel) << 8u));
    }

    inline int Iw4Flags(const std::string& channel, const unsigned low, const unsigned type = 1u)
    {
        return static_cast<int>(low | (type << 7u) | (ChannelIndex(porting::iw3_iw4::SoundChannelsIW4(), channel) << 9u));
    }

    template<typename LoadedSound_t> void FillPcm(MemoryManager& memory, LoadedSound_t& sound);

    template<> inline void FillPcm(MemoryManager& memory, IW3::LoadedSound& sound)
    {
        auto& info = sound.sound.info;
        info.format = 1;
        info.data_len = 8u;
        info.rate = 22050u;
        info.bits = 16;
        info.channels = 1;
        info.samples = 4u;
        info.block_size = 2u;
        sound.sound.data = memory.Alloc<char>(8u);
        std::memcpy(sound.sound.data, "\x01\x00\xff\x7f\x00\x80\x34\x12", 8u);
    }

    template<> inline void FillPcm(MemoryManager& memory, IW4::LoadedSound& sound)
    {
        auto& mss = sound.sound;
        mss.wFormatTag = 1u;
        mss.nChannels = 1u;
        mss.nSamplesPerSec = 22050u;
        mss.nBlockAlign = 2u;
        mss.nAvgBytesPerSec = 44100u;
        mss.wBitsPerSample = 16u;
        mss.data_len = 8u;
        mss.data = memory.Alloc<char>(8u);
        std::memcpy(mss.data, "\x01\x00\xff\x7f\x00\x80\x34\x12", 8u);
    }

    template<typename Game_t> struct GameTypes;

    template<> struct GameTypes<IW3::snd_alias_list_t>
    {
        using LoadedSound = IW3::LoadedSound;
        using SndCurve = IW3::SndCurve;
        using SpeakerMap = IW3::SpeakerMap;
        using Alias = IW3::snd_alias_t;
        using List = IW3::snd_alias_list_t;
        using SoundFile = IW3::SoundFile;
        static constexpr auto LOADED_SOUND = IW3::ASSET_TYPE_LOADED_SOUND;
        static constexpr auto SOUND_CURVE = IW3::ASSET_TYPE_SOUND_CURVE;
        static constexpr auto SOUND = IW3::ASSET_TYPE_SOUND;
    };

    template<> struct GameTypes<IW4::snd_alias_list_t>
    {
        using LoadedSound = IW4::LoadedSound;
        using SndCurve = IW4::SndCurve;
        using SpeakerMap = IW4::SpeakerMap;
        using Alias = IW4::snd_alias_t;
        using List = IW4::snd_alias_list_t;
        using SoundFile = IW4::SoundFile;
        static constexpr auto LOADED_SOUND = IW4::ASSET_TYPE_LOADED_SOUND;
        static constexpr auto SOUND_CURVE = IW4::ASSET_TYPE_SOUND_CURVE;
        static constexpr auto SOUND = IW4::ASSET_TYPE_SOUND;
    };

    inline void FillMap(MemoryManager&, IW3::SpeakerMap& map, const RoutingGains& routing)
    {
        for (auto input = 0uz; input < 2u; input++)
        {
            const auto channels = input + 1u;
            for (auto output = 0uz; output < 2u; output++)
            {
                const auto speakers = output == 0u ? 2u : 6u;
                const auto& gains = GainsOf(routing, input, output);
                auto& channelMap = map.channelMaps[input][output];
                channelMap.speakerCount = static_cast<int>(speakers);
                for (auto speaker = 0u; speaker < speakers; speaker++)
                {
                    channelMap.speakers[speaker].speaker = static_cast<int>(speaker);
                    channelMap.speakers[speaker].numLevels = static_cast<int>(channels);
                    for (auto channel = 0u; channel < channels; channel++)
                        channelMap.speakers[speaker].levels[channel] = gains[speaker * channels + channel];
                }
            }
        }
    }

    inline void FillMap(MemoryManager& memory, IW4::SpeakerMap& map, const RoutingGains& routing)
    {
        for (auto input = 0uz; input < 2u; input++)
        {
            const auto channels = input + 1u;
            for (auto output = 0uz; output < 2u; output++)
            {
                const auto speakers = output == 0u ? 2u : 6u;
                const auto& gains = GainsOf(routing, input, output);
                auto& levels = map.channelMaps[input].speakers[output];
                levels.levelCount = static_cast<unsigned char>(speakers * channels);
                levels.levels = memory.Alloc<IW4::MSSSpeakerLevel>(speakers * channels);
                for (auto index = 0u; index < speakers * channels; index++)
                {
                    levels.levels[index].channel = static_cast<unsigned char>(index % channels);
                    levels.levels[index].speaker = static_cast<unsigned char>(index / channels);
                    levels.levels[index].gain = gains[index];
                }
            }
        }
    }

    template<typename List_t> class SourceBuilder
    {
        using Types = GameTypes<List_t>;

    public:
        explicit SourceBuilder(const GameId game, const std::string& zoneName)
            : m_zone(porting_test::CreateSourceZone(game, zoneName)),
              m_target(m_zone.get())
        {
        }

        explicit SourceBuilder(Zone& zone)
            : m_target(&zone)
        {
        }

        typename Types::LoadedSound* Sound(const std::string& name)
        {
            auto& memory = m_target->Memory();
            auto* sound = memory.Alloc<typename Types::LoadedSound>();
            sound->name = memory.Dup(name.c_str());
            FillPcm(memory, *sound);
            m_infos.emplace_back(m_target->m_pools.AddAsset(Types::LOADED_SOUND, name, sound, {}, {}, {}));
            return sound;
        }

        typename Types::SndCurve* Curve(const std::string& name, const Knots& knots, const std::optional<int> knotCount = std::nullopt)
        {
            auto& memory = m_target->Memory();
            auto* curve = memory.Alloc<typename Types::SndCurve>();
            curve->filename = memory.Dup(name.c_str());
            curve->knotCount = static_cast<decltype(curve->knotCount)>(knotCount.value_or(static_cast<int>(knots.size())));
            for (auto i = 0uz; i < knots.size(); i++)
            {
                curve->knots[i][0] = knots[i].first;
                curve->knots[i][1] = knots[i].second;
            }
            m_infos.emplace_back(m_target->m_pools.AddAsset(Types::SOUND_CURVE, name, curve, {}, {}, {}));
            return curve;
        }

        typename Types::SpeakerMap* Map(const std::string& name, const bool isDefault, const RoutingGains& routing)
        {
            auto& memory = m_target->Memory();
            auto* map = memory.Alloc<typename Types::SpeakerMap>();
            map->isDefault = isDefault;
            map->name = memory.Dup(name.c_str());
            FillMap(memory, *map, routing);
            return map;
        }

        typename Types::Alias Entry(
            const std::string& name, typename Types::LoadedSound* sound, typename Types::SndCurve* curve, typename Types::SpeakerMap* map, const int flags)
        {
            auto& memory = m_target->Memory();
            typename Types::Alias alias{};
            alias.aliasName = memory.Dup(name.c_str());
            auto* soundFile = memory.Alloc<typename Types::SoundFile>();
            soundFile->type = static_cast<decltype(soundFile->type)>(1);
            soundFile->exists = 1;
            soundFile->u.loadSnd = sound;
            alias.soundFile = soundFile;
            alias.volMin = 1.0f;
            alias.volMax = 1.0f;
            alias.pitchMin = 1.0f;
            alias.pitchMax = 1.0f;
            alias.distMin = 120.0f;
            alias.distMax = 600.0f;
            alias.flags = flags;
            alias.slavePercentage = 1.0f;
            alias.probability = 1.0f;
            alias.volumeFalloffCurve = curve;
            alias.speakerMap = map;
            return alias;
        }

        void Stream(typename Types::Alias& alias, const char* directory, const char* name)
        {
            auto& memory = m_target->Memory();
            auto* soundFile = memory.Alloc<typename Types::SoundFile>();
            soundFile->type = static_cast<decltype(soundFile->type)>(2);
            soundFile->exists = 1;
            soundFile->u.streamSnd.dir = memory.Dup(directory);
            soundFile->u.streamSnd.name = memory.Dup(name);
            alias.soundFile = soundFile;
        }

        List_t* List(const std::string& name, const std::vector<typename Types::Alias>& entries)
        {
            auto& memory = m_target->Memory();
            auto* list = memory.Alloc<List_t>();
            list->aliasName = memory.Dup(name.c_str());
            list->count = static_cast<int>(entries.size());
            list->head = memory.Alloc<typename Types::Alias>(entries.size());
            std::ranges::copy(entries, list->head);

            std::vector<XAssetInfoGeneric*> dependencies;
            for (const auto& entry : entries)
            {
                for (auto* info : m_infos)
                {
                    const auto used =
                        (entry.soundFile && entry.soundFile->type == 1 && info->m_ptr == entry.soundFile->u.loadSnd) || info->m_ptr == entry.volumeFalloffCurve;
                    if (used && std::ranges::find(dependencies, info) == dependencies.end())
                        dependencies.emplace_back(info);
                }
            }
            m_target->m_pools.AddAsset(Types::SOUND, name, list, std::move(dependencies), {}, {});
            return list;
        }

        std::unique_ptr<Zone> m_zone;

    private:
        Zone* m_target;
        std::vector<XAssetInfoGeneric*> m_infos;
    };

    inline std::vector<std::uint8_t> MakeWave(const unsigned channels, const unsigned sampleRate, const unsigned frames, const bool extraChunks)
    {
        std::vector<std::uint8_t> bytes;
        const auto put16 = [&bytes](const unsigned value)
        {
            bytes.emplace_back(static_cast<std::uint8_t>(value));
            bytes.emplace_back(static_cast<std::uint8_t>(value >> 8u));
        };
        const auto put32 = [&put16](const unsigned value)
        {
            put16(value & 0xFFFFu);
            put16(value >> 16u);
        };
        const auto tag = [&bytes](const char* text)
        {
            bytes.insert(bytes.end(), text, text + 4);
        };

        tag("RIFF");
        put32(0u);
        tag("WAVE");
        if (extraChunks)
        {
            tag("bext");
            put32(7u);
            for (auto i = 0u; i < 8u; i++)
                bytes.emplace_back(static_cast<std::uint8_t>(i));
        }
        tag("fmt ");
        put32(16u);
        put16(1u);
        put16(channels);
        put32(sampleRate);
        put32(sampleRate * channels * 2u);
        put16(channels * 2u);
        put16(16u);
        tag("data");
        put32(frames * channels * 2u);
        for (auto i = 0u; i < frames * channels; i++)
            put16((i * 2654435761u) >> 16u);
        if (extraChunks)
        {
            tag("LIST");
            put32(4u);
            tag("INFO");
        }

        const auto riffSize = static_cast<unsigned>(bytes.size() - 8u);
        for (auto i = 0u; i < 4u; i++)
            bytes[4u + i] = static_cast<std::uint8_t>(riffSize >> (8u * i));
        return bytes;
    }

    inline std::vector<std::uint8_t> MakeMpeg(const bool mpeg1, const bool stereo, const bool id3, const unsigned frameCount)
    {
        std::vector<std::uint8_t> bytes;
        if (id3)
            bytes.insert(bytes.end(), {'I', 'D', '3', 3, 0, 0, 0, 0, 0, 5, 'T', 'E', 'S', 'T', '!'});

        const auto length = mpeg1 ? 417u : 208u;
        for (auto frame = 0u; frame < frameCount; frame++)
        {
            bytes.insert(bytes.end(),
                         {
                             0xFFu,
                             static_cast<std::uint8_t>(mpeg1 ? 0xFBu : 0xF3u),
                             static_cast<std::uint8_t>(mpeg1 ? 0x90u : 0x80u),
                             static_cast<std::uint8_t>(stereo ? 0x00u : 0xC0u),
                         });
            for (auto i = 4u; i < length; i++)
                bytes.emplace_back(static_cast<std::uint8_t>(frame * 31u + i));
        }

        return bytes;
    }

    inline std::string AsText(const std::vector<std::uint8_t>& bytes)
    {
        return {bytes.begin(), bytes.end()};
    }

    inline std::vector<std::uint8_t> ReadResource(ISearchPath& searchPath, const std::string& path)
    {
        const auto file = searchPath.Open(path);
        REQUIRE(file.IsOpen());
        std::vector<std::uint8_t> data(static_cast<std::size_t>(file.m_length));
        file.m_stream->read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return data;
    }

    template<typename List_t> List_t* AddDefaultSoundList(Zone& zone, const std::string& name)
    {
        SourceBuilder<List_t> builder(zone);
        auto* sound = builder.Sound(name + ".wav");
        auto* curve = builder.Curve(name + "_curve",
                                    {
                                        {0.0f, 1.0f},
                                        {1.0f, 0.0f}
        });
        auto* map = builder.Map("physics_map", false, DEFAULT_ROUTING);
        const auto flags = std::is_same_v<List_t, IW3::snd_alias_list_t> ? Iw3Flags("physics", 0u) : Iw4Flags("physics", 0u);
        return builder.List(name, {builder.Entry(name, sound, curve, map, flags)});
    }
} // namespace sound_test
