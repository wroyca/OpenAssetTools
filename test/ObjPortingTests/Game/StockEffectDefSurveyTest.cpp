#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace fs = std::filesystem;
using namespace stock_test;

namespace
{
    class JsonWriter
    {
    public:
        std::string Take()
        {
            return m_out.str();
        }

        void Key(const char* key)
        {
            Separate();
            m_out << '"' << key << "\":";
            m_first = true;
            m_pending_value = true;
        }

        void Open(const char bracket)
        {
            Separate();
            m_out << bracket;
            m_first = true;
        }

        void Close(const char bracket)
        {
            m_out << bracket;
            m_first = false;
        }

        template<typename T> void Value(const T value)
        {
            Separate();
            if constexpr (std::is_floating_point_v<T>)
                m_out << std::format("{}", value);
            else
                m_out << static_cast<long long>(value);
        }

        void String(const char* value)
        {
            Separate();
            if (!value)
            {
                m_out << "null";
                return;
            }
            m_out << '"';
            for (const auto* c = value; *c; c++)
            {
                if (*c == '"' || *c == '\\')
                    m_out << '\\';
                m_out << *c;
            }
            m_out << '"';
        }

    private:
        void Separate()
        {
            if (m_pending_value)
            {
                m_pending_value = false;
                m_first = false;
                return;
            }
            if (!m_first)
                m_out << ',';
            m_first = false;
        }

        std::ostringstream m_out;
        bool m_first = true;
        bool m_pending_value = false;
    };

    template<typename Range_t> void WriteRange(JsonWriter& json, const char* key, const Range_t& range)
    {
        json.Key(key);
        json.Open('[');
        json.Value(range.base);
        json.Value(range.amplitude);
        json.Close(']');
    }

    template<typename Range_t, size_t Count> void WriteRanges(JsonWriter& json, const char* key, const Range_t (&ranges)[Count])
    {
        json.Key(key);
        json.Open('[');
        for (const auto& range : ranges)
        {
            json.Open('[');
            json.Value(range.base);
            json.Value(range.amplitude);
            json.Close(']');
        }
        json.Close(']');
    }

    template<typename T, size_t Count> void WriteArray(JsonWriter& json, const char* key, const T (&values)[Count])
    {
        json.Key(key);
        json.Open('[');
        for (const auto value : values)
            json.Value(value);
        json.Close(']');
    }

    template<typename Vec3Range_t> void WriteVec3Range(JsonWriter& json, const char* key, const Vec3Range_t& range)
    {
        json.Key(key);
        json.Open('{');
        WriteArray(json, "base", range.base);
        WriteArray(json, "amplitude", range.amplitude);
        json.Close('}');
    }

    template<typename VisualState_t> void WriteVisualState(JsonWriter& json, const char* key, const VisualState_t& state)
    {
        json.Key(key);
        json.Open('{');
        json.Key("color");
        json.Open('[');
        for (const auto value : state.color)
            json.Value(static_cast<unsigned char>(value));
        json.Close(']');
        json.Key("rotationDelta");
        json.Value(state.rotationDelta);
        json.Key("rotationTotal");
        json.Value(state.rotationTotal);
        WriteArray(json, "size", state.size);
        json.Key("scale");
        json.Value(state.scale);
        json.Close('}');
    }

    template<typename Material_t> const char* MaterialName(const Material_t* material)
    {
        return material ? material->info.name : nullptr;
    }

    template<typename Trail_t> void WriteTrail(JsonWriter& json, const Trail_t& trail)
    {
        json.Open('{');
        json.Key("scrollTimeMsec");
        json.Value(trail.scrollTimeMsec);
        json.Key("repeatDist");
        json.Value(trail.repeatDist);
        if constexpr (requires { trail.splitDist; })
        {
            json.Key("splitDist");
            json.Value(trail.splitDist);
        }
        else
        {
            json.Key("invSplitDist");
            json.Value(trail.invSplitDist);
            json.Key("invSplitArcDist");
            json.Value(trail.invSplitArcDist);
            json.Key("invSplitTime");
            json.Value(trail.invSplitTime);
        }
        json.Key("verts");
        json.Open('[');
        for (auto i = 0; i < trail.vertCount; i++)
        {
            json.Open('[');
            json.Value(trail.verts[i].pos[0]);
            json.Value(trail.verts[i].pos[1]);
            json.Value(trail.verts[i].normal[0]);
            json.Value(trail.verts[i].normal[1]);
            json.Value(trail.verts[i].texCoord);
            json.Close(']');
        }
        json.Close(']');
        json.Key("inds");
        json.Open('[');
        for (auto i = 0; i < trail.indCount; i++)
            json.Value(trail.inds[i]);
        json.Close(']');
        json.Close('}');
    }

