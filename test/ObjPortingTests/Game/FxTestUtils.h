#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3ToIW4/Fx/StockImpactCellsIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "SoundTestUtils.h"
#include "Zone/Zone.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

namespace fx_test
{
    template<typename Effect_t> struct FxGame;

    template<> struct FxGame<IW3::FxEffectDef>
    {
        using Elem = IW3::FxElemDef;
        using Asset = IW3::AssetFx;
        using MaterialAsset = IW3::AssetMaterial;
        using SoundAsset = IW3::AssetSound;
        using List = IW3::snd_alias_list_t;
        using Trail = IW3::FxTrailDef;
        using Marks = IW3::FxElemMarkVisuals;
        using Visuals = IW3::FxElemVisuals;
        static constexpr auto GAME = GameId::IW3;
        static constexpr asset_type_t FX = IW3::ASSET_TYPE_FX;
        static constexpr asset_type_t SOUND_TYPE = IW3::ASSET_TYPE_SOUND;
        static constexpr asset_type_t MATERIAL_TYPE = IW3::ASSET_TYPE_MATERIAL;
        static constexpr int SPRITE = 0;
        static constexpr int ORIENTED = 1;
        static constexpr int TAIL = 2;
        static constexpr int TRAIL = 3;
        static constexpr int CLOUD = 4;
        static constexpr int MODEL = 5;
        static constexpr int OMNI = 6;
        static constexpr int SPOT = 7;
        static constexpr int SOUND = 8;
        static constexpr int DECAL = 9;
        static constexpr int RUNNER = 10;
        static constexpr float LIGHT_SCALE = 0.0f;
        static constexpr auto STOCK_VARIABLE = "OAT_IW3_PATH";

        static int Flags(const std::string& channel, const unsigned type = 1u)
        {
            return sound_test::Iw3Flags(channel, 0u, type);
        }
    };

    template<> struct FxGame<IW4::FxEffectDef>
    {
        using Elem = IW4::FxElemDef;
        using Asset = IW4::AssetFx;
        using MaterialAsset = IW4::AssetMaterial;
        using SoundAsset = IW4::AssetSound;
        using List = IW4::snd_alias_list_t;
        using Trail = IW4::FxTrailDef;
        using Marks = IW4::FxElemMarkVisuals;
        using Visuals = IW4::FxElemVisuals;
        static constexpr auto GAME = GameId::IW4;
        static constexpr asset_type_t FX = IW4::ASSET_TYPE_FX;
        static constexpr asset_type_t SOUND_TYPE = IW4::ASSET_TYPE_SOUND;
        static constexpr asset_type_t MATERIAL_TYPE = IW4::ASSET_TYPE_MATERIAL;
        static constexpr int SPRITE = 0;
        static constexpr int ORIENTED = 1;
        static constexpr int TAIL = 2;
        static constexpr int TRAIL = 3;
        static constexpr int CLOUD = 4;
        static constexpr int SPARK_CLOUD = 5;
        static constexpr int SPARK_FOUNTAIN = 6;
        static constexpr int MODEL = 7;
        static constexpr int OMNI = 8;
        static constexpr int SPOT = 9;
        static constexpr int SOUND = 10;
        static constexpr int DECAL = 11;
        static constexpr int RUNNER = 12;
        static constexpr float LIGHT_SCALE = 1.0f;
        static constexpr auto STOCK_VARIABLE = "OAT_IW4_PATH";

        static int Flags(const std::string& channel, const unsigned type = 1u)
        {
            return sound_test::Iw4Flags(channel, 0u, type);
        }
    };

    template<typename Effect_t> using ElemOf = typename FxGame<Effect_t>::Elem;
    template<typename Effect_t> using Other = std::conditional_t<std::is_same_v<Effect_t, IW3::FxEffectDef>, IW4::FxEffectDef, IW3::FxEffectDef>;

    template<typename Effect_t> int Equivalent(const int type)
    {
        using Game = FxGame<Effect_t>;
        using OtherGame = FxGame<Other<Effect_t>>;
        const std::map<int, int> types{
            {Game::SPRITE,   OtherGame::SPRITE  },
            {Game::ORIENTED, OtherGame::ORIENTED},
            {Game::TAIL,     OtherGame::TAIL    },
            {Game::TRAIL,    OtherGame::TRAIL   },
            {Game::CLOUD,    OtherGame::CLOUD   },
            {Game::MODEL,    OtherGame::MODEL   },
            {Game::OMNI,     OtherGame::OMNI    },
            {Game::SPOT,     OtherGame::SPOT    },
            {Game::SOUND,    OtherGame::SOUND   },
            {Game::DECAL,    OtherGame::DECAL   },
            {Game::RUNNER,   OtherGame::RUNNER  },
        };
        return types.at(type);
    }

