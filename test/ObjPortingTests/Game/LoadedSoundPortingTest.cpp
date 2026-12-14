#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/LoadedSoundTransfer.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockMaterialUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <tuple>
#include <vector>

using namespace porting_test;

namespace
{
    std::vector<std::int16_t> Pattern(const unsigned frames, const unsigned channels)
    {
        const std::vector<std::int16_t> edges{0, std::numeric_limits<std::int16_t>::max(), std::numeric_limits<std::int16_t>::min(), -1, 1, 0x1234, -0x1234, 0};
        std::vector<std::int16_t> samples;
        for (auto frame = 0u; frame < frames; frame++)
        {
            for (auto channel = 0u; channel < channels; channel++)
            {
                const auto index = frame * channels + channel;
                if (index < edges.size())
                    samples.emplace_back(edges[index]);
                else
                    samples.emplace_back(static_cast<std::int16_t>(static_cast<std::uint16_t>(frame * 2654435761u + channel * 40503u + 0x8000u * channel)));
            }
        }
        return samples;
    }

    std::vector<char> Bytes(const std::vector<std::int16_t>& samples)
    {
        std::vector<char> bytes(samples.size() * sizeof(std::int16_t));
        std::memcpy(bytes.data(), samples.data(), bytes.size());
        return bytes;
    }

    std::vector<char> PayloadOf(const char* data, const std::uint32_t size)
    {
        REQUIRE(data);
        return {data, data + size};
    }

    IW3::LoadedSound* AddIW3Sound(Zone& zone, const std::string& name, const unsigned channels, const unsigned rate, const std::vector<char>& bytes)
    {
        auto& memory = zone.Memory();
        auto* sound = memory.Alloc<IW3::LoadedSound>();
        sound->name = memory.Dup(name.c_str());
        auto& info = sound->sound.info;
        info.format = 1;
        info.data_ptr = 0x188126a0u;
        info.data_len = static_cast<unsigned>(bytes.size());
        info.rate = rate;
        info.bits = 16;
        info.channels = static_cast<int>(channels);
        info.samples = info.data_len / 2u;
        info.block_size = channels * 2u;
        info.initial_ptr = 0x188126a0u;
        if (!bytes.empty())
        {
            sound->sound.data = memory.Alloc<char>(bytes.size());
            std::memcpy(sound->sound.data, bytes.data(), bytes.size());
        }
        zone.m_pools.AddAsset(IW3::ASSET_TYPE_LOADED_SOUND, name, sound, {}, {}, {});
        return sound;
    }

    IW4::LoadedSound* AddIW4Sound(Zone& zone, const std::string& name, const unsigned channels, const unsigned rate, const std::vector<char>& bytes)
    {
        auto& memory = zone.Memory();
        auto* sound = memory.Alloc<IW4::LoadedSound>();
        sound->name = memory.Dup(name.c_str());
        auto& mss = sound->sound;
        mss.wFormatTag = 1u;
        mss.nChannels = static_cast<std::uint16_t>(channels);
        mss.nSamplesPerSec = rate;
        mss.nBlockAlign = static_cast<std::uint16_t>(channels * 2u);
        mss.nAvgBytesPerSec = rate * mss.nBlockAlign;
        mss.wBitsPerSample = 16u;
        mss.cbSize = 24932u;
        const std::uint32_t dataOffset = 44u;
        std::memcpy(&mss.unknown_18[2], &dataOffset, sizeof(dataOffset));
        mss.data_len = static_cast<unsigned>(bytes.size());
        mss.playLength = mss.data_len / mss.nBlockAlign;
        if (!bytes.empty())
        {
            mss.data = memory.Alloc<char>(bytes.size());
            std::memcpy(mss.data, bytes.data(), bytes.size());
        }
        zone.m_pools.AddAsset(IW4::ASSET_TYPE_LOADED_SOUND, name, sound, {}, {}, {});
        return sound;
    }