    template<typename Game_t> std::string WriteEffect(const typename Game_t::FxEffectDef& effect)
    {
        JsonWriter json;
        json.Open('{');
        json.Key("flags");
        json.Value(effect.flags);
        json.Key("totalSize");
        json.Value(effect.totalSize);
        json.Key("msecLoopingLife");
        json.Value(effect.msecLoopingLife);
        json.Key("looping");
        json.Value(effect.elemDefCountLooping);
        json.Key("oneShot");
        json.Value(effect.elemDefCountOneShot);
        json.Key("emission");
        json.Value(effect.elemDefCountEmission);
        json.Key("elems");
        json.Open('[');
        const auto count = effect.elemDefCountLooping + effect.elemDefCountOneShot + effect.elemDefCountEmission;
        for (auto e = 0; e < count; e++)
        {
            const auto& elem = effect.elemDefs[e];
            const auto type = static_cast<int>(elem.elemType);
            json.Open('{');
            json.Key("flags");
            json.Value(static_cast<unsigned>(elem.flags));
            json.Key("spawn");
            json.Open('[');
            json.Value(elem.spawn.looping.intervalMsec);
            json.Value(elem.spawn.looping.count);
            json.Close(']');
            WriteRange(json, "spawnRange", elem.spawnRange);
            WriteRange(json, "fadeInRange", elem.fadeInRange);
            WriteRange(json, "fadeOutRange", elem.fadeOutRange);
            json.Key("spawnFrustumCullRadius");
            json.Value(elem.spawnFrustumCullRadius);
            WriteRange(json, "spawnDelayMsec", elem.spawnDelayMsec);
            WriteRange(json, "lifeSpanMsec", elem.lifeSpanMsec);
            WriteRanges(json, "spawnOrigin", elem.spawnOrigin);
            WriteRange(json, "spawnOffsetRadius", elem.spawnOffsetRadius);
            WriteRange(json, "spawnOffsetHeight", elem.spawnOffsetHeight);
            WriteRanges(json, "spawnAngles", elem.spawnAngles);
            WriteRanges(json, "angularVelocity", elem.angularVelocity);
            WriteRange(json, "initialRotation", elem.initialRotation);
            WriteRange(json, "gravity", elem.gravity);
            WriteRange(json, "reflectionFactor", elem.reflectionFactor);
            json.Key("atlas");
            json.Open('[');
            json.Value(elem.atlas.behavior);
            json.Value(elem.atlas.index);
            json.Value(elem.atlas.fps);
            json.Value(elem.atlas.loopCount);
            json.Value(elem.atlas.colIndexBits);
            json.Value(elem.atlas.rowIndexBits);
            json.Value(elem.atlas.entryCount);
            json.Close(']');
            json.Key("type");
            json.Value(type);
            json.Key("visualCount");
            json.Value(elem.visualCount);
            json.Key("velIntervalCount");
            json.Value(elem.velIntervalCount);
            json.Key("visStateIntervalCount");
            json.Value(elem.visStateIntervalCount);

            json.Key("velSamples");
            json.Open('[');
            if (elem.velSamples)
            {
                for (auto i = 0; i <= elem.velIntervalCount; i++)
                {
                    json.Open('{');
                    WriteVec3Range(json, "localVelocity", elem.velSamples[i].local.velocity);
                    WriteVec3Range(json, "localTotalDelta", elem.velSamples[i].local.totalDelta);
                    WriteVec3Range(json, "worldVelocity", elem.velSamples[i].world.velocity);
                    WriteVec3Range(json, "worldTotalDelta", elem.velSamples[i].world.totalDelta);
                    json.Close('}');
                }
            }
            json.Close(']');

            json.Key("visSamples");
            json.Open('[');
            if (elem.visSamples)
            {
                for (auto i = 0; i <= elem.visStateIntervalCount; i++)
                {
                    json.Open('{');
                    WriteVisualState(json, "base", elem.visSamples[i].base);
                    WriteVisualState(json, "amplitude", elem.visSamples[i].amplitude);
                    json.Close('}');
                }
            }
            json.Close(']');

            json.Key("visuals");
            json.Open('[');
            for (auto v = 0; v < elem.visualCount; v++)
            {
                if (type == Game_t::FX_ELEM_TYPE_DECAL)
                {
                    json.Open('[');
                    json.String(MaterialName(elem.visuals.markArray[v].materials[0]));
                    json.String(MaterialName(elem.visuals.markArray[v].materials[1]));
                    json.Close(']');
                    continue;
                }
                const auto& visual = elem.visualCount > 1 ? elem.visuals.array[v] : elem.visuals.instance;
                if (type == Game_t::FX_ELEM_TYPE_MODEL)
                    json.String(visual.model ? visual.model->name : nullptr);
                else if (type == Game_t::FX_ELEM_TYPE_RUNNER)
                    json.String(visual.effectDef.name);
                else if (type == Game_t::FX_ELEM_TYPE_SOUND)
                    json.String(visual.soundName);
                else if (type == Game_t::FX_ELEM_TYPE_OMNI_LIGHT || type == Game_t::FX_ELEM_TYPE_SPOT_LIGHT)
                    json.String(visual.anonymous ? "<light>" : nullptr);
                else
                    json.String(MaterialName(visual.material));
            }
            json.Close(']');

            if constexpr (requires { elem.collBounds; })
            {
                WriteArray(json, "collMidPoint", elem.collBounds.midPoint.v);
                WriteArray(json, "collHalfSize", elem.collBounds.halfSize.v);
            }
            else
            {
                WriteArray(json, "collMins", elem.collMins);
                WriteArray(json, "collMaxs", elem.collMaxs);
            }
            json.Key("effectOnImpact");
            json.String(elem.effectOnImpact.name);
            json.Key("effectOnDeath");
            json.String(elem.effectOnDeath.name);
            json.Key("effectEmitted");
            json.String(elem.effectEmitted.name);
            WriteRange(json, "emitDist", elem.emitDist);
            WriteRange(json, "emitDistVariance", elem.emitDistVariance);

            json.Key("trail");
            if constexpr (requires { elem.trailDef; })
            {
                if (elem.trailDef)
                    WriteTrail(json, *elem.trailDef);
                else
                    json.String(nullptr);
            }
            else
            {
                if (type == Game_t::FX_ELEM_TYPE_TRAIL && elem.extended.trailDef)
                    WriteTrail(json, *elem.extended.trailDef);
                else
                    json.String(nullptr);
                json.Key("sparkFountain");
                if (type == Game_t::FX_ELEM_TYPE_SPARK_FOUNTAIN && elem.extended.sparkFountainDef)
                {
                    const auto& spark = *elem.extended.sparkFountainDef;
                    json.Open('[');
                    for (const auto value : {spark.gravity,
                                             spark.bounceFrac,
                                             spark.bounceRand,
                                             spark.sparkSpacing,
                                             spark.sparkLength,
                                             static_cast<float>(spark.sparkCount),
                                             spark.loopTime,
                                             spark.velMin,
                                             spark.velMax,
                                             spark.velConeFrac,
                                             spark.restSpeed,
                                             spark.boostTime,
                                             spark.boostFactor})
                        json.Value(value);
                    json.Close(']');
                }
                else
                    json.Value(elem.extended.unknownDef ? 1 : 0);
            }
            json.Key("sortOrder");
            json.Value(elem.sortOrder);
            json.Key("lightingFrac");
            json.Value(static_cast<unsigned char>(elem.lightingFrac));
            json.Key("useItemClip");
            json.Value(elem.useItemClip);
            if constexpr (requires { elem.fadeInfo; })
            {
                json.Key("fadeInfo");
                json.Value(elem.fadeInfo);
            }
            json.Close('}');
        }
        json.Close(']');
        json.Close('}');
        return json.Take();
    }

