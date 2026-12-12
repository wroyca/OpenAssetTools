#include "LoaderFxEffectDefIW3.h"

#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Utils/Logging/Log.h"

#include <cstring>
#include <format>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace nlohmann;
using namespace IW3;

namespace
{
    class EffectError : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    template<typename T> T Get(const json& value, const char* key)
    {
        return value.at(key).get<T>();
    }

    unsigned char Byte(const json& value, const char* key)
    {
        const auto result = Get<unsigned>(value, key);
        if (result > 0xFFu)
            throw EffectError(std::format("{} {} is out of range", key, result));

        return static_cast<unsigned char>(result);
    }

    void ReadRange(const json& value, FxFloatRange& range)
    {
        range.base = Get<float>(value, "base");
        range.amplitude = Get<float>(value, "amplitude");
    }

    void ReadRange(const json& value, FxIntRange& range)
    {
        range.base = Get<int>(value, "base");
        range.amplitude = Get<int>(value, "amplitude");
    }

    template<size_t N> void ReadRanges(const json& value, FxFloatRange (&ranges)[N])
    {
        if (value.size() != N)
            throw EffectError(std::format("expected {} ranges", N));

        for (auto i = 0uz; i < N; i++)
            ReadRange(value[i], ranges[i]);
    }

    template<typename T, size_t N> void ReadArray(const json& value, T (&values)[N])
    {
        if (value.size() != N)
            throw EffectError(std::format("expected {} values", N));

        for (auto i = 0uz; i < N; i++)
            values[i] = value[i].get<T>();
    }

    template<size_t N> unsigned FindName(const char* (&names)[N], const std::string& name, const char* what)
    {
        for (auto i = 0u; i < N; i++)
        {
            if (name == names[i])
                return i;
        }

        throw EffectError(std::format("unknown {} \"{}\"", what, name));
    }

    void ReadVec3Range(const json& value, FxElemVec3Range& range)
    {
        ReadArray(value.at("base"), range.base);
        ReadArray(value.at("amplitude"), range.amplitude);
    }

    void ReadVelStateInFrame(const json& value, FxElemVelStateInFrame& state)
    {
        ReadVec3Range(value.at("velocity"), state.velocity);
        ReadVec3Range(value.at("totalDelta"), state.totalDelta);
    }

    void ReadVisualState(const json& value, FxElemVisualState& state)
    {
        const auto& color = value.at("color");
        if (color.size() != 4)
            throw EffectError("expected 4 color components");

        auto* bytes = reinterpret_cast<unsigned char*>(state.color);
        bytes[2] = color[0].get<unsigned char>();
        bytes[1] = color[1].get<unsigned char>();
        bytes[0] = color[2].get<unsigned char>();
        bytes[3] = color[3].get<unsigned char>();

        state.rotationDelta = Get<float>(value, "rotationDelta");
        state.rotationTotal = Get<float>(value, "rotationTotal");
        ReadArray(value.at("size"), state.size);
        state.scale = Get<float>(value, "scale");
    }

    class EffectReader
    {
    public:
        EffectReader(MemoryManager& memory, AssetCreationContext& context, AssetRegistration<AssetFx>& registration)
            : m_memory(memory),
              m_context(context),
              m_registration(registration)
        {
        }

        void Read(const json& root, FxEffectDef& effect)
        {
            const auto& looping = root.at("looping");
            const auto& oneShot = root.at("oneShot");
            const auto& emission = root.at("emission");

            effect.elemDefCountLooping = static_cast<int>(looping.size());
            effect.elemDefCountOneShot = static_cast<int>(oneShot.size());
            effect.elemDefCountEmission = static_cast<int>(emission.size());

            const auto count = looping.size() + oneShot.size() + emission.size();
            effect.elemDefs = count ? m_memory.Alloc<FxElemDef>(count) : nullptr;

            auto* elem = effect.elemDefs;
            for (const auto& value : looping)
                ReadElem(value, *elem++, true);
            for (const auto& value : oneShot)
                ReadElem(value, *elem++, false);
            for (const auto& value : emission)
                ReadElem(value, *elem++, false);

            effect.flags = root.contains("flags") ? Get<int>(root, "flags") : fx_constants::EffectFlags(effect);
            effect.msecLoopingLife = root.contains("msecLoopingLife") ? Get<int>(root, "msecLoopingLife") : fx_constants::EffectLoopingLife(effect);
            effect.totalSize = root.contains("totalSize") ? Get<int>(root, "totalSize") : fx_constants::EffectTotalSize(effect);
        }

