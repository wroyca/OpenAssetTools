#include "FxEffectDefDumperIW3.h"

#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Utils/Logging/Log.h"

#include <format>
#include <iomanip>
#include <nlohmann/json.hpp>

using namespace nlohmann;
using namespace IW3;

namespace
{
    std::string AssetName(const char* name)
    {
        if (!name)
            return "";

        return name[0] == ',' ? name + 1 : name;
    }

    json NameOrNull(const char* name)
    {
        if (!name)
            return nullptr;

        return AssetName(name);
    }

    json Range(const FxFloatRange& range)
    {
        return json{
            {"base",      range.base     },
            {"amplitude", range.amplitude},
        };
    }

    json Range(const FxIntRange& range)
    {
        return json{
            {"base",      range.base     },
            {"amplitude", range.amplitude},
        };
    }

    template<size_t N> json Ranges(const FxFloatRange (&ranges)[N])
    {
        auto result = json::array();
        for (const auto& range : ranges)
            result.push_back(Range(range));

        return result;
    }

    template<typename T, size_t N> json Array(const T (&values)[N])
    {
        auto result = json::array();
        for (const auto& value : values)
            result.push_back(value);

        return result;
    }

    json Vec3Range(const FxElemVec3Range& range)
    {
        return json{
            {"base",      Array(range.base)     },
            {"amplitude", Array(range.amplitude)},
        };
    }

    json VelStateInFrame(const FxElemVelStateInFrame& state)
    {
        return json{
            {"velocity",   Vec3Range(state.velocity)  },
            {"totalDelta", Vec3Range(state.totalDelta)},
        };
    }

    json VisualState(const FxElemVisualState& state)
    {
        const auto* color = reinterpret_cast<const unsigned char*>(state.color);

        return json{
            {"color",         json::array({color[2], color[1], color[0], color[3]})},
            {"rotationDelta", state.rotationDelta                                  },
            {"rotationTotal", state.rotationTotal                                  },
            {"size",          Array(state.size)                                    },
            {"scale",         state.scale                                          },
        };
    }

    json Flags(const uint32_t flags)
    {
        auto names = json::array();
        auto known = fx_constants::ELEM_SPAWN_OFFSET_MASK | fx_constants::ELEM_RUN_RELATIVE_MASK;
        for (const auto& flag : fx_constants::ELEM_FLAGS)
        {
            known |= flag.mask;
            if (flags & flag.mask)
                names.push_back(flag.name);
        }

        if (flags & ~known)
            con::warn("Effect element has unknown flags 0x{:x}", flags & ~known);

        return names;
    }

    json Atlas(const FxElemAtlas& atlas)
    {
        const auto behavior = static_cast<unsigned char>(atlas.behavior);
        const auto start = behavior & fx_constants::ATLAS_START_MASK;

        return json{
            {"start",          start < std::extent_v<decltype(fx_constants::ATLAS_START_NAMES)> ? json(fx_constants::ATLAS_START_NAMES[start]) : json(start)},
            {"playOverLife",   (behavior & fx_constants::ATLAS_PLAY_OVER_LIFE) != 0                                                                         },
            {"loopOnlyNTimes", (behavior & fx_constants::ATLAS_LOOP_ONLY_N_TIMES) != 0                                                                      },
            {"index",          static_cast<unsigned char>(atlas.index)                                                                                      },
            {"fps",            static_cast<unsigned char>(atlas.fps)                                                                                        },
            {"loopCount",      static_cast<unsigned char>(atlas.loopCount)                                                                                  },
            {"colIndexBits",   static_cast<unsigned char>(atlas.colIndexBits)                                                                               },
            {"rowIndexBits",   static_cast<unsigned char>(atlas.rowIndexBits)                                                                               },
            {"entryCount",     atlas.entryCount                                                                                                             },
        };
    }