    std::uint32_t Iw4DurationMs(const IW4::MssSound& sound)
    {
        return static_cast<std::uint32_t>(static_cast<float>(sound.data_len / sound.nBlockAlign) * 1000.0f / static_cast<float>(sound.nSamplesPerSec));
    }

    void CheckIw4Sound(const IW4::MssSound& sound, const unsigned channels, const unsigned rate, const std::vector<char>& bytes)
    {
        CHECK(sound.wFormatTag == 1u);
        CHECK(sound.nChannels == channels);
        CHECK(sound.nSamplesPerSec == rate);
        CHECK(sound.nBlockAlign == channels * 2u);
        CHECK(sound.nAvgBytesPerSec == rate * channels * 2u);
        CHECK(sound.wBitsPerSample == 16u);
        CHECK(sound.cbSize == 0u);
        for (const auto byte : sound.unknown_18)
            CHECK(byte == 0u);
        CHECK(sound.data_len == bytes.size());
        CHECK(sound.playBegin == 0u);
        CHECK(sound.playLength == 0u);
        CHECK(sound.loopBegin == 0u);
        CHECK(sound.loopLength == 0u);
        CHECK(sound.loopCount == 0u);
        CHECK(PayloadOf(sound.data, sound.data_len) == bytes);
    }

    void CheckIw3Sound(const IW3::MssSound& sound, const unsigned channels, const unsigned rate, const std::vector<char>& bytes)
    {
        const auto& info = sound.info;
        CHECK(info.format == 1);
        CHECK(info.data_ptr == 0u);
        CHECK(info.data_len == bytes.size());
        CHECK(info.rate == rate);
        CHECK(info.bits == 16);
        CHECK(info.channels == static_cast<int>(channels));
        CHECK(info.samples == bytes.size() / 2u);
        CHECK(info.block_size == channels * 2u);
        CHECK(info.initial_ptr == 0u);
        CHECK(PayloadOf(sound.data, info.data_len) == bytes);
    }

    TEST_CASE("IW3 loaded sounds port to IW4 with their samples unchanged", "[porting][iw3][iw4][sound]")
    {
        for (const auto& [channels, rate, frames] : std::vector<std::tuple<unsigned, unsigned, unsigned>>{
                 {1u, 22050u, 1u   },
                 {1u, 44100u, 4410u},
                 {2u, 44100u, 4411u},
                 {1u, 48000u, 4800u},
                 {2u, 11025u, 7u   },
        })
        {
            CAPTURE(channels, rate, frames);
            const auto bytes = Bytes(Pattern(frames, channels));
            auto source = CreateSourceZone(GameId::IW3, "SoundIW3ToIW4Source");
            AddIW3Sound(*source, "test/pattern.wav", channels, rate, bytes);

            Destination destination(GameId::IW4, "SoundIW3ToIW4");
            {
                porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
                const auto ported = porter.Port<IW3::AssetLoadedSound>("test/pattern.wav");
                REQUIRE(ported);
                CHECK((*ported)->m_type == IW4::ASSET_TYPE_LOADED_SOUND);
                const auto* converted = static_cast<const IW4::LoadedSound*>((*ported)->m_ptr);
                CHECK(Iw4DurationMs(converted->sound) == frames * 1000u / rate);
                porter.Complete();
            }
            source.reset();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetLoadedSound>("test/pattern.wav");
            REQUIRE(loaded);
            CHECK(std::string(loaded->Asset()->name) == "test/pattern.wav");
            CheckIw4Sound(loaded->Asset()->sound, channels, rate, bytes);
            CHECK(Iw4DurationMs(loaded->Asset()->sound) == static_cast<std::uint32_t>(static_cast<float>(frames) * 1000.0f / static_cast<float>(rate)));
        }
    }