    private:
        Material* LoadMaterial(const json& value)
        {
            if (value.is_null())
                return nullptr;

            const auto name = value.get<std::string>();
            auto* material = m_context.LoadDependency<AssetMaterial>(name);
            if (!material)
                throw EffectError(std::format("failed to load material \"{}\"", name));

            m_registration.AddDependency(material);
            return material->Asset();
        }

        XModel* LoadModel(const json& value)
        {
            if (value.is_null())
                return nullptr;

            const auto name = value.get<std::string>();
            auto* model = m_context.LoadDependency<AssetXModel>(name);
            if (!model)
                throw EffectError(std::format("failed to load xmodel \"{}\"", name));

            m_registration.AddDependency(model);
            return model->Asset();
        }

        const char* EffectName(const json& value)
        {
            if (value.is_null())
                return nullptr;

            const auto name = value.get<std::string>();
            m_registration.AddIndirectAssetReference(m_context.LoadIndirectAssetReference<AssetFx>(name));
            return m_memory.Dup(name.c_str());
        }

        const char* SoundName(const json& value)
        {
            if (value.is_null())
                return nullptr;

            const auto name = value.get<std::string>();
            m_registration.AddIndirectAssetReference(m_context.LoadIndirectAssetReference<AssetSound>(name));
            return m_memory.Dup(name.c_str());
        }

        FxElemVisuals ReadVisual(const json& value, const unsigned char elemType)
        {
            FxElemVisuals visual{};
            switch (elemType)
            {
            case FX_ELEM_TYPE_SPRITE_BILLBOARD:
            case FX_ELEM_TYPE_SPRITE_ORIENTED:
            case FX_ELEM_TYPE_TAIL:
            case FX_ELEM_TYPE_TRAIL:
            case FX_ELEM_TYPE_CLOUD:
                visual.material = LoadMaterial(value);
                break;
            case FX_ELEM_TYPE_MODEL:
                visual.model = LoadModel(value);
                break;
            case FX_ELEM_TYPE_RUNNER:
                visual.effectDef.name = EffectName(value);
                break;
            case FX_ELEM_TYPE_SOUND:
                visual.soundName = SoundName(value);
                break;
            default:
                if (!value.is_null())
                    throw EffectError(std::format("{} elements have no visuals", fx_constants::ELEM_TYPE_NAMES[elemType]));
                break;
            }

            return visual;
        }

        void ReadVisuals(const json& value, FxElemDef& elem)
        {
            const auto elemType = static_cast<unsigned char>(elem.elemType);
            if (value.size() > 0xFFu)
                throw EffectError("too many visuals");

            const auto count = value.size();
            elem.visualCount = static_cast<char>(count);

            if (elemType == FX_ELEM_TYPE_DECAL)
            {
                elem.visuals.markArray = count ? m_memory.Alloc<FxElemMarkVisuals>(count) : nullptr;
                for (auto i = 0uz; i < count; i++)
                {
                    const auto& mark = value[i];
                    if (mark.size() != 2)
                        throw EffectError("expected 2 decal materials");

                    elem.visuals.markArray[i].materials[0] = LoadMaterial(mark[0]);
                    elem.visuals.markArray[i].materials[1] = LoadMaterial(mark[1]);
                }
            }
            else if (count > 1)
            {
                elem.visuals.array = m_memory.Alloc<FxElemVisuals>(count);
                for (auto i = 0uz; i < count; i++)
                    elem.visuals.array[i] = ReadVisual(value[i], elemType);
            }
            else if (count == 1)
                elem.visuals.instance = ReadVisual(value[0], elemType);
        }