    json Visual(const FxElemVisuals& visual, const unsigned char elemType)
    {
        switch (elemType)
        {
        case FX_ELEM_TYPE_SPRITE_BILLBOARD:
        case FX_ELEM_TYPE_SPRITE_ORIENTED:
        case FX_ELEM_TYPE_TAIL:
        case FX_ELEM_TYPE_TRAIL:
        case FX_ELEM_TYPE_CLOUD:
            return visual.material ? json(AssetName(visual.material->info.name)) : json(nullptr);
        case FX_ELEM_TYPE_MODEL:
            return visual.model ? json(AssetName(visual.model->name)) : json(nullptr);
        case FX_ELEM_TYPE_RUNNER:
            return NameOrNull(visual.effectDef.name);
        case FX_ELEM_TYPE_SOUND:
            return NameOrNull(visual.soundName);
        default:
            return nullptr;
        }
    }

    json Visuals(const FxElemDef& elem)
    {
        auto visuals = json::array();
        const auto count = static_cast<unsigned char>(elem.visualCount);
        const auto elemType = static_cast<unsigned char>(elem.elemType);

        if (elemType == FX_ELEM_TYPE_DECAL)
        {
            for (auto i = 0u; i < count; i++)
            {
                const auto& mark = elem.visuals.markArray[i];
                visuals.push_back(json::array({
                    mark.materials[0] ? json(AssetName(mark.materials[0]->info.name)) : json(nullptr),
                    mark.materials[1] ? json(AssetName(mark.materials[1]->info.name)) : json(nullptr),
                }));
            }
        }
        else if (count > 1)
        {
            for (auto i = 0u; i < count; i++)
                visuals.push_back(Visual(elem.visuals.array[i], elemType));
        }
        else if (count == 1)
            visuals.push_back(Visual(elem.visuals.instance, elemType));

        return visuals;
    }

    json Trail(const FxTrailDef& trail)
    {
        auto vertices = json::array();
        for (auto i = 0; i < trail.vertCount; i++)
        {
            const auto& vertex = trail.verts[i];
            vertices.push_back(json{
                {"pos",      Array(vertex.pos)   },
                {"normal",   Array(vertex.normal)},
                {"texCoord", vertex.texCoord     },
            });
        }

        auto indices = json::array();
        for (auto i = 0; i < trail.indCount; i++)
            indices.push_back(trail.inds[i]);

        return json{
            {"scrollTimeMsec", trail.scrollTimeMsec},
            {"repeatDist",     trail.repeatDist    },
            {"splitDist",      trail.splitDist     },
            {"vertices",       vertices            },
            {"indices",        indices             },
        };
    }