    TEST_CASE("IW4 loaded sounds port to IW3 with their samples unchanged", "[porting][iw4][iw3][sound]")
    {
        for (const auto& [channels, rate, frames] : std::vector<std::tuple<unsigned, unsigned, unsigned>>{
                 {1u, 22050u, 1u   },
                 {1u, 44100u, 4410u},
                 {2u, 44100u, 4411u},
                 {1u, 32000u, 3200u},
                 {2u, 22050u, 9u   },
        })
        {
            CAPTURE(channels, rate, frames);
            const auto bytes = Bytes(Pattern(frames, channels));
            auto source = CreateSourceZone(GameId::IW4, "SoundIW4ToIW3Source");
            AddIW4Sound(*source, "test/pattern.wav", channels, rate, bytes);

            Destination destination(GameId::IW3, "SoundIW4ToIW3");
            {
                porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
                REQUIRE(porter.Port<IW4::AssetLoadedSound>("test/pattern.wav"));
                porter.Complete();
            }
            source.reset();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetLoadedSound>("test/pattern.wav");
            REQUIRE(loaded);
            CheckIw3Sound(loaded->Asset()->sound, channels, rate, bytes);
        }
    }

    TEST_CASE("A loaded sound survives porting to the other game and back", "[porting][iw3][iw4][sound]")
    {
        const auto bytes = Bytes(Pattern(1001u, 2u));
        auto source = CreateSourceZone(GameId::IW3, "SoundRoundTripSource");
        AddIW3Sound(*source, "test/round.wav", 2u, 44100u, bytes);

        Destination iw4(GameId::IW4, "SoundRoundTripIW4");
        porting::AssetPorter toIw4(porting::SourceScope(*source), iw4.m_context);
        REQUIRE(toIw4.Port<IW3::AssetLoadedSound>("test/round.wav"));
        toIw4.Complete();
        source.reset();

        Destination iw3(GameId::IW3, "SoundRoundTripIW3");
        porting::AssetPorter toIw3(porting::SourceScope(*iw4.m_zone), iw3.m_context);
        REQUIRE(toIw3.Port<IW4::AssetLoadedSound>("test/round.wav"));
        toIw3.Complete();

        const auto loadedZone = WriteAndLoad(iw3);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetLoadedSound>("test/round.wav");
        REQUIRE(loaded);
        CheckIw3Sound(loaded->Asset()->sound, 2u, 44100u, bytes);
    }