        FxTrailDef* ReadTrail(const json& value)
        {
            if (value.is_null())
                return nullptr;

            auto* trail = m_memory.Alloc<FxTrailDef>();
            trail->scrollTimeMsec = Get<int>(value, "scrollTimeMsec");
            trail->repeatDist = Get<int>(value, "repeatDist");
            trail->splitDist = Get<int>(value, "splitDist");

            const auto& vertices = value.at("vertices");
            trail->vertCount = static_cast<int>(vertices.size());
            trail->verts = vertices.empty() ? nullptr : m_memory.Alloc<FxTrailVertex>(vertices.size());
            for (auto i = 0uz; i < vertices.size(); i++)
            {
                ReadArray(vertices[i].at("pos"), trail->verts[i].pos);
                ReadArray(vertices[i].at("normal"), trail->verts[i].normal);
                trail->verts[i].texCoord = Get<float>(vertices[i], "texCoord");
            }

            const auto& indices = value.at("indices");
            trail->indCount = static_cast<int>(indices.size());
            trail->inds = indices.empty() ? nullptr : m_memory.Alloc<uint16_t>(indices.size());
            for (auto i = 0uz; i < indices.size(); i++)
                trail->inds[i] = indices[i].get<uint16_t>();

            return trail;
        }

        static uint32_t ReadFlags(const json& value)
        {
            auto flags = 0u;
            for (const auto& name : Get<std::vector<std::string>>(value, "flags"))
            {
                const auto* flag = std::ranges::find_if(fx_constants::ELEM_FLAGS,
                                                        [&name](const fx_constants::ElemFlag& f)
                                                        {
                                                            return name == f.name;
                                                        });
                if (flag == std::end(fx_constants::ELEM_FLAGS))
                    throw EffectError(std::format("unknown element flag \"{}\"", name));

                flags |= flag->mask;
            }

            flags |= FindName(fx_constants::ELEM_SPAWN_OFFSET_NAMES, Get<std::string>(value, "spawnOffset"), "spawn offset")
                     << fx_constants::ELEM_SPAWN_OFFSET_SHIFT;
            flags |= FindName(fx_constants::ELEM_RUN_RELATIVE_NAMES, Get<std::string>(value, "runRelativeTo"), "run relative")
                     << fx_constants::ELEM_RUN_RELATIVE_SHIFT;

            return flags;
        }

        static void ReadAtlas(const json& value, FxElemAtlas& atlas)
        {
            auto behavior = FindName(fx_constants::ATLAS_START_NAMES, Get<std::string>(value, "start"), "atlas start");
            if (Get<bool>(value, "playOverLife"))
                behavior |= fx_constants::ATLAS_PLAY_OVER_LIFE;
            if (Get<bool>(value, "loopOnlyNTimes"))
                behavior |= fx_constants::ATLAS_LOOP_ONLY_N_TIMES;

            atlas.behavior = static_cast<char>(behavior);
            atlas.index = static_cast<char>(Byte(value, "index"));
            atlas.fps = static_cast<char>(Byte(value, "fps"));
            atlas.loopCount = static_cast<char>(Byte(value, "loopCount"));
            atlas.colIndexBits = static_cast<char>(Byte(value, "colIndexBits"));
            atlas.rowIndexBits = static_cast<char>(Byte(value, "rowIndexBits"));
            atlas.entryCount = Get<int16_t>(value, "entryCount");
        }