    json Elem(const FxElemDef& elem, const bool looping)
    {
        const auto elemType = static_cast<unsigned char>(elem.elemType);
        const auto flags = static_cast<uint32_t>(elem.flags);
        const auto spawnOffset = (flags & fx_constants::ELEM_SPAWN_OFFSET_MASK) >> fx_constants::ELEM_SPAWN_OFFSET_SHIFT;
        const auto runRelative = (flags & fx_constants::ELEM_RUN_RELATIVE_MASK) >> fx_constants::ELEM_RUN_RELATIVE_SHIFT;

        json result{
            {"type",          elemType < FX_ELEM_TYPE_COUNT ? json(fx_constants::ELEM_TYPE_NAMES[elemType]) : json(elemType) },
            {"flags",         Flags(flags)                                                                                   },
            {"spawnOffset",   spawnOffset < 3u ? json(fx_constants::ELEM_SPAWN_OFFSET_NAMES[spawnOffset]) : json(spawnOffset)},
            {"runRelativeTo", fx_constants::ELEM_RUN_RELATIVE_NAMES[runRelative]                                             },
        };

        if (looping)
            result["spawnLooping"] = json{
                {"intervalMsec", elem.spawn.looping.intervalMsec},
                {"count",        elem.spawn.looping.count       },
            };
        else
            result["spawnOneShot"] = Range(elem.spawn.oneShot.count);

        result["spawnRange"] = Range(elem.spawnRange);
        result["fadeInRange"] = Range(elem.fadeInRange);
        result["fadeOutRange"] = Range(elem.fadeOutRange);
        result["spawnFrustumCullRadius"] = elem.spawnFrustumCullRadius;
        result["spawnDelayMsec"] = Range(elem.spawnDelayMsec);
        result["lifeSpanMsec"] = Range(elem.lifeSpanMsec);
        result["spawnOrigin"] = Ranges(elem.spawnOrigin);
        result["spawnOffsetRadius"] = Range(elem.spawnOffsetRadius);
        result["spawnOffsetHeight"] = Range(elem.spawnOffsetHeight);
        result["spawnAngles"] = Ranges(elem.spawnAngles);
        result["angularVelocity"] = Ranges(elem.angularVelocity);
        result["initialRotation"] = Range(elem.initialRotation);
        result["gravity"] = Range(elem.gravity);
        result["reflectionFactor"] = Range(elem.reflectionFactor);
        result["atlas"] = Atlas(elem.atlas);

        auto velSamples = json::array();
        if (elem.velSamples)
        {
            for (auto i = 0; i <= static_cast<unsigned char>(elem.velIntervalCount); i++)
            {
                velSamples.push_back(json{
                    {"local", VelStateInFrame(elem.velSamples[i].local)},
                    {"world", VelStateInFrame(elem.velSamples[i].world)},
                });
            }
        }
        result["velSamples"] = velSamples;

        auto visSamples = json::array();
        if (elem.visSamples)
        {
            for (auto i = 0; i <= static_cast<unsigned char>(elem.visStateIntervalCount); i++)
            {
                visSamples.push_back(json{
                    {"base",      VisualState(elem.visSamples[i].base)     },
                    {"amplitude", VisualState(elem.visSamples[i].amplitude)},
                });
            }
        }
        result["visSamples"] = visSamples;

        result["visuals"] = Visuals(elem);
        result["collMins"] = Array(elem.collMins);
        result["collMaxs"] = Array(elem.collMaxs);
        result["effectOnImpact"] = NameOrNull(elem.effectOnImpact.name);
        result["effectOnDeath"] = NameOrNull(elem.effectOnDeath.name);
        result["effectEmitted"] = NameOrNull(elem.effectEmitted.name);
        result["emitDist"] = Range(elem.emitDist);
        result["emitDistVariance"] = Range(elem.emitDistVariance);
        result["trail"] = elem.trailDef ? Trail(*elem.trailDef) : json(nullptr);
        result["sortOrder"] = static_cast<unsigned char>(elem.sortOrder);
        result["lightingFrac"] = static_cast<unsigned char>(elem.lightingFrac);
        result["useItemClip"] = static_cast<unsigned char>(elem.useItemClip);

        return result;
    }

    json Elems(const FxElemDef* elems, const int count, const bool looping)
    {
        auto result = json::array();
        for (auto i = 0; i < count; i++)
            result.push_back(Elem(elems[i], looping));

        return result;
    }
} // namespace

namespace fx
{
    void EffectDefDumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetFx::Type>& asset)
    {
        const auto& effect = *asset.Asset();
        const auto assetFile = context.OpenAssetFile(std::format("fx/{}.json", AssetName(asset.m_name.c_str())));
        if (!assetFile)
            return;

        const auto* elems = effect.elemDefs;
        json root{
            {"_type", "fx"},
            {"_version", 1},
            {"_game", "iw3"},
            {"looping", Elems(elems, effect.elemDefCountLooping, true)},
            {"oneShot", Elems(elems + effect.elemDefCountLooping, effect.elemDefCountOneShot, false)},
            {"emission", Elems(elems + effect.elemDefCountLooping + effect.elemDefCountOneShot, effect.elemDefCountEmission, false)},
        };

        if (fx_constants::EffectFlags(effect) != effect.flags)
            root["flags"] = effect.flags;
        if (fx_constants::EffectLoopingLife(effect) != effect.msecLoopingLife)
            root["msecLoopingLife"] = effect.msecLoopingLife;
        if (fx_constants::EffectTotalSize(effect) != effect.totalSize)
            root["totalSize"] = effect.totalSize;

        *assetFile << std::setw(4) << root << "\n";
    }
} // namespace fx