    template<typename Effect_t> bool IsLight(const int type)
    {
        return type == FxGame<Effect_t>::OMNI || type == FxGame<Effect_t>::SPOT;
    }

    template<typename Effect_t> ElemOf<Effect_t> MakeElem(Zone& zone, const int type, const int seed, const int intervals = 2)
    {
        using Game = FxGame<Effect_t>;
        auto& memory = zone.Memory();
        ElemOf<Effect_t> elem{};
        const auto offset = static_cast<float>(seed);
        elem.flags = 0x2 | 0x100 | 0x1000000;
        elem.spawn.looping.intervalMsec = 50 + seed;
        elem.spawn.looping.count = 4;
        elem.spawnRange = {0.0f, 800.0f + offset};
        elem.fadeInRange = {500.0f, 300.0f};
        elem.fadeOutRange = {0.25f, 0.5f + offset};
        elem.spawnFrustumCullRadius = 60.0f + offset;
        elem.spawnDelayMsec = {-1, 7 + seed};
        elem.lifeSpanMsec = {1000 + seed, 250};
        for (auto i = 0; i < 3; i++)
        {
            const auto axis = static_cast<float>(i);
            elem.spawnOrigin[i] = {axis * 1.5f + offset, 0.75f};
            elem.spawnAngles[i] = {axis * 0.25f, 0.125f + offset};
            elem.angularVelocity[i] = {-axis, 2.0f * axis + offset};
        }
        elem.spawnOffsetRadius = {1.0f + offset, 2.0f};
        elem.spawnOffsetHeight = {3.0f, 4.0f + offset};
        elem.initialRotation = {0.1f, 0.2f + offset};
        elem.gravity = {-0.5f - offset, 0.25f};
        elem.reflectionFactor = {1.0f, 0.0f};
        elem.atlas.behavior = 1;
        elem.atlas.colIndexBits = 1;
        elem.atlas.rowIndexBits = 1;
        elem.atlas.entryCount = 4;
        elem.elemType = static_cast<char>(type);
        elem.velIntervalCount = static_cast<char>(intervals);
        elem.visStateIntervalCount = static_cast<char>(intervals);

        const auto count = static_cast<std::size_t>(intervals) + 1u;
        elem.velSamples = memory.Alloc<std::remove_pointer_t<decltype(elem.velSamples)>>(count);
        auto* velocities = reinterpret_cast<float*>(elem.velSamples);
        for (auto i = 0uz; i < count * sizeof(elem.velSamples[0]) / sizeof(float); i++)
            velocities[i] = offset * 100.0f + static_cast<float>(i) * 0.125f;

        elem.visSamples = memory.Alloc<std::remove_pointer_t<decltype(elem.visSamples)>>(count);
        for (auto i = 0uz; i < count; i++)
        {
            auto* sample = &elem.visSamples[i];
            for (auto* state : {&sample->base, &sample->amplitude})
            {
                const auto k = static_cast<int>(i) * 2 + (state == &sample->base ? 0 : 1);
                for (auto c = 0; c < 4; c++)
                    state->color[c] = static_cast<char>((seed * 37 + k * 11 + c * 50) & 0xff);
                state->rotationDelta = 0.01f * static_cast<float>(k) + offset;
                state->rotationTotal = 0.02f * static_cast<float>(k);
                state->size[0] = 10.0f + static_cast<float>(k);
                state->size[1] = 20.0f + offset;
                state->scale = IsLight<Effect_t>(type) ? (state == &sample->base ? Game::LIGHT_SCALE : 0.0f) : 0.5f + static_cast<float>(k);
            }
        }

        if constexpr (requires { elem.collMins; })
        {
            const float mins[3]{-2.0f, -1.0f, 5.0f};
            const float maxs[3]{6.0f, 1.0f, 5.0f};
            std::memcpy(elem.collMins, mins, sizeof(mins));
            std::memcpy(elem.collMaxs, maxs, sizeof(maxs));
        }
        else
        {
            elem.collBounds.midPoint = {2.0f, 0.0f, 5.0f};
            elem.collBounds.halfSize = {4.0f, 1.0f, 0.0f};
        }

        elem.sortOrder = 5;
        elem.useItemClip = 1;
        elem.emitDist = {10.0f, 5.0f};
        elem.emitDistVariance = {2.0f, 1.0f};
        if (IsLight<Effect_t>(type))
            elem.visualCount = 1;
        return elem;
    }