        void ReadElem(const json& value, FxElemDef& elem, const bool looping)
        {
            elem.elemType = static_cast<char>(FindName(fx_constants::ELEM_TYPE_NAMES, Get<std::string>(value, "type"), "element type"));
            elem.flags = static_cast<int>(ReadFlags(value));

            if (looping)
            {
                const auto& spawn = value.at("spawnLooping");
                elem.spawn.looping.intervalMsec = Get<int>(spawn, "intervalMsec");
                elem.spawn.looping.count = Get<int>(spawn, "count");
            }
            else
                ReadRange(value.at("spawnOneShot"), elem.spawn.oneShot.count);

            ReadRange(value.at("spawnRange"), elem.spawnRange);
            ReadRange(value.at("fadeInRange"), elem.fadeInRange);
            ReadRange(value.at("fadeOutRange"), elem.fadeOutRange);
            elem.spawnFrustumCullRadius = Get<float>(value, "spawnFrustumCullRadius");
            ReadRange(value.at("spawnDelayMsec"), elem.spawnDelayMsec);
            ReadRange(value.at("lifeSpanMsec"), elem.lifeSpanMsec);
            ReadRanges(value.at("spawnOrigin"), elem.spawnOrigin);
            ReadRange(value.at("spawnOffsetRadius"), elem.spawnOffsetRadius);
            ReadRange(value.at("spawnOffsetHeight"), elem.spawnOffsetHeight);
            ReadRanges(value.at("spawnAngles"), elem.spawnAngles);
            ReadRanges(value.at("angularVelocity"), elem.angularVelocity);
            ReadRange(value.at("initialRotation"), elem.initialRotation);
            ReadRange(value.at("gravity"), elem.gravity);
            ReadRange(value.at("reflectionFactor"), elem.reflectionFactor);
            ReadAtlas(value.at("atlas"), elem.atlas);

            const auto& velSamples = value.at("velSamples");
            if (velSamples.size() < 2 || velSamples.size() > 0x100)
                throw EffectError("expected 2 to 256 velocity samples");

            elem.velIntervalCount = static_cast<char>(velSamples.size() - 1);
            elem.velSamples = m_memory.Alloc<FxElemVelStateSample>(velSamples.size());
            for (auto i = 0uz; i < velSamples.size(); i++)
            {
                ReadVelStateInFrame(velSamples[i].at("local"), elem.velSamples[i].local);
                ReadVelStateInFrame(velSamples[i].at("world"), elem.velSamples[i].world);
            }

            const auto& visSamples = value.at("visSamples");
            if (visSamples.size() == 1 || visSamples.size() > 0x100)
                throw EffectError("expected no visual state samples or 2 to 256");

            elem.visStateIntervalCount = static_cast<char>(visSamples.empty() ? 0 : visSamples.size() - 1);
            elem.visSamples = visSamples.empty() ? nullptr : m_memory.Alloc<FxElemVisStateSample>(visSamples.size());
            for (auto i = 0uz; i < visSamples.size(); i++)
            {
                ReadVisualState(visSamples[i].at("base"), elem.visSamples[i].base);
                ReadVisualState(visSamples[i].at("amplitude"), elem.visSamples[i].amplitude);
            }

            elem.effectOnImpact.name = EffectName(value.at("effectOnImpact"));
            elem.effectOnDeath.name = EffectName(value.at("effectOnDeath"));
            elem.effectEmitted.name = EffectName(value.at("effectEmitted"));
            ReadVisuals(value.at("visuals"), elem);
            ReadArray(value.at("collMins"), elem.collMins);
            ReadArray(value.at("collMaxs"), elem.collMaxs);
            ReadRange(value.at("emitDist"), elem.emitDist);
            ReadRange(value.at("emitDistVariance"), elem.emitDistVariance);
            elem.trailDef = ReadTrail(value.at("trail"));
            elem.sortOrder = static_cast<char>(Byte(value, "sortOrder"));
            elem.lightingFrac = static_cast<char>(Byte(value, "lightingFrac"));
            elem.useItemClip = static_cast<char>(Byte(value, "useItemClip"));
        }

        MemoryManager& m_memory;
        AssetCreationContext& m_context;
        AssetRegistration<AssetFx>& m_registration;
    };

    class LoaderFxEffectDef final : public AssetCreator<AssetFx>
    {
    public:
        LoaderFxEffectDef(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto file = m_search_path.Open(std::format("fx/{}.json", assetName));
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            auto* effect = m_memory.Alloc<FxEffectDef>();
            effect->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetFx> registration(assetName, effect);

            try
            {
                const auto root = json::parse(*file.m_stream);
                if (Get<std::string>(root, "_type") != "fx" || Get<unsigned>(root, "_version") != 1u)
                {
                    con::error("Tried to load effect \"{}\" but did not find expected type fx of version 1", assetName);
                    return AssetCreationResult::Failure();
                }

                EffectReader reader(m_memory, context, registration);
                reader.Read(root, *effect);
            }
            catch (const json::exception& e)
            {
                con::error("Failed to parse json of effect \"{}\": {}", assetName, e.what());
                return AssetCreationResult::Failure();
            }
            catch (const EffectError& e)
            {
                con::error("Failed to load effect \"{}\": {}", assetName, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace fx
{
    std::unique_ptr<AssetCreator<AssetFx>> CreateEffectDefLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<LoaderFxEffectDef>(memory, searchPath);
    }
} // namespace fx
