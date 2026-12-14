#pragma once

#include "Asset/AssetRegistration.h"
#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/ConversionContext.h"
#include "Porting/NamespaceIsolation.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    enum class FxElemKind : std::uint8_t
    {
        SPRITE_BILLBOARD,
        SPRITE_ORIENTED,
        TAIL,
        TRAIL,
        CLOUD,
        SPARK_CLOUD,
        SPARK_FOUNTAIN,
        MODEL,
        OMNI_LIGHT,
        SPOT_LIGHT,
        SOUND,
        DECAL,
        RUNNER,
    };

    [[nodiscard]] std::optional<FxElemKind> FxElemKindOf(GameId game, int elemType);
    [[nodiscard]] std::optional<int> FxElemTypeOf(GameId game, FxElemKind kind);
    [[nodiscard]] const char* FxElemKindName(FxElemKind kind);
    [[nodiscard]] std::optional<std::string> CheckFxElemKind(FxElemKind kind, GameId destinationGame);
    [[nodiscard]] std::expected<int, std::string> TranslateFxElemFlags(GameId sourceGame, GameId destinationGame, int flags);
    [[nodiscard]] std::expected<int, std::string> InverseSplitDistance(float invSplitDist);

    struct FxRuntimeSizes
    {
        std::size_t m_effect;
        std::size_t m_elem;
        std::size_t m_vel_sample;
        std::size_t m_vis_sample;
        std::size_t m_mark_visuals;
        std::size_t m_visuals;
        std::size_t m_trail;
        std::size_t m_trail_vertex;
    };

    inline constexpr FxRuntimeSizes IW3_FX_RUNTIME_SIZES{.m_effect = 32u,
                                                         .m_elem = 252u,
                                                         .m_vel_sample = 96u,
                                                         .m_vis_sample = 48u,
                                                         .m_mark_visuals = 8u,
                                                         .m_visuals = 4u,
                                                         .m_trail = 28u,
                                                         .m_trail_vertex = 20u};
    inline constexpr FxRuntimeSizes IW4_FX_RUNTIME_SIZES{.m_effect = 40u,
                                                         .m_elem = 288u,
                                                         .m_vel_sample = 96u,
                                                         .m_vis_sample = 48u,
                                                         .m_mark_visuals = 16u,
                                                         .m_visuals = 8u,
                                                         .m_trail = 48u,
                                                         .m_trail_vertex = 20u};

    inline std::string StripReferencePrefix(const char* name)
    {
        if (!name)
            return {};
        return name[0] == ',' ? std::string(name + 1) : std::string(name);
    }

    struct FxIw3ToIw4
    {
        static constexpr auto SOURCE_GAME = GameId::IW3;
        static constexpr auto DESTINATION_GAME = GameId::IW4;
        static constexpr auto& DESTINATION_SIZES = IW4_FX_RUNTIME_SIZES;
        using SourceFx_t = IW3::AssetFx;
        using DestinationFx_t = IW4::AssetFx;
        using SourceMaterial_t = IW3::AssetMaterial;
        using DestinationMaterial_t = IW4::AssetMaterial;
        using SourceXModel_t = IW3::AssetXModel;
        using DestinationXModel_t = IW4::AssetXModel;
        using SourceSound_t = IW3::AssetSound;
        using DestinationSound_t = IW4::AssetSound;
        using DestinationImage_t = IW4::AssetImage;
        using DestinationMaterialStruct_t = IW4::Material;
        using DestinationImageStruct_t = IW4::GfxImage;
        using SourceEffect_t = IW3::FxEffectDef;
        using DestinationEffect_t = IW4::FxEffectDef;
        using SourceElem_t = IW3::FxElemDef;
        using DestinationElem_t = IW4::FxElemDef;
        using DestinationVisuals_t = IW4::FxElemVisuals;
        using DestinationMarkVisuals_t = IW4::FxElemMarkVisuals;
        using DestinationVelSample_t = IW4::FxElemVelStateSample;
        using DestinationVisSample_t = IW4::FxElemVisStateSample;
        using DestinationTrail_t = IW4::FxTrailDef;
        using DestinationTrailVertex_t = IW4::FxTrailVertex;
    };

    struct FxIw4ToIw3
    {
        static constexpr auto SOURCE_GAME = GameId::IW4;
        static constexpr auto DESTINATION_GAME = GameId::IW3;
        static constexpr auto& DESTINATION_SIZES = IW3_FX_RUNTIME_SIZES;
        using SourceFx_t = IW4::AssetFx;
        using DestinationFx_t = IW3::AssetFx;
        using SourceMaterial_t = IW4::AssetMaterial;
        using DestinationMaterial_t = IW3::AssetMaterial;
        using SourceXModel_t = IW4::AssetXModel;
        using DestinationXModel_t = IW3::AssetXModel;
        using SourceSound_t = IW4::AssetSound;
        using DestinationSound_t = IW3::AssetSound;
        using DestinationImage_t = IW3::AssetImage;
        using DestinationMaterialStruct_t = IW3::Material;
        using DestinationImageStruct_t = IW3::GfxImage;
        using SourceEffect_t = IW4::FxEffectDef;
        using DestinationEffect_t = IW3::FxEffectDef;
        using SourceElem_t = IW4::FxElemDef;
        using DestinationElem_t = IW3::FxElemDef;
        using DestinationVisuals_t = IW3::FxElemVisuals;
        using DestinationMarkVisuals_t = IW3::FxElemMarkVisuals;
        using DestinationVelSample_t = IW3::FxElemVelStateSample;
        using DestinationVisSample_t = IW3::FxElemVisStateSample;
        using DestinationTrail_t = IW3::FxTrailDef;
        using DestinationTrailVertex_t = IW3::FxTrailVertex;
    };

    template<typename DestinationRange_t, typename SourceRange_t> void CopyRange(DestinationRange_t& destination, const SourceRange_t& source)
    {
        destination.base = source.base;
        destination.amplitude = source.amplitude;
    }

    template<typename Range_t> bool IsFinite(const Range_t& range)
    {
        return std::isfinite(range.base) && std::isfinite(range.amplitude);
    }

    template<typename Direction_t> class FxEffectTransfer
    {
        using SourceEffect_t = typename Direction_t::SourceEffect_t;
        using SourceElem_t = typename Direction_t::SourceElem_t;
        using DestinationEffect_t = typename Direction_t::DestinationEffect_t;
        using DestinationElem_t = typename Direction_t::DestinationElem_t;

    public:
        FxEffectTransfer(ConversionContext& conversion, AssetRegistration<typename Direction_t::DestinationFx_t>& registration)
            : m_conversion(conversion),
              m_registration(registration),
              m_memory(conversion.GetMemory())
        {
        }

        static std::vector<std::string> ChildEffectNames(const SourceEffect_t& effect)
        {
            std::vector<std::string> names;
            const auto total = static_cast<long long>(effect.elemDefCountLooping) + effect.elemDefCountOneShot + effect.elemDefCountEmission;
            if (!effect.elemDefs || effect.elemDefCountLooping < 0 || effect.elemDefCountOneShot < 0 || effect.elemDefCountEmission < 0 || total > INT_MAX)
                return names;
            for (auto i = 0; i < static_cast<int>(total); i++)
            {
                for (auto& child : ChildEffects(effect.elemDefs[i]))
                {
                    if (std::ranges::find(names, child) == names.end())
                        names.emplace_back(std::move(child));
                }
            }
            return names;
        }

        std::expected<DestinationEffect_t*, std::string> Convert(const SourceEffect_t& source, const std::string& sourceName)
        {
            if (auto error = CheckCycles(sourceName))
                return std::unexpected(*error);

            if (source.elemDefCountLooping < 0 || source.elemDefCountOneShot < 0 || source.elemDefCountEmission < 0)
            {
                return std::unexpected(std::format("its element counts {} looping, {} one-shot, {} emission include a negative one",
                                                   source.elemDefCountLooping,
                                                   source.elemDefCountOneShot,
                                                   source.elemDefCountEmission));
            }

            const auto total = static_cast<long long>(source.elemDefCountLooping) + source.elemDefCountOneShot + source.elemDefCountEmission;
            if (total > INT_MAX)
                return std::unexpected(std::format("its {} elements overflow the element count", total));
            if (total > 0 && !source.elemDefs)
                return std::unexpected(std::format("it has {} elements but no element array", total));

            const auto count = static_cast<int>(total);
            if (auto error = CheckEffectFlags(source, count))
                return std::unexpected(*error);
            if (auto error = CheckLoopingLife(source))
                return std::unexpected(*error);

            auto* destination = m_memory.template Alloc<DestinationEffect_t>();
            destination->name = m_memory.Dup(m_conversion.GetDestinationName().c_str());
            destination->flags = source.flags;
            destination->msecLoopingLife = source.msecLoopingLife;
            destination->elemDefCountLooping = source.elemDefCountLooping;
            destination->elemDefCountOneShot = source.elemDefCountOneShot;
            destination->elemDefCountEmission = source.elemDefCountEmission;
            destination->elemDefs = count > 0 ? m_memory.template Alloc<DestinationElem_t>(static_cast<std::size_t>(count)) : nullptr;

            for (auto i = 0; i < count; i++)
            {
                if (auto error = ConvertElem(source.elemDefs[i], destination->elemDefs[i], i < source.elemDefCountLooping))
                    return std::unexpected(std::format("element {} ({}): {}", i, PartitionName(source, i), *error));
            }

            const auto totalSize = TotalSize(*destination);
            if (totalSize > static_cast<std::size_t>(INT_MAX))
                return std::unexpected(std::format("its runtime size {} doesn't fit the total size field", totalSize));
            destination->totalSize = static_cast<int>(totalSize);
            return destination;
        }

    private:
        static const char* PartitionName(const SourceEffect_t& source, const int index)
        {
            if (index < source.elemDefCountLooping)
                return "looping";
            if (index < source.elemDefCountLooping + source.elemDefCountOneShot)
                return "one-shot";
            return "emission";
        }

        std::optional<std::string> CheckCycles(const std::string& sourceName) const
        {
            const auto lookup = m_conversion.SourceLookup();
            std::vector<std::string> path;
            std::set<std::string> finished;

            const auto visit = [&lookup, &path, &finished](const auto& self, const std::string& name) -> std::optional<std::string>
            {
                const auto normalized = XAssetInfoGeneric::NormalizeAssetName(name);
                for (auto i = 0uz; i < path.size(); i++)
                {
                    if (XAssetInfoGeneric::NormalizeAssetName(path[i]) == normalized)
                    {
                        std::string cycle;
                        for (auto j = i; j < path.size(); j++)
                            cycle += std::format(R"("{}" -> )", path[j]);
                        cycle += std::format(R"("{}")", name);
                        return std::format("its nested effects form a cycle, which neither engine is known to play safely: {}", cycle);
                    }
                }
                if (finished.contains(normalized))
                    return std::nullopt;

                const auto* asset = lookup(Direction_t::SourceFx_t::EnumEntry, name);
                if (!asset)
                    return std::nullopt;

                path.emplace_back(name);
                const auto& effect = *static_cast<const SourceEffect_t*>(asset->m_ptr);
                const auto total = static_cast<long long>(effect.elemDefCountLooping) + effect.elemDefCountOneShot + effect.elemDefCountEmission;
                if (effect.elemDefs && effect.elemDefCountLooping >= 0 && effect.elemDefCountOneShot >= 0 && effect.elemDefCountEmission >= 0
                    && total <= INT_MAX)
                {
                    for (auto i = 0; i < static_cast<int>(total); i++)
                    {
                        for (const auto& child : ChildEffects(effect.elemDefs[i]))
                        {
                            if (auto error = self(self, child))
                                return error;
                        }
                    }
                }
                path.pop_back();
                finished.emplace(normalized);
                return std::nullopt;
            };

            return visit(visit, sourceName);
        }

        static std::vector<std::string> ChildEffects(const SourceElem_t& elem)
        {
            std::vector<std::string> children;
            for (const auto* reference : {&elem.effectOnImpact, &elem.effectOnDeath, &elem.effectEmitted})
            {
                if (reference->name)
                    children.emplace_back(StripReferencePrefix(reference->name));
            }

            const auto kind = FxElemKindOf(Direction_t::SOURCE_GAME, static_cast<int>(elem.elemType));
            if (kind == FxElemKind::RUNNER && elem.visualCount > 0 && (elem.visualCount == 1 || elem.visuals.array))
            {
                for (auto v = 0; v < elem.visualCount; v++)
                {
                    const auto& visual = elem.visualCount > 1 ? elem.visuals.array[v] : elem.visuals.instance;
                    if (visual.effectDef.name)
                        children.emplace_back(StripReferencePrefix(visual.effectDef.name));
                }
            }

            return children;
        }

        static std::optional<std::string> CheckEffectFlags(const SourceEffect_t& source, const int count)
        {
            auto lit = false;
            for (auto i = 0; i < count; i++)
                lit = lit || source.elemDefs[i].lightingFrac != 0;

            const auto expected = lit ? 1 : 0;
            if (source.flags != expected)
            {
                return std::format("its flags 0x{:x} are not the 0x{:x} the effect compiler derives from its elements' lighting fractions",
                                   static_cast<unsigned>(source.flags),
                                   expected);
            }

            return std::nullopt;
        }

        static std::optional<std::string> CheckLoopingLife(const SourceEffect_t& source)
        {
            long long life = 0;
            for (auto i = 0; i < source.elemDefCountLooping; i++)
            {
                const auto& spawn = source.elemDefs[i].spawn.looping;
                if (spawn.intervalMsec <= 0 || spawn.count <= 0)
                    return std::format(
                        "looping element {} spawns {} times every {} ms, which no looping element of either game does", i, spawn.count, spawn.intervalMsec);
                if (spawn.count == INT_MAX)
                {
                    life = INT_MAX;
                    break;
                }

                life = std::max(life, static_cast<long long>(static_cast<std::uint32_t>(spawn.count - 1) * static_cast<std::uint32_t>(spawn.intervalMsec)));
            }

            if (static_cast<long long>(source.msecLoopingLife) != static_cast<long long>(static_cast<int>(life)))
                return std::format("its looping life {} ms is not the {} ms its looping elements give", source.msecLoopingLife, static_cast<int>(life));

            return std::nullopt;
        }

        std::optional<std::string> ConvertElem(const SourceElem_t& source, DestinationElem_t& destination, const bool looping)
        {
            const auto sourceType = static_cast<int>(static_cast<unsigned char>(source.elemType));
            const auto kind = FxElemKindOf(Direction_t::SOURCE_GAME, sourceType);
            if (!kind)
                return std::format("its element type {} is not one of the game's", sourceType);
            if (auto error = CheckFxElemKind(*kind, Direction_t::DESTINATION_GAME))
                return error;

            const auto flags = TranslateFxElemFlags(Direction_t::SOURCE_GAME, Direction_t::DESTINATION_GAME, source.flags);
            if (!flags)
                return flags.error();

            if (!looping && (source.spawn.oneShot.count.base < 0 || source.spawn.oneShot.count.base + source.spawn.oneShot.count.amplitude < 0))
                return std::format("it spawns {} plus up to {} elements at once", source.spawn.oneShot.count.base, source.spawn.oneShot.count.amplitude);

            if (auto error = CheckRanges(source))
                return error;

            destination.flags = *flags;
            destination.spawn.looping.intervalMsec = source.spawn.looping.intervalMsec;
            destination.spawn.looping.count = source.spawn.looping.count;
            CopyRange(destination.spawnRange, source.spawnRange);
            CopyRange(destination.fadeInRange, source.fadeInRange);
            CopyRange(destination.fadeOutRange, source.fadeOutRange);
            destination.spawnFrustumCullRadius = source.spawnFrustumCullRadius;
            CopyRange(destination.spawnDelayMsec, source.spawnDelayMsec);
            CopyRange(destination.lifeSpanMsec, source.lifeSpanMsec);
            for (auto i = 0; i < 3; i++)
            {
                CopyRange(destination.spawnOrigin[i], source.spawnOrigin[i]);
                CopyRange(destination.spawnAngles[i], source.spawnAngles[i]);
                CopyRange(destination.angularVelocity[i], source.angularVelocity[i]);
            }
            CopyRange(destination.spawnOffsetRadius, source.spawnOffsetRadius);
            CopyRange(destination.spawnOffsetHeight, source.spawnOffsetHeight);
            CopyRange(destination.initialRotation, source.initialRotation);
            CopyRange(destination.gravity, source.gravity);
            CopyRange(destination.reflectionFactor, source.reflectionFactor);
            destination.atlas.behavior = source.atlas.behavior;
            destination.atlas.index = source.atlas.index;
            destination.atlas.fps = source.atlas.fps;
            destination.atlas.loopCount = source.atlas.loopCount;
            destination.atlas.colIndexBits = source.atlas.colIndexBits;
            destination.atlas.rowIndexBits = source.atlas.rowIndexBits;
            destination.atlas.entryCount = source.atlas.entryCount;
            destination.elemType = static_cast<char>(*FxElemTypeOf(Direction_t::DESTINATION_GAME, *kind));
            destination.sortOrder = source.sortOrder;
            destination.lightingFrac = source.lightingFrac;
            destination.useItemClip = source.useItemClip;
            CopyRange(destination.emitDist, source.emitDist);
            CopyRange(destination.emitDistVariance, source.emitDistVariance);

            if (auto error = ConvertSamples(source, destination, *kind))
                return error;
            if (auto error = ConvertBounds(source, destination))
                return error;
            if (auto error = ConvertTrail(source, destination, *kind))
                return error;
            if (auto error = ConvertDecalFade(source, destination, *kind))
                return error;

            const std::array references{
                std::make_pair(&source.effectOnImpact, &destination.effectOnImpact),
                std::make_pair(&source.effectOnDeath, &destination.effectOnDeath),
                std::make_pair(&source.effectEmitted, &destination.effectEmitted),
            };
            constexpr std::array REFERENCE_NAMES{"impact", "death", "emitted"};
            for (auto r = 0uz; r < references.size(); r++)
            {
                const auto ported = PortEffectReference(references[r].first->name);
                if (!ported)
                    return std::format("its {} effect {}", REFERENCE_NAMES[r], ported.error());
                references[r].second->name = *ported;
            }

            return ConvertVisuals(source, destination, *kind);
        }

        static std::optional<std::string> CheckRanges(const SourceElem_t& source)
        {
            const std::array floatRanges{&source.spawnRange,
                                         &source.fadeInRange,
                                         &source.fadeOutRange,
                                         &source.spawnOrigin[0],
                                         &source.spawnOrigin[1],
                                         &source.spawnOrigin[2],
                                         &source.spawnOffsetRadius,
                                         &source.spawnOffsetHeight,
                                         &source.spawnAngles[0],
                                         &source.spawnAngles[1],
                                         &source.spawnAngles[2],
                                         &source.angularVelocity[0],
                                         &source.angularVelocity[1],
                                         &source.angularVelocity[2],
                                         &source.initialRotation,
                                         &source.gravity,
                                         &source.reflectionFactor,
                                         &source.emitDist,
                                         &source.emitDistVariance};
            for (const auto* range : floatRanges)
            {
                if (!IsFinite(*range))
                    return "one of its ranges is not finite";
            }
            if (!std::isfinite(source.spawnFrustumCullRadius))
                return "its frustum cull radius is not finite";
            if (source.lifeSpanMsec.base < 0 || source.lifeSpanMsec.amplitude < 0)
                return std::format("its life span {} ms with amplitude {} ms is negative", source.lifeSpanMsec.base, source.lifeSpanMsec.amplitude);

            return std::nullopt;
        }

        std::optional<std::string> ConvertSamples(const SourceElem_t& source, DestinationElem_t& destination, const FxElemKind kind)
        {
            static_assert(sizeof(source.velSamples[0]) == sizeof(typename Direction_t::DestinationVelSample_t));
            static_assert(sizeof(source.visSamples[0]) == sizeof(typename Direction_t::DestinationVisSample_t));

            if (source.velIntervalCount < 0 || source.visStateIntervalCount < 0)
                return std::format("its interval counts {} and {} include a negative one", source.velIntervalCount, source.visStateIntervalCount);

            destination.velIntervalCount = source.velIntervalCount;
            destination.visStateIntervalCount = source.visStateIntervalCount;

            destination.velSamples = nullptr;
            if (source.velSamples)
            {
                const auto count = static_cast<std::size_t>(source.velIntervalCount) + 1u;
                auto* samples = m_memory.template Alloc<typename Direction_t::DestinationVelSample_t>(count);
                for (auto i = 0uz; i < count; i++)
                {
                    for (const auto* frame : {&source.velSamples[i].local, &source.velSamples[i].world})
                    {
                        for (const auto* range : {&frame->velocity, &frame->totalDelta})
                        {
                            for (auto c = 0; c < 3; c++)
                            {
                                if (!std::isfinite(range->base[c]) || !std::isfinite(range->amplitude[c]))
                                    return std::format("velocity sample {} is not finite", i);
                            }
                        }
                    }
                }
                std::memcpy(samples, source.velSamples, count * sizeof(samples[0]));
                destination.velSamples = samples;
            }

            destination.visSamples = nullptr;
            if (source.visSamples)
            {
                const auto count = static_cast<std::size_t>(source.visStateIntervalCount) + 1u;
                auto* samples = m_memory.template Alloc<typename Direction_t::DestinationVisSample_t>(count);
                for (auto i = 0uz; i < count; i++)
                {
                    for (const auto* state : {&source.visSamples[i].base, &source.visSamples[i].amplitude})
                    {
                        if (!std::isfinite(state->rotationDelta) || !std::isfinite(state->rotationTotal) || !std::isfinite(state->size[0])
                            || !std::isfinite(state->size[1]) || !std::isfinite(state->scale))
                            return std::format("visual state sample {} is not finite", i);
                    }
                }
                std::memcpy(samples, source.visSamples, count * sizeof(samples[0]));
                destination.visSamples = samples;
            }

            if (kind == FxElemKind::OMNI_LIGHT || kind == FxElemKind::SPOT_LIGHT)
                return ConvertLightScale(source, destination);

            return std::nullopt;
        }

        static std::optional<std::string> ConvertLightScale(const SourceElem_t& source, DestinationElem_t& destination)
        {
            if (!source.visSamples)
                return "it is a light without visual state samples";

            const auto count = static_cast<std::size_t>(source.visStateIntervalCount) + 1u;
            for (auto i = 0uz; i < count; i++)
            {
                if constexpr (Direction_t::DESTINATION_GAME == GameId::IW4)
                {
                    destination.visSamples[i].base.scale = 1.0f;
                    destination.visSamples[i].amplitude.scale = 0.0f;
                }
                else
                {
                    const auto& sample = source.visSamples[i];
                    if (sample.base.scale != 1.0f || sample.amplitude.scale != 0.0f)
                        return std::format("its light scale sample {} is {} with amplitude {}: IW4 multiplies the light's color by it, and IW3 lights, which "
                                           "have no scale, only match a scale of exactly 1",
                                           i,
                                           sample.base.scale,
                                           sample.amplitude.scale);
                    destination.visSamples[i].base.scale = 0.0f;
                    destination.visSamples[i].amplitude.scale = 0.0f;
                }
            }

            return std::nullopt;
        }

        static std::optional<std::string> ConvertBounds(const SourceElem_t& source, DestinationElem_t& destination)
        {
            if constexpr (requires { source.collMins; })
            {
                for (auto i = 0; i < 3; i++)
                {
                    const auto mins = source.collMins[i];
                    const auto maxs = source.collMaxs[i];
                    if (!std::isfinite(mins) || !std::isfinite(maxs) || mins > maxs)
                        return std::format("its collision bounds {} to {} on axis {} are not a box", mins, maxs, i);

                    const auto midPoint = (mins + maxs) * 0.5f;
                    const auto halfSize = maxs - midPoint;
                    if (!std::isfinite(midPoint) || midPoint - halfSize != mins || midPoint + halfSize != maxs)
                        return std::format("its collision bounds {} to {} on axis {} have no exact mid point and half size", mins, maxs, i);

                    destination.collBounds.midPoint.v[i] = midPoint;
                    destination.collBounds.halfSize.v[i] = halfSize;
                }
            }
            else
            {
                for (auto i = 0; i < 3; i++)
                {
                    const auto midPoint = source.collBounds.midPoint.v[i];
                    const auto halfSize = source.collBounds.halfSize.v[i];
                    if (!std::isfinite(midPoint) || !std::isfinite(halfSize) || halfSize < 0.0f)
                        return std::format("its collision bounds around {} with half size {} on axis {} are not a box", midPoint, halfSize, i);

                    const auto mins = midPoint - halfSize;
                    const auto maxs = midPoint + halfSize;
                    if (!std::isfinite(mins) || !std::isfinite(maxs) || (mins + maxs) * 0.5f != midPoint || maxs - midPoint != halfSize)
                        return std::format(
                            "its collision bounds around {} with half size {} on axis {} have no exact minimum and maximum", midPoint, halfSize, i);

                    destination.collMins[i] = mins;
                    destination.collMaxs[i] = maxs;
                }
            }

            return std::nullopt;
        }

        static const auto* SourceTrail(const SourceElem_t& source)
        {
            if constexpr (requires { source.trailDef; })
                return source.trailDef;
            else
                return static_cast<int>(static_cast<unsigned char>(source.elemType)) == IW4::FX_ELEM_TYPE_TRAIL ? source.extended.trailDef : nullptr;
        }

        std::optional<std::string> ConvertTrail(const SourceElem_t& source, DestinationElem_t& destination, const FxElemKind kind)
        {
            if constexpr (requires { source.extended; })
            {
                if (kind != FxElemKind::TRAIL && kind != FxElemKind::SPARK_FOUNTAIN && source.extended.unknownDef)
                    return "it has extended data its element type doesn't use";
            }

            const auto* trail = SourceTrail(source);
            typename Direction_t::DestinationTrail_t* converted = nullptr;
            if (kind != FxElemKind::TRAIL)
            {
                if constexpr (requires { source.trailDef; })
                {
                    if (trail)
                        return "it has a trail definition but isn't a trail";
                }
            }
            else
            {
                if (!trail)
                    return "it is a trail without a trail definition";
                if (trail->vertCount <= 0 || trail->indCount <= 0 || !trail->verts || !trail->inds)
                    return std::format("its trail has {} vertices and {} indices", trail->vertCount, trail->indCount);
                if (trail->indCount % 2 != 0)
                    return std::format("its trail has {} indices, which don't make segments", trail->indCount);
                for (auto i = 0; i < trail->indCount; i++)
                {
                    if (trail->inds[i] >= trail->vertCount)
                        return std::format("trail index {} names vertex {} of {}", i, trail->inds[i], trail->vertCount);
                }
                if (trail->repeatDist <= 0)
                    return std::format("its trail repeats every {} units, which the IW3 effect loader refuses", trail->repeatDist);

                converted = m_memory.template Alloc<typename Direction_t::DestinationTrail_t>();
                converted->scrollTimeMsec = trail->scrollTimeMsec;
                converted->repeatDist = trail->repeatDist;
                if constexpr (requires { trail->splitDist; })
                {
                    if (trail->splitDist <= 0)
                        return std::format("its trail splits every {} units, which the IW3 effect loader refuses", trail->splitDist);
                    converted->invSplitDist = static_cast<float>(1.0 / static_cast<double>(trail->splitDist));
                    converted->invSplitArcDist = 0.0f;
                    converted->invSplitTime = 0.0f;
                }
                else
                {
                    if (trail->invSplitArcDist != 0.0f || trail->invSplitTime != 0.0f)
                        return std::format(
                            "its trail also splits by arc ({}) or time ({}), which IW3 trails can't", trail->invSplitArcDist, trail->invSplitTime);
                    const auto splitDist = InverseSplitDistance(trail->invSplitDist);
                    if (!splitDist)
                        return splitDist.error();
                    converted->splitDist = *splitDist;
                }

                auto* verts = m_memory.template Alloc<typename Direction_t::DestinationTrailVertex_t>(static_cast<std::size_t>(trail->vertCount));
                for (auto i = 0; i < trail->vertCount; i++)
                {
                    const auto& vertex = trail->verts[i];
                    if (!std::isfinite(vertex.pos[0]) || !std::isfinite(vertex.pos[1]) || !std::isfinite(vertex.normal[0]) || !std::isfinite(vertex.normal[1])
                        || !std::isfinite(vertex.texCoord))
                        return std::format("trail vertex {} is not finite", i);
                    verts[i].pos[0] = vertex.pos[0];
                    verts[i].pos[1] = vertex.pos[1];
                    verts[i].normal[0] = vertex.normal[0];
                    verts[i].normal[1] = vertex.normal[1];
                    verts[i].texCoord = vertex.texCoord;
                }
                auto* inds = m_memory.template Alloc<std::uint16_t>(static_cast<std::size_t>(trail->indCount));
                std::memcpy(inds, trail->inds, static_cast<std::size_t>(trail->indCount) * sizeof(std::uint16_t));

                converted->vertCount = trail->vertCount;
                converted->verts = verts;
                converted->indCount = trail->indCount;
                converted->inds = inds;
            }

            if constexpr (requires { destination.trailDef; })
                destination.trailDef = converted;
            else
                destination.extended.trailDef = converted;

            return std::nullopt;
        }

        static std::optional<std::string> ConvertDecalFade(const SourceElem_t& source, DestinationElem_t& destination, [[maybe_unused]] const FxElemKind kind)
        {
            if constexpr (requires { source.fadeInfo; })
            {
                if (source.fadeInfo != 0)
                    return std::format("its decal fades in over {} eighths of a second, which IW3 marks can't", static_cast<unsigned char>(source.fadeInfo));
            }
            if constexpr (requires { destination.fadeInfo; })
                destination.fadeInfo = 0;

            return std::nullopt;
        }

        std::expected<const char*, std::string> PortEffectReference(const char* sourceName)
        {
            if (!sourceName)
                return nullptr;

            const auto name = StripReferencePrefix(sourceName);
            auto ported =
                m_conversion.template PortNamedDependency<typename Direction_t::SourceFx_t, typename Direction_t::DestinationFx_t>(name, m_registration);
            if (!ported)
                return std::unexpected(std::format(R"("{}" can't be ported: {})", name, ported.error()));

            return m_memory.Dup(ported->c_str());
        }

        std::expected<typename Direction_t::DestinationMaterial_t::Type*, std::string>
            PortMaterial(const typename Direction_t::SourceMaterial_t::Type* material)
        {
            auto ported = m_conversion.template PortIsolatedDependency<typename Direction_t::SourceMaterial_t, typename Direction_t::DestinationMaterial_t>(
                material,
                IsolationRule{
                    .m_max_name_length = 63u, .m_kept_prefixes = {"m/", "mc/", "w/", "wc/"}
            },
                m_registration);
            if (!ported)
                return std::unexpected(
                    std::format(R"(its material "{}" can't be ported: {})", material && material->info.name ? material->info.name : "", ported.error()));

            return *ported;
        }

        std::optional<std::string> ConvertVisuals(const SourceElem_t& source, DestinationElem_t& destination, const FxElemKind kind)
        {
            const auto count = static_cast<int>(source.visualCount);
            if (count < 0)
                return std::format("it has {} visuals", count);
            destination.visualCount = source.visualCount;
            destination.visuals.instance.anonymous = nullptr;
            if (count == 0)
                return std::nullopt;

            if (kind == FxElemKind::DECAL)
            {
                if (!source.visuals.markArray)
                    return std::format("it is a decal with {} visuals but no mark array", count);

                auto* marks = m_memory.template Alloc<typename Direction_t::DestinationMarkVisuals_t>(static_cast<std::size_t>(count));
                for (auto v = 0; v < count; v++)
                {
                    for (auto m = 0; m < 2; m++)
                    {
                        const auto* material = source.visuals.markArray[v].materials[m];
                        if (!material)
                            return std::format("decal visual {} has no {} mark material", v, m == 0 ? "model" : "world");
                        auto ported = PortMaterial(material);
                        if (!ported)
                            return std::format("decal visual {}: {}", v, ported.error());
                        marks[v].materials[m] = *ported;
                    }
                }
                destination.visuals.markArray = marks;
                return std::nullopt;
            }

            if (count > 1 && !source.visuals.array)
                return std::format("it has {} visuals but no visual array", count);

            auto* visuals = count > 1 ? m_memory.template Alloc<typename Direction_t::DestinationVisuals_t>(static_cast<std::size_t>(count))
                                      : &destination.visuals.instance;
            for (auto v = 0; v < count; v++)
            {
                const auto& visual = count > 1 ? source.visuals.array[v] : source.visuals.instance;
                auto& converted = visuals[count > 1 ? v : 0];
                if (auto error = ConvertVisual(visual, converted, kind))
                    return std::format("visual {}: {}", v, *error);
            }
            if (count > 1)
                destination.visuals.array = visuals;

            return std::nullopt;
        }

        template<typename SourceVisual_t>
        std::optional<std::string> ConvertVisual(const SourceVisual_t& visual, typename Direction_t::DestinationVisuals_t& converted, const FxElemKind kind)
        {
            switch (kind)
            {
            case FxElemKind::SPRITE_BILLBOARD:
            case FxElemKind::SPRITE_ORIENTED:
            case FxElemKind::TAIL:
            case FxElemKind::TRAIL:
            case FxElemKind::CLOUD:
            {
                if (!visual.material)
                    return "it has no material";
                auto ported = PortMaterial(visual.material);
                if (!ported)
                    return ported.error();
                converted.material = *ported;
                return std::nullopt;
            }

            case FxElemKind::MODEL:
            {
                if (!visual.model)
                    return "it has no model";
                auto ported = m_conversion.template PortIsolatedDependency<typename Direction_t::SourceXModel_t, typename Direction_t::DestinationXModel_t>(
                    visual.model, IsolationRule{.m_max_name_length = 63u, .m_kept_prefixes = {}}, m_registration);
                if (!ported)
                    return std::format(R"(its model "{}" can't be ported: {})", visual.model->name ? visual.model->name : "", ported.error());
                converted.model = *ported;
                return std::nullopt;
            }

            case FxElemKind::RUNNER:
            {
                if (!visual.effectDef.name)
                    return "it runs no effect";
                auto ported = PortEffectReference(visual.effectDef.name);
                if (!ported)
                    return std::format("its effect {}", ported.error());
                converted.effectDef.name = *ported;
                return std::nullopt;
            }

            case FxElemKind::SOUND:
            {
                if (!visual.soundName)
                    return "it plays no sound";
                auto ported = m_conversion.template PortNamedDependency<typename Direction_t::SourceSound_t, typename Direction_t::DestinationSound_t>(
                    visual.soundName, m_registration);
                if (!ported)
                    return std::format(R"(its sound "{}" can't be ported: {})", visual.soundName, ported.error());
                converted.soundName = m_memory.Dup(ported->c_str());
                return std::nullopt;
            }

            case FxElemKind::OMNI_LIGHT:
            case FxElemKind::SPOT_LIGHT:
                if (visual.anonymous)
                    return "it is a light with a visual, which neither engine draws";
                converted.anonymous = nullptr;
                return std::nullopt;

            default:
                return std::format("its {} visuals are not converted", FxElemKindName(kind));
            }
        }

        static std::size_t TotalSize(const DestinationEffect_t& effect)
        {
            const auto& sizes = Direction_t::DESTINATION_SIZES;
            auto size = sizes.m_effect + std::strlen(effect.name) + 1u;
            const auto count = effect.elemDefCountLooping + effect.elemDefCountOneShot + effect.elemDefCountEmission;
            for (auto i = 0; i < count; i++)
            {
                const auto& elem = effect.elemDefs[i];
                size += sizes.m_elem;
                if (elem.velSamples)
                    size += sizes.m_vel_sample * (static_cast<std::size_t>(elem.velIntervalCount) + 1u);
                if (elem.visSamples)
                    size += sizes.m_vis_sample * (static_cast<std::size_t>(elem.visStateIntervalCount) + 1u);

                const auto kind = FxElemKindOf(Direction_t::DESTINATION_GAME, static_cast<int>(static_cast<unsigned char>(elem.elemType)));
                const auto visualCount = static_cast<std::size_t>(elem.visualCount);
                if (kind == FxElemKind::DECAL)
                    size += sizes.m_mark_visuals * visualCount;
                else if (visualCount > 1u)
                    size += sizes.m_visuals * visualCount;

                const typename Direction_t::DestinationTrail_t* trail;
                if constexpr (requires { elem.trailDef; })
                    trail = elem.trailDef;
                else
                    trail = kind == FxElemKind::TRAIL ? elem.extended.trailDef : nullptr;
                if (trail)
                    size += sizes.m_trail + static_cast<std::size_t>(trail->indCount) * (sizes.m_trail_vertex + sizeof(std::uint16_t));
            }

            return size;
        }

        ConversionContext& m_conversion;
        AssetRegistration<typename Direction_t::DestinationFx_t>& m_registration;
        MemoryManager& m_memory;
    };

    template<typename Direction_t> class FxStockComparison
    {
        using Effect_t = typename Direction_t::DestinationEffect_t;
        using Elem_t = typename Direction_t::DestinationElem_t;
        using Material_t = typename Direction_t::DestinationMaterialStruct_t;
        using Image_t = typename Direction_t::DestinationImageStruct_t;

    public:
        FxStockComparison(const AssetLookup& converted, const AssetLookup& stock)
            : m_converted(converted),
              m_stock(stock)
        {
        }

        [[nodiscard]] const std::optional<std::string>& Undecided() const
        {
            return m_inconclusive;
        }

        std::optional<std::string> CompareEffects(const Effect_t& converted, const Effect_t& stock)
        {
            if (!m_compared.emplace(&converted, &stock).second)
                return std::nullopt;

            if (converted.elemDefCountLooping != stock.elemDefCountLooping || converted.elemDefCountOneShot != stock.elemDefCountOneShot
                || converted.elemDefCountEmission != stock.elemDefCountEmission)
                return std::format("its partitions {}/{}/{} are not the stock's {}/{}/{}",
                                   converted.elemDefCountLooping,
                                   converted.elemDefCountOneShot,
                                   converted.elemDefCountEmission,
                                   stock.elemDefCountLooping,
                                   stock.elemDefCountOneShot,
                                   stock.elemDefCountEmission);
            if (converted.flags != stock.flags || converted.msecLoopingLife != stock.msecLoopingLife)
                return "its flags or looping life differ";

            const auto count = converted.elemDefCountLooping + converted.elemDefCountOneShot + converted.elemDefCountEmission;
            if (count > 0 && (!converted.elemDefs || !stock.elemDefs))
                return "an element array is missing";
            for (auto i = 0; i < count; i++)
            {
                if (auto error = CompareElems(converted.elemDefs[i], stock.elemDefs[i]))
                    return std::format("element {}: {}", i, *error);
            }

            return std::nullopt;
        }

    private:
        template<typename T> static bool SameArray(const T* first, const T* second, const std::size_t count)
        {
            if (!first || !second)
                return first == second;
            return std::memcmp(first, second, count * sizeof(T)) == 0;
        }

        template<typename Sample_t>
        static std::optional<std::string> CompareSamples(const Sample_t* converted, const Sample_t* stock, const std::size_t count, const char* kind)
        {
            if (!converted || !stock)
                return converted == stock ? std::nullopt : std::optional<std::string>(std::format("its {} samples are missing", kind));
            static_assert(sizeof(Sample_t) % sizeof(float) == 0);
            constexpr auto values = sizeof(Sample_t) / sizeof(float);
            for (auto i = 0uz; i < count; i++)
            {
                std::array<float, values> first;
                std::array<float, values> second;
                std::memcpy(first.data(), &converted[i], sizeof(Sample_t));
                std::memcpy(second.data(), &stock[i], sizeof(Sample_t));
                for (auto v = 0uz; v < values; v++)
                {
                    if (std::memcmp(&first[v], &second[v], sizeof(float)) != 0)
                        return std::format("its {} sample {} differs in value {}: {} against the stock's {}", kind, i, v, first[v], second[v]);
                }
            }
            return std::nullopt;
        }

        std::optional<std::string> CompareElems(const Elem_t& converted, const Elem_t& stock)
        {
            if (std::memcmp(&converted, &stock, offsetof(Elem_t, elemType)) != 0)
            {
                auto offset = 0uz;
                while (reinterpret_cast<const unsigned char*>(&converted)[offset] == reinterpret_cast<const unsigned char*>(&stock)[offset])
                    offset++;
                offset -= offset % 4u;
                std::uint32_t first;
                std::uint32_t second;
                std::memcpy(&first, reinterpret_cast<const unsigned char*>(&converted) + offset, sizeof(first));
                std::memcpy(&second, reinterpret_cast<const unsigned char*>(&stock) + offset, sizeof(second));
                return std::format("its spawning, ranges or atlas differ at byte {}: {:#x} against the stock's {:#x}", offset, first, second);
            }
            if (converted.elemType != stock.elemType || converted.visualCount != stock.visualCount || converted.velIntervalCount != stock.velIntervalCount
                || converted.visStateIntervalCount != stock.visStateIntervalCount)
                return "its type, visual count or sample counts differ";
            if (auto error = CompareSamples(converted.velSamples, stock.velSamples, static_cast<std::size_t>(converted.velIntervalCount) + 1u, "velocity"))
                return error;
            if (auto error =
                    CompareSamples(converted.visSamples, stock.visSamples, static_cast<std::size_t>(converted.visStateIntervalCount) + 1u, "visual state"))
                return error;
            if constexpr (requires { converted.collMins; })
            {
                if (std::memcmp(converted.collMins, stock.collMins, sizeof(converted.collMins)) != 0
                    || std::memcmp(converted.collMaxs, stock.collMaxs, sizeof(converted.collMaxs)) != 0)
                    return "its collision bounds differ";
            }
            else
            {
                if (std::memcmp(&converted.collBounds, &stock.collBounds, sizeof(converted.collBounds)) != 0)
                    return "its collision bounds differ";
                if (converted.fadeInfo != stock.fadeInfo)
                    return "its decal fade-in differs";
            }
            if (std::memcmp(&converted.emitDist, &stock.emitDist, sizeof(converted.emitDist)) != 0
                || std::memcmp(&converted.emitDistVariance, &stock.emitDistVariance, sizeof(converted.emitDistVariance)) != 0
                || converted.sortOrder != stock.sortOrder || converted.lightingFrac != stock.lightingFrac || converted.useItemClip != stock.useItemClip)
                return "its emission distance, sort order, lighting fraction or item clip differ";

            const auto kind = FxElemKindOf(Direction_t::DESTINATION_GAME, static_cast<int>(static_cast<unsigned char>(converted.elemType)));
            if (!kind)
                return "its element type is unknown";
            if (auto error = CompareTrails(converted, stock, *kind))
                return error;

            const std::array references{
                std::make_pair(converted.effectOnImpact.name, stock.effectOnImpact.name),
                std::make_pair(converted.effectOnDeath.name, stock.effectOnDeath.name),
                std::make_pair(converted.effectEmitted.name, stock.effectEmitted.name),
            };
            for (const auto& [first, second] : references)
            {
                if (auto error = CompareReference(first, second))
                    return error;
            }

            return CompareVisuals(converted, stock, *kind);
        }

        std::optional<std::string> CompareTrails(const Elem_t& converted, const Elem_t& stock, const FxElemKind kind)
        {
            if (kind != FxElemKind::TRAIL)
                return std::nullopt;
            const typename Direction_t::DestinationTrail_t* first;
            const typename Direction_t::DestinationTrail_t* second;
            if constexpr (requires { converted.trailDef; })
            {
                first = converted.trailDef;
                second = stock.trailDef;
            }
            else
            {
                first = converted.extended.trailDef;
                second = stock.extended.trailDef;
            }
            if (!first || !second)
                return first == second ? std::nullopt : std::optional<std::string>("a trail definition is missing");
            if (std::memcmp(first, second, offsetof(typename Direction_t::DestinationTrail_t, verts)) != 0 || first->indCount != second->indCount
                || !SameArray(first->verts, second->verts, static_cast<std::size_t>(first->vertCount))
                || !SameArray(first->inds, second->inds, static_cast<std::size_t>(first->indCount)))
                return "its trail differs";
            return std::nullopt;
        }

        std::optional<std::string> CompareReference(const char* converted, const char* stock)
        {
            if (!converted || !stock)
                return converted == stock ? std::nullopt : std::optional<std::string>("it names an effect the other doesn't");

            const auto convertedName = StripReferencePrefix(converted);
            const auto stockName = StripReferencePrefix(stock);
            const auto* first = m_converted(Direction_t::DestinationFx_t::EnumEntry, convertedName);
            const auto* second = m_stock(Direction_t::DestinationFx_t::EnumEntry, stockName);
            if (!first || !second)
                return std::format(R"(its effect "{}" can't be resolved)", !first ? convertedName : stockName);
            if (first->IsReference())
            {
                if (XAssetInfoGeneric::NormalizeAssetName(convertedName) == XAssetInfoGeneric::NormalizeAssetName(stockName))
                    return std::nullopt;
                return std::format(R"(its effect "{}" is not the stock's "{}")", convertedName, stockName);
            }
            if (second->IsReference())
                return std::format(R"(the stock effect "{}" is only a reference)", stockName);

            if (auto error = CompareEffects(*static_cast<const Effect_t*>(first->m_ptr), *static_cast<const Effect_t*>(second->m_ptr)))
                return std::format(R"(its effect "{}": {})", stockName, *error);
            return std::nullopt;
        }

        std::optional<std::string> CompareImage(const Image_t* converted, const Image_t* stock)
        {
            if (!converted || !stock || !converted->name || !stock->name)
                return converted == stock ? std::nullopt : std::optional<std::string>("an image is missing");
            const auto convertedName = StripReferencePrefix(converted->name);
            const auto stockName = StripReferencePrefix(stock->name);
            const auto* info = m_converted(Direction_t::DestinationImage_t::EnumEntry, convertedName);
            if (info && info->IsReference() && XAssetInfoGeneric::NormalizeAssetName(convertedName) == XAssetInfoGeneric::NormalizeAssetName(stockName))
                return std::nullopt;
            return Inconclusive(std::format(R"(its image "{}" is not verified as the stock's "{}")", convertedName, stockName));
        }

        std::optional<std::string> CompareMaterial(const Material_t* converted, const Material_t* stock)
        {
            if (!converted || !stock)
                return converted == stock ? std::nullopt : std::optional<std::string>("a material is missing");
            const auto stockName = stock->info.name ? StripReferencePrefix(stock->info.name) : std::string();
            const auto differs = [&stockName](const char* what)
            {
                return std::format(R"(its material differs from the stock's "{}" in its {})", stockName, what);
            };

            if (!converted->techniqueSet || !stock->techniqueSet || !converted->techniqueSet->name || !stock->techniqueSet->name
                || StripReferencePrefix(converted->techniqueSet->name) != StripReferencePrefix(stock->techniqueSet->name))
                return differs("technique set");
            if (converted->info.gameFlags != stock->info.gameFlags || converted->info.sortKey != stock->info.sortKey
                || converted->info.textureAtlasRowCount != stock->info.textureAtlasRowCount
                || converted->info.textureAtlasColumnCount != stock->info.textureAtlasColumnCount
                || converted->info.surfaceTypeBits != stock->info.surfaceTypeBits)
                return differs("game flags, sort key, atlas or surface type");
            if (std::memcmp(converted->stateBitsEntry, stock->stateBitsEntry, sizeof(converted->stateBitsEntry)) != 0
                || converted->stateBitsCount != stock->stateBitsCount || converted->stateFlags != stock->stateFlags
                || converted->cameraRegion != stock->cameraRegion || !SameArray(converted->stateBitsTable, stock->stateBitsTable, converted->stateBitsCount))
                return differs("render states");
            if (converted->constantCount != stock->constantCount || !SameArray(converted->constantTable, stock->constantTable, converted->constantCount))
                return differs("constants");
            if (converted->textureCount != stock->textureCount || (converted->textureCount > 0 && (!converted->textureTable || !stock->textureTable)))
                return differs("textures");
            for (auto i = 0u; i < converted->textureCount; i++)
            {
                const auto& first = converted->textureTable[i];
                const auto& second = stock->textureTable[i];
                if (first.nameHash != second.nameHash || first.nameStart != second.nameStart || first.nameEnd != second.nameEnd
                    || std::memcmp(&first.samplerState, &second.samplerState, sizeof(first.samplerState)) != 0 || first.semantic != second.semantic)
                    return differs("textures");
                if (first.semantic == 0xB)
                    return differs("water texture, which isn't compared");
                if (auto error = CompareImage(first.u.image, second.u.image))
                    return std::format(R"(its material "{}": {})", stockName, *error);
            }

            return std::nullopt;
        }

        template<typename Visual_t> std::optional<std::string> CompareVisual(const Visual_t& converted, const Visual_t& stock, const FxElemKind kind)
        {
            switch (kind)
            {
            case FxElemKind::SPRITE_BILLBOARD:
            case FxElemKind::SPRITE_ORIENTED:
            case FxElemKind::TAIL:
            case FxElemKind::TRAIL:
            case FxElemKind::CLOUD:
                return CompareMaterial(converted.material, stock.material);
            case FxElemKind::RUNNER:
                return CompareReference(converted.effectDef.name, stock.effectDef.name);
            case FxElemKind::OMNI_LIGHT:
            case FxElemKind::SPOT_LIGHT:
                return converted.anonymous == stock.anonymous ? std::nullopt : std::optional<std::string>("a light has a visual");
            case FxElemKind::MODEL:
                return Inconclusive("the equivalence of its model to the stock's is not established");
            case FxElemKind::SOUND:
                return Inconclusive("the equivalence of its sound alias to the stock's is not established");
            default:
                return std::format("its {} visuals are not compared", FxElemKindName(kind));
            }
        }

        std::optional<std::string> CompareVisuals(const Elem_t& converted, const Elem_t& stock, const FxElemKind kind)
        {
            const auto count = static_cast<int>(converted.visualCount);
            if (count <= 0)
                return std::nullopt;
            if (kind == FxElemKind::DECAL)
            {
                if (!converted.visuals.markArray || !stock.visuals.markArray)
                    return "a mark array is missing";
                for (auto v = 0; v < count; v++)
                {
                    for (auto m = 0; m < 2; m++)
                    {
                        if (auto error = CompareMaterial(converted.visuals.markArray[v].materials[m], stock.visuals.markArray[v].materials[m]))
                            return std::format("decal visual {}: {}", v, *error);
                    }
                }
                return std::nullopt;
            }
            if (count > 1 && (!converted.visuals.array || !stock.visuals.array))
                return "a visual array is missing";
            for (auto v = 0; v < count; v++)
            {
                const auto& first = count > 1 ? converted.visuals.array[v] : converted.visuals.instance;
                const auto& second = count > 1 ? stock.visuals.array[v] : stock.visuals.instance;
                if (auto error = CompareVisual(first, second, kind))
                    return std::format("visual {}: {}", v, *error);
            }
            return std::nullopt;
        }

        const AssetLookup& m_converted;
        const AssetLookup& m_stock;

        std::optional<std::string> Inconclusive(std::string reason)
        {
            if (!m_inconclusive)
                m_inconclusive = std::move(reason);
            return std::nullopt;
        }

        std::set<std::pair<const Effect_t*, const Effect_t*>> m_compared;
        std::optional<std::string> m_inconclusive;
    };

    template<typename Direction_t>
    std::optional<std::string> CompareFxWithStock(const XAssetInfoGeneric& converted,
                                                  const AssetLookup& convertedLookup,
                                                  const XAssetInfoGeneric& stock,
                                                  const AssetLookup& stockLookup)
    {
        using Effect_t = typename Direction_t::DestinationEffect_t;
        if (stock.IsReference() || !stock.m_ptr || !converted.m_ptr)
            return "the stock effect is only a reference";
        FxStockComparison<Direction_t> comparison(convertedLookup, stockLookup);
        if (auto difference = comparison.CompareEffects(*static_cast<const Effect_t*>(converted.m_ptr), *static_cast<const Effect_t*>(stock.m_ptr)))
            return difference;
        return comparison.Undecided();
    }
} // namespace porting::iw3_iw4