    template<typename Effect_t> void SetRunner(Zone& zone, ElemOf<Effect_t>& elem, const std::vector<std::string>& effects)
    {
        auto& memory = zone.Memory();
        elem.elemType = static_cast<char>(FxGame<Effect_t>::RUNNER);
        elem.visualCount = static_cast<char>(effects.size());
        if (effects.size() == 1u)
        {
            elem.visuals.instance.effectDef.name = memory.Dup(effects[0].c_str());
            return;
        }
        elem.visuals.array = memory.Alloc<typename FxGame<Effect_t>::Visuals>(effects.size());
        for (auto i = 0uz; i < effects.size(); i++)
            elem.visuals.array[i].effectDef.name = memory.Dup(effects[i].c_str());
    }

    template<typename Effect_t> void SetSound(Zone& zone, ElemOf<Effect_t>& elem, const std::string& alias)
    {
        elem.elemType = static_cast<char>(FxGame<Effect_t>::SOUND);
        elem.visualCount = 1;
        elem.visuals.instance.soundName = zone.Memory().Dup(alias.c_str());
    }

    template<typename Effect_t> void SetReference(Zone& zone, decltype(ElemOf<Effect_t>::effectOnImpact)& reference, const std::string& name)
    {
        reference.name = zone.Memory().Dup(name.c_str());
    }

    template<typename Effect_t>
    Effect_t* AddEffect(Zone& zone,
                        const std::string& name,
                        const std::vector<ElemOf<Effect_t>>& looping,
                        const std::vector<ElemOf<Effect_t>>& oneShot = {},
                        const std::vector<ElemOf<Effect_t>>& emission = {},
                        std::vector<XAssetInfoGeneric*> dependencies = {})
    {
        using Game = FxGame<Effect_t>;
        auto& memory = zone.Memory();
        auto* effect = memory.Alloc<Effect_t>();
        effect->name = memory.Dup(name.c_str());
        effect->elemDefCountLooping = static_cast<int>(looping.size());
        effect->elemDefCountOneShot = static_cast<int>(oneShot.size());
        effect->elemDefCountEmission = static_cast<int>(emission.size());
        const auto total = looping.size() + oneShot.size() + emission.size();
        effect->elemDefs = memory.Alloc<ElemOf<Effect_t>>(total);
        auto next = 0uz;
        long long life = 0;
        for (const auto& elem : looping)
        {
            effect->elemDefs[next++] = elem;
            life = std::max(life, static_cast<long long>(elem.spawn.looping.count - 1) * elem.spawn.looping.intervalMsec);
        }
        for (const auto* partition : {&oneShot, &emission})
        {
            for (const auto& elem : *partition)
            {
                auto& added = effect->elemDefs[next++];
                added = elem;
                added.spawn.oneShot.count = {1, 2};
            }
        }
        effect->msecLoopingLife = static_cast<int>(life);

        std::vector<IndirectAssetReference> references;
        for (auto i = 0uz; i < total; i++)
        {
            const auto& elem = effect->elemDefs[i];
            effect->flags |= elem.lightingFrac != 0 ? 1 : 0;
            for (const auto* reference : {&elem.effectOnImpact, &elem.effectOnDeath, &elem.effectEmitted})
            {
                if (reference->name)
                    references.emplace_back(Game::FX, reference->name);
            }
            if (elem.elemType == Game::RUNNER)
            {
                for (auto v = 0; v < elem.visualCount; v++)
                    references.emplace_back(Game::FX, elem.visualCount > 1 ? elem.visuals.array[v].effectDef.name : elem.visuals.instance.effectDef.name);
            }
            if (elem.elemType == Game::SOUND)
                references.emplace_back(Game::SOUND_TYPE, elem.visuals.instance.soundName);
        }
        zone.m_pools.AddAsset(Game::FX, name, effect, std::move(dependencies), {}, std::move(references));
        return effect;
    }

    template<typename Effect_t> const Other<Effect_t>& EffectIn(const Zone& zone, const std::string& name)
    {
        const auto* info = zone.m_pools.GetAsset<typename FxGame<Other<Effect_t>>::Asset>(name);
        REQUIRE(info);
        REQUIRE(!info->IsReference());
        return *info->Asset();
    }

    inline void AddStockImpactEffects(Zone& zone)
    {
        for (const auto& cell : porting::iw3_to_iw4::STOCK_IMPACT_CELLS)
        {
            if (!zone.m_pools.GetAsset(IW4::ASSET_TYPE_FX, cell.m_effect))
                AddEffect<IW4::FxEffectDef>(zone, cell.m_effect, {}, {MakeElem<IW4::FxEffectDef>(zone, FxGame<IW4::FxEffectDef>::OMNI, 10)});
        }
    }
} // namespace fx_test