    struct IW3Game
    {
        using AssetFx = IW3::AssetFx;
        using FxEffectDef = IW3::FxEffectDef;
        static constexpr int FX_ELEM_TYPE_DECAL = IW3::FX_ELEM_TYPE_DECAL;
        static constexpr int FX_ELEM_TYPE_MODEL = IW3::FX_ELEM_TYPE_MODEL;
        static constexpr int FX_ELEM_TYPE_RUNNER = IW3::FX_ELEM_TYPE_RUNNER;
        static constexpr int FX_ELEM_TYPE_SOUND = IW3::FX_ELEM_TYPE_SOUND;
        static constexpr int FX_ELEM_TYPE_OMNI_LIGHT = IW3::FX_ELEM_TYPE_OMNI_LIGHT;
        static constexpr int FX_ELEM_TYPE_SPOT_LIGHT = IW3::FX_ELEM_TYPE_SPOT_LIGHT;
        static constexpr int FX_ELEM_TYPE_TRAIL = IW3::FX_ELEM_TYPE_TRAIL;
    };

    struct IW4Game
    {
        using AssetFx = IW4::AssetFx;
        using FxEffectDef = IW4::FxEffectDef;
        static constexpr int FX_ELEM_TYPE_DECAL = IW4::FX_ELEM_TYPE_DECAL;
        static constexpr int FX_ELEM_TYPE_MODEL = IW4::FX_ELEM_TYPE_MODEL;
        static constexpr int FX_ELEM_TYPE_RUNNER = IW4::FX_ELEM_TYPE_RUNNER;
        static constexpr int FX_ELEM_TYPE_SOUND = IW4::FX_ELEM_TYPE_SOUND;
        static constexpr int FX_ELEM_TYPE_OMNI_LIGHT = IW4::FX_ELEM_TYPE_OMNI_LIGHT;
        static constexpr int FX_ELEM_TYPE_SPOT_LIGHT = IW4::FX_ELEM_TYPE_SPOT_LIGHT;
        static constexpr int FX_ELEM_TYPE_TRAIL = IW4::FX_ELEM_TYPE_TRAIL;
        static constexpr int FX_ELEM_TYPE_SPARK_FOUNTAIN = IW4::FX_ELEM_TYPE_SPARK_FOUNTAIN;
    };