    TEST_CASE("Malformed IW3 loaded sounds are refused", "[porting][iw3][iw4][sound]")
    {
        const std::vector<std::tuple<std::function<void(IW3::MssSound&)>, std::string>> cases{
            {[](IW3::MssSound& sound)
             {
                 sound.info.format = 0x11;
             }, "its audio format 0x11 is not PCM"                                                            },
            {[](IW3::MssSound& sound)
             {
                 sound.info.bits = 8;
             }, "its audio has 8 bits per sample, but IW4 plays loaded sounds as 16-bit samples"              },
            {[](IW3::MssSound& sound)
             {
                 sound.info.channels = 0;
             }, "its audio has 0 channels"                                                                    },
            {[](IW3::MssSound& sound)
             {
                 sound.info.channels = 6;
             }, "its audio has 6 channels, while only mono and stereo"                                        },
            {[](IW3::MssSound& sound)
             {
                 sound.info.channels = -1;
             }, "are not a valid description"                                                                 },
            {[](IW3::MssSound& sound)
             {
                 sound.info.rate = 999u;
             }, "its sample rate 999 Hz is outside the 1000 to 200000 Hz XAudio2 accepts"                     },
            {[](IW3::MssSound& sound)
             {
                 sound.info.rate = 200001u;
             }, "its sample rate 200001 Hz is outside"                                                        },
            {[](IW3::MssSound& sound)
             {
                 sound.info.data_len = 0u;
             }, "its audio is empty, which the IW3 linker refuses"                                            },
            {[](IW3::MssSound& sound)
             {
                 sound.data = nullptr;
             }, "its audio has 16 bytes but no data"                                                          },
            {[](IW3::MssSound& sound)
             {
                 sound.info.data_len = 0x80000004u;
                 sound.info.samples = 0x40000002u;
             }, "its audio has 2147483652 bytes, more than the 2147483648 bytes XAudio2 accepts in one buffer"},
            {[](IW3::MssSound& sound)
             {
                 sound.info.data_len = 14u;
                 sound.info.samples = 7u;
             }, "its audio has 14 bytes, which is not a whole number of 4-byte frames"                        },
            {[](IW3::MssSound& sound)
             {
                 sound.info.block_size = 2u;
             }, "its block size 2 is not the 4 bytes of a 2-channel 16-bit frame"                             },
            {[](IW3::MssSound& sound)
             {
                 sound.info.samples = 4u;
             }, "its sample count 4 is not the 8 individual samples its 16 bytes hold"                        },
        };
        for (const auto& [modify, error] : cases)
        {
            CAPTURE(error);
            auto source = CreateSourceZone(GameId::IW3, "SoundRefusedSource");
            modify(AddIW3Sound(*source, "test/bad.wav", 2u, 44100u, Bytes(Pattern(4u, 2u)))->sound);

            Destination destination(GameId::IW4, "SoundRefused");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto ported = porter.Port<IW3::AssetLoadedSound>("test/bad.wav");
            REQUIRE(!ported);
            CAPTURE(ported.error());
            CHECK(ported.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
            CHECK(destination.m_zone->InvalidationReason().contains(error));
            CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetLoadedSound>("test/bad.wav") == nullptr);
        }
    }

    TEST_CASE("Malformed IW4 loaded sounds are refused", "[porting][iw4][iw3][sound]")
    {
        const std::vector<std::tuple<std::function<void(IW4::MssSound&)>, std::string>> cases{
            {[](IW4::MssSound& sound)
             {
                 sound.wFormatTag = 0x55u;
             }, "its audio format 0x55 is not PCM"                                                    },
            {[](IW4::MssSound& sound)
             {
                 sound.wFormatTag = 2u;
             }, "its audio format 0x2 is not PCM"                                                     },
            {[](IW4::MssSound& sound)
             {
                 sound.wBitsPerSample = 24u;
             }, "its audio has 24 bits per sample"                                                    },
            {[](IW4::MssSound& sound)
             {
                 sound.nChannels = 4u;
             }, "its audio has 4 channels"                                                            },
            {[](IW4::MssSound& sound)
             {
                 sound.data_len = 0u;
             }, "its audio is empty"                                                                  },
            {[](IW4::MssSound& sound)
             {
                 sound.data_len = 6u;
             }, "its audio has 6 bytes, which is not a whole number of 4-byte frames"                 },
            {[](IW4::MssSound& sound)
             {
                 sound.data_len = 0xfffffffcu;
             }, "more than the 2147483648 bytes XAudio2 accepts in one buffer"                        },
            {[](IW4::MssSound& sound)
             {
                 sound.nBlockAlign = 2u;
             }, "its block alignment 2 is not the 4 bytes of a 2-channel 16-bit frame"                },
            {[](IW4::MssSound& sound)
             {
                 sound.nBlockAlign = 0u;
             }, "its block alignment 0 is not the 4 bytes"                                            },
            {[](IW4::MssSound& sound)
             {
                 sound.nAvgBytesPerSec = 44100u;
             }, "its average byte rate 44100 is not its sample rate times its block alignment, 176400"},
            {[](IW4::MssSound& sound)
             {
                 sound.nSamplesPerSec = 0u;
                 sound.nAvgBytesPerSec = 0u;
             }, "its sample rate 0 Hz is outside"                                                     },
        };
        for (const auto& [modify, error] : cases)
        {
            CAPTURE(error);
            auto source = CreateSourceZone(GameId::IW4, "SoundRefusedSource");
            modify(AddIW4Sound(*source, "test/bad.wav", 2u, 44100u, Bytes(Pattern(4u, 2u)))->sound);

            Destination destination(GameId::IW3, "SoundRefused");
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto ported = porter.Port<IW4::AssetLoadedSound>("test/bad.wav");
            REQUIRE(!ported);
            CAPTURE(ported.error());
            CHECK(ported.error().contains(error));
            CHECK(!destination.m_zone->IsValid());
            CHECK(destination.m_zone->m_pools.GetAsset<IW3::AssetLoadedSound>("test/bad.wav") == nullptr);
        }
    }

    TEST_CASE("IW4 linker residue and playback fields don't block conversion", "[porting][iw4][iw3][sound]")
    {
        const auto bytes = Bytes(Pattern(44633u, 1u));
        auto source = CreateSourceZone(GameId::IW4, "SoundResidueSource");
        auto* sound = AddIW4Sound(*source, "explosions/fire_pipe_burst_loop.wav", 1u, 44100u, bytes);
        sound->sound.cbSize = 30051u;
        sound->sound.playLength = 44634u;

        Destination destination(GameId::IW3, "SoundResidue");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto ported = porter.Port<IW4::AssetLoadedSound>("explosions/fire_pipe_burst_loop.wav");
        REQUIRE(ported);
        CheckIw3Sound(static_cast<const IW3::LoadedSound*>((*ported)->m_ptr)->sound, 1u, 44100u, bytes);
    }

    TEST_CASE("A loaded sound is converted once and keeps its identity", "[porting][iw3][iw4][sound][identity]")
    {
        const auto bytes = Bytes(Pattern(10u, 1u));
        auto source = CreateSourceZone(GameId::IW3, "SoundIdentitySource");
        AddIW3Sound(*source, "test/once.wav", 1u, 44100u, bytes);

        Destination destination(GameId::IW4, "SoundIdentity");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto first = porter.Port<IW3::AssetLoadedSound>("test/once.wav");
        const auto second = porter.Port<IW3::AssetLoadedSound>("test/once.wav");
        REQUIRE(first);
        REQUIRE(second);
        CHECK(*first == *second);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 1u);
        CHECK(static_cast<const IW4::LoadedSound*>((*first)->m_ptr)->sound.data
              != source->m_pools.GetAsset<IW3::AssetLoadedSound>("test/once.wav")->Asset()->sound.data);