    template<typename Game_t> void DumpEffects(const char* game, const char* variable, std::vector<std::string> zones, const std::vector<std::string>& extra)
    {
        const auto* root = std::getenv(variable);
        if (!root)
            SKIP(std::format("{} must be set", variable));
        const fs::path zoneDirectory = fs::path(root) / "zone" / "english";
        for (const auto& name : extra)
        {
            if (std::ranges::find(zones, name) == zones.end() && fs::exists(zoneDirectory / (name + ".ff")))
                zones.emplace_back(name);
        }

        auto shardIndex = 0u;
        auto shardCount = 1u;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            shardIndex = static_cast<unsigned>(std::stoul(text.substr(0, text.find('/'))));
            shardCount = static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)));
        }

        for (auto zoneIndex = 0u; zoneIndex < zones.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto zone = LoadStockZone(zoneDirectory, zones[zoneIndex]);
            for (const auto* asset : zone->m_pools.template PoolAssets<typename Game_t::AssetFx>())
            {
                if (asset->IsReference())
                    continue;
                std::cout << std::format("FXDEF\t{}\t{}\t{}\t{}\n", game, zones[zoneIndex], asset->m_name, WriteEffect<Game_t>(*asset->Asset()));
            }
        }
    }

    TEST_CASE("Stock IW3 effect definitions", "[.stock][porting][iw3][fx][survey]")
    {
        DumpEffects<IW3Game>("iw3", "OAT_IW3_PATH", IW3_ZONES, {"common", "mp_citystreets", "localized_common_mp"});
    }

    TEST_CASE("Stock IW4 effect definitions", "[.stock][porting][iw4][fx][survey]")
    {
        DumpEffects<IW4Game>("iw4", "OAT_IW4_PATH", IW4_ZONES, {"common", "localized_common_mp", "mp_overgrown", "mp_showdown"});
    }
} // namespace