        auto dependency = CreateSourceZone(GameId::IW3, "SoundIdentityDependency");
        AddIW3Sound(*dependency, "test/once.wav", 1u, 22050u, bytes);
        Destination collision(GameId::IW4, "SoundCollision");
        porting::AssetPorter collisionPorter(porting::SourceScope(*source, {dependency.get()}), collision.m_context);
        REQUIRE(collisionPorter.Port<IW3::AssetLoadedSound>("test/once.wav"));
        const auto clash = collisionPorter.Port(*dependency->m_pools.GetAsset<IW3::AssetLoadedSound>("test/once.wav"));
        REQUIRE(!clash);
        CHECK(clash.error().contains("is already the port of"));
        CHECK(!collision.m_zone->IsValid());
    }

    struct StockSound
    {
        std::string m_iw3_zone;
        std::string m_iw4_zone;
        std::string m_name;
    };

    const std::vector<StockSound> STOCK_SOUNDS{
        {"common",      "common",    "weapons/mp5/weap_mp5_silencer_slst_2d.wav" },
        {"common",      "common",    "weapons/grenade/grenade_bounce_wood07.wav" },
        {"common",      "common",    "physics/default_bump_temp.wav"             },
        {"common",      "common",    "weapons/rpg7/weap_rpg7loop_sl_1.wav"       },
        {"mp_carentan", "mp_afghan", "user_interface/ui_computer_text_blip1x.wav"},
        {"cargoship",   "common",    "level/mtl_pipe_snape04.wav"                },
    };

    TEST_CASE("Stock IW3 loaded sounds port to IW4 as the stock IW4 sounds", "[porting][iw3][iw4][sound][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& stock : STOCK_SOUNDS)
        {
            CAPTURE(stock.m_name);
            auto source = stock_material_test::LoadZone("OAT_IW3_PATH", stock.m_iw3_zone);
            const auto stockZone = stock_material_test::LoadZone("OAT_IW4_PATH", stock.m_iw4_zone);
            const auto* sourceSound = source->m_pools.GetAsset<IW3::AssetLoadedSound>(stock.m_name);
            const auto* stockSound = stockZone->m_pools.GetAsset<IW4::AssetLoadedSound>(stock.m_name);
            REQUIRE(sourceSound);
            REQUIRE(stockSound);
            const auto& expected = stockSound->Asset()->sound;
            const auto bytes = PayloadOf(sourceSound->Asset()->sound.data, sourceSound->Asset()->sound.info.data_len);

            Destination destination(GameId::IW4, "StockSoundIW3ToIW4");
            {
                porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
                REQUIRE(porter.Port<IW3::AssetLoadedSound>(stock.m_name));
                porter.Complete();
            }
            source.reset();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetLoadedSound>(stock.m_name);
            REQUIRE(loaded);
            const auto& sound = loaded->Asset()->sound;
            CheckIw4Sound(sound, expected.nChannels, expected.nSamplesPerSec, bytes);
            CHECK(sound.nBlockAlign == expected.nBlockAlign);
            CHECK(sound.nAvgBytesPerSec == expected.nAvgBytesPerSec);
            CHECK(sound.data_len == expected.data_len);
            CHECK(PayloadOf(sound.data, sound.data_len) == PayloadOf(expected.data, expected.data_len));
            CHECK(Iw4DurationMs(sound) == Iw4DurationMs(expected));
        }
    }

    TEST_CASE("Stock IW4 loaded sounds port to IW3 as the stock IW3 sounds", "[porting][iw4][iw3][sound][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        for (const auto& stock : STOCK_SOUNDS)
        {
            CAPTURE(stock.m_name);
            auto source = stock_material_test::LoadZone("OAT_IW4_PATH", stock.m_iw4_zone);
            const auto stockZone = stock_material_test::LoadZone("OAT_IW3_PATH", stock.m_iw3_zone);
            const auto* sourceSound = source->m_pools.GetAsset<IW4::AssetLoadedSound>(stock.m_name);
            const auto* stockSound = stockZone->m_pools.GetAsset<IW3::AssetLoadedSound>(stock.m_name);
            REQUIRE(sourceSound);
            REQUIRE(stockSound);
            const auto& expected = stockSound->Asset()->sound.info;
            const auto bytes = PayloadOf(sourceSound->Asset()->sound.data, sourceSound->Asset()->sound.data_len);

            Destination destination(GameId::IW3, "StockSoundIW4ToIW3");
            {
                porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
                REQUIRE(porter.Port<IW4::AssetLoadedSound>(stock.m_name));
                porter.Complete();
            }
            source.reset();

            const auto loadedZone = WriteAndLoad(destination);
            const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetLoadedSound>(stock.m_name);
            REQUIRE(loaded);
            const auto& sound = loaded->Asset()->sound;
            CheckIw3Sound(sound, static_cast<unsigned>(expected.channels), expected.rate, bytes);
            CHECK(sound.info.format == expected.format);
            CHECK(sound.info.bits == expected.bits);
            CHECK(sound.info.samples == expected.samples);
            CHECK(sound.info.block_size == expected.block_size);
            CHECK(PayloadOf(sound.data, sound.info.data_len) == PayloadOf(stockSound->Asset()->sound.data, expected.data_len));
        }
    }
} // namespace
