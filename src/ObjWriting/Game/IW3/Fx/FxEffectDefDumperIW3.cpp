#include "FxEffectDefDumperIW3.h"

#include "FX/FxCommon.h"
#include "Game/IW3/Fx/EfxIW3.h"
#include "Pool/GlobalAssetPool.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <format>
#include <optional>
#include <sstream>
#include <string_view>

using namespace IW3;

namespace
{
    constexpr double DEG_TO_RAD = 0.01745329238474369;
    constexpr double DEG_PER_SEC_TO_RAD_PER_MSEC = 1.7453292457503267e-05;
    constexpr double GRAVITY_SCALE = 0.009999999776482582;
    constexpr uint32_t DERIVED_FLAGS = 0x1000000u | 0x2000000u | 0x4000000u;

    float F(const double value)
    {
        return static_cast<float>(value);
    }

    bool Same(const float a, const float b)
    {
        return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b);
    }

    bool NonZero(const float value)
    {
        return std::bit_cast<uint32_t>(value) != 0u;
    }

    std::string AssetName(const char* name)
    {
        if (!name)
            return "";

        return name[0] == ',' ? name + 1 : name;
    }

    template<typename Forward> std::optional<float> Invert(const float target, const double guess, Forward forward)
    {
        auto candidate = F(guess);
        if (Same(forward(candidate), target))
            return candidate;

        for (const auto zero : {0.0f, -0.0f})
        {
            if (Same(forward(zero), target))
                return zero;
        }

        auto up = candidate;
        auto down = candidate;
        for (auto i = 0; i < 64; i++)
        {
            up = std::nextafter(up, INFINITY);
            if (Same(forward(up), target))
                return up;

            down = std::nextafter(down, -INFINITY);
            if (Same(forward(down), target))
                return down;
        }

        return std::nullopt;
    }

    float InvertScaled(const float target, const double scale)
    {
        if (!NonZero(target))
            return target;

        return Invert(target,
                      target / scale,
                      [scale](const float value)
                      {
                          return F(value * scale);
                      })
            .value_or(F(target / scale));
    }

    FxFloatRange InvertScaled(const FxFloatRange& range, const double scale)
    {
        return {InvertScaled(range.base, scale), InvertScaled(range.amplitude, scale)};
    }

    std::optional<float> TryInvertDifference(const float difference, const float base)
    {
        return Invert(difference,
                      static_cast<double>(difference) + base,
                      [base](const float value)
                      {
                          return F(static_cast<double>(value) - base);
                      });
    }

    float InvertDifference(const float difference, const float base)
    {
        return TryInvertDifference(difference, base).value_or(F(static_cast<double>(difference) + base));
    }

    float PowerOfTwoAtLeast(const float value)
    {
        int exponent;
        const auto mantissa = std::frexp(value, &exponent);
        return mantissa == 0.5f ? value : std::ldexp(1.0f, exponent);
    }

    float SampleTime(const int index, const int intervals)
    {
        return F(static_cast<double>(index) / static_cast<double>(intervals));
    }

    void FillCurve(efx::Curve& curve, const std::vector<float>& values, const int dimensions = 1)
    {
        const auto keyCount = values.size() / static_cast<size_t>(dimensions);
        const auto intervals = static_cast<int>(keyCount) - 1;
        curve.dimensions = dimensions;
        curve.keys.clear();
        for (auto i = 0uz; i < keyCount; i++)
        {
            curve.keys.emplace_back(SampleTime(static_cast<int>(i), intervals));
            for (auto j = 0; j < dimensions; j++)
                curve.keys.emplace_back(values[i * static_cast<size_t>(dimensions) + static_cast<size_t>(j)]);
        }
    }

    void ZeroCurve(efx::Curve& curve, const int intervals, const int dimensions = 1)
    {
        FillCurve(curve, std::vector<float>(static_cast<size_t>((intervals + 1) * dimensions), 0.0f), dimensions);
    }

    void ZigZagCurve(efx::Curve& curve, const int intervals, const float high)
    {
        std::vector<float> values;
        for (auto i = 0; i <= intervals; i++)
            values.emplace_back(i % 2 ? high : 0.0f);
        FillCurve(curve, values);
    }

    void ZigZagSigned(efx::Curve& curve, const float high)
    {
        const auto keyCount = curve.keys.size() / 2;
        for (auto i = 0uz; i < keyCount; i++)
        {
            auto& value = curve.keys[i * 2 + 1];
            const auto magnitude = i % 2 ? high : high * 0.5f;
            value = std::signbit(value) ? -magnitude : magnitude;
        }
    }

    float Clamp(const float value, const float min, const float max)
    {
        const auto clamped = F(static_cast<double>(value) - max) >= 0.0f ? max : value;
        return F(static_cast<double>(min) - value) >= 0.0f ? min : clamped;
    }

    struct Target
    {
        std::vector<float> base;
        std::vector<float> random;
        bool hasRandom = false;
    };

    std::optional<float> SolveValue(const float target, const float multiplier, const float min, const float max)
    {
        const auto found = Invert(target,
                                  static_cast<double>(target) / multiplier,
                                  [multiplier](const float value)
                                  {
                                      return F(static_cast<double>(value) * multiplier);
                                  });
        if (!found || !Same(Clamp(*found, min, max), *found))
            return std::nullopt;

        return found;
    }

    void FillSignedCurve(efx::Curve& curve, const std::vector<float>& values, const bool tiny)
    {
        const auto intervals = static_cast<int>(values.size()) - 1;
        curve.dimensions = 1;
        curve.keys.clear();
        for (auto i = 0; i <= intervals; i++)
        {
            const auto time = SampleTime(i, intervals);
            const auto negativeZero = std::signbit(values[i]) && values[i] == 0.0f;
            curve.keys.emplace_back(time);
            curve.keys.emplace_back(tiny && negativeZero ? -FLT_TRUE_MIN : values[i]);

            if (!tiny && i < intervals && negativeZero && !(values[i + 1] < 0.0f))
            {
                curve.keys.emplace_back(F((static_cast<double>(time) + SampleTime(i + 1, intervals)) * 0.5));
                curve.keys.emplace_back(-FLT_MIN);
            }
        }
    }

    bool CheckCurve(const efx::Curve& curve, const std::vector<float>& targets, const float multiplier)
    {
        const auto intervals = static_cast<int>(targets.size()) - 1;
        for (auto i = 0; i <= intervals; i++)
        {
            const auto value = F(static_cast<double>(efx::SampleCurve(curve, SampleTime(i, intervals))) * multiplier);
            if (!Same(value, targets[i]))
                return false;
        }

        return true;
    }

    bool CurvesFor(const std::vector<float>& targets, const float multiplier, const float min, const float max, efx::Curve& curve)
    {
        std::vector<float> values;
        for (const auto target : targets)
        {
            const auto value = SolveValue(target, multiplier, min, max);
            if (!value)
                return false;
            values.emplace_back(*value);
        }

        for (const auto tiny : {true, false})
        {
            FillSignedCurve(curve, values, tiny);
            if (CheckCurve(curve, targets, multiplier))
                return true;
        }

        return false;
    }

    template<typename MultiplierOf, typename ScaleFor>
    bool SolveGraph(
        efx::Graph& graph, const Target& target, const int intervals, const float min, const float max, MultiplierOf multiplierOf, ScaleFor scaleFor, const float shrink = 1.0f)
    {
        auto magnitude = 0.0f;
        auto negative = false;
        auto allZero = true;
        for (auto i = 0uz; i < target.base.size(); i++)
        {
            magnitude = std::max(magnitude, std::fabs(target.base[i]));
            negative = negative || target.base[i] < 0.0f;
            allZero = allZero && !NonZero(target.base[i]);
            if (target.hasRandom)
            {
                magnitude = std::max(magnitude, std::fabs(target.random[i]));
                negative = negative || target.random[i] < 0.0f;
                allZero = allZero && !NonZero(target.random[i]);
            }
        }

        if (allZero)
        {
            graph.scale = 0.0f;
            ZeroCurve(graph.curves[0], intervals);
            ZeroCurve(graph.curves[1], intervals);
            return true;
        }

        if (magnitude == 0.0f)
        {
            for (const auto zero : {0.0f, -0.0f})
            {
                const auto scale = scaleFor(zero);
                const auto multiplier = multiplierOf(scale);
                if (multiplier != 0.0f)
                    continue;

                const auto signedValue = [multiplier, min, max](const float wanted)
                {
                    return std::signbit(wanted) != std::signbit(multiplier) ? (min < 0.0f ? min : -0.0f) : max;
                };

                std::vector<float> base;
                std::vector<float> random;
                for (auto i = 0uz; i < target.base.size(); i++)
                {
                    base.emplace_back(signedValue(target.base[i]));
                    if (target.hasRandom)
                        random.emplace_back(signedValue(target.random[i]));
                }

                efx::Graph candidate;
                candidate.scale = scale;
                FillCurve(candidate.curves[0], base);
                if (target.hasRandom)
                    FillCurve(candidate.curves[1], random);
                else
                    ZeroCurve(candidate.curves[1], intervals);

                if (!CheckCurve(candidate.curves[0], target.base, multiplier) || (target.hasRandom && !CheckCurve(candidate.curves[1], target.random, multiplier)))
                    continue;

                graph = std::move(candidate);
                return true;
            }
        }

        const auto limit = std::max(std::fabs(min), std::fabs(max));
        const auto need = magnitude == 0.0f ? 1.0f : F(static_cast<double>(magnitude) / limit);
        const auto power = PowerOfTwoAtLeast(need);

        std::vector<float> magnitudes;
        if (shrink < 1.0f)
        {
            auto shrunk = F(static_cast<double>(need) / shrink);
            for (auto i = 0; i < 32; i++)
            {
                magnitudes.emplace_back(shrunk);
                shrunk = std::nextafter(shrunk, INFINITY);
            }
        }
        magnitudes.emplace_back(need);
        auto probe = need;
        for (auto i = 0; i < 32; i++)
        {
            probe = std::nextafter(probe, INFINITY);
            magnitudes.emplace_back(probe);
        }
        magnitudes.emplace_back(power);
        magnitudes.emplace_back(F(power * 2.0));
        magnitudes.emplace_back(F(power * 4.0));

        std::vector<float> signs;
        if (min >= 0.0f)
            signs.emplace_back(negative ? -1.0f : 1.0f);
        else
        {
            signs.emplace_back(1.0f);
            signs.emplace_back(-1.0f);
        }

        for (const auto sign : signs)
        {
            for (const auto candidateMagnitude : magnitudes)
            {
                const auto scale = scaleFor(sign * candidateMagnitude);
                const auto multiplier = multiplierOf(scale);
                if (multiplier == 0.0f)
                    continue;

                efx::Graph candidate;
                candidate.scale = scale;
                if (!CurvesFor(target.base, multiplier, min, max, candidate.curves[0]))
                    continue;
                if (target.hasRandom)
                {
                    if (!CurvesFor(target.random, multiplier, min, max, candidate.curves[1]))
                        continue;
                }
                else
                    ZeroCurve(candidate.curves[1], intervals);

                graph = std::move(candidate);
                return true;
            }
        }

        graph.scale = scaleFor(signs[0] * power);
        const auto multiplier = multiplierOf(graph.scale);
        std::vector<float> base;
        std::vector<float> random;
        for (auto i = 0uz; i < target.base.size(); i++)
        {
            base.emplace_back(Clamp(F(target.base[i] / multiplier), min, max));
            if (target.hasRandom)
                random.emplace_back(Clamp(F(target.random[i] / multiplier), min, max));
        }
        FillCurve(graph.curves[0], base);
        if (target.hasRandom)
            FillCurve(graph.curves[1], random);
        else
            ZeroCurve(graph.curves[1], intervals);
        return false;
    }

    struct Host
    {
        efx::Curve* curve = nullptr;
        float min = 0.0f;
        float max = 1.0f;
        std::vector<float> times;
        std::vector<float> values;
        std::vector<float> exact;
        std::vector<std::pair<float, float>> features;
    };

    double Line(const Host& host, const double time)
    {
        const auto intervals = static_cast<int>(host.times.size()) - 1;
        auto i = std::clamp(static_cast<int>(time * intervals), 0, intervals - 1);
        while (i > 0 && host.times[i] > time)
            i--;
        while (i + 1 < intervals && host.times[i + 1] < time)
            i++;

        const auto t0 = static_cast<double>(host.times[i]);
        const auto t1 = static_cast<double>(host.times[i + 1]);
        const auto v0 = static_cast<double>(host.values[i]);
        const auto v1 = static_cast<double>(host.values[i + 1]);
        return v0 + (time - t0) * (v1 - v0) / (t1 - t0);
    }

    void Apply(Host& host)
    {
        std::vector<std::pair<float, float>> keys;
        for (auto i = 0uz; i < host.times.size(); i++)
            keys.emplace_back(host.times[i], host.values[i]);
        keys.insert(keys.end(), host.features.begin(), host.features.end());
        std::ranges::sort(keys,
                          [](const std::pair<float, float>& a, const std::pair<float, float>& b)
                          {
                              return a.first < b.first;
                          });

        host.curve->keys.clear();
        for (const auto& [time, value] : keys)
        {
            host.curve->keys.emplace_back(time);
            host.curve->keys.emplace_back(value);
        }
    }

    bool Intact(const Host& host)
    {
        for (auto i = 1uz; i < host.curve->keys.size() / 2; i++)
        {
            if (!(host.curve->keys[(i - 1) * 2] < host.curve->keys[i * 2]))
                return false;
        }

        for (auto i = 0uz; i < host.times.size(); i++)
        {
            if (!Same(efx::SampleCurve(*host.curve, host.times[i]), host.exact[i]))
                return false;
        }

        return true;
    }

    float Error(const std::vector<const efx::Curve*>& curves, const int intervals)
    {
        auto error = 0.0f;
        for (const auto* curve : curves)
            error = std::max(error, efx::CurveErrorAt(*curve, intervals));

        return error;
    }

    std::vector<std::vector<std::pair<float, float>>> Shapes(const Host& host, const int target, const int intervals, const float height)
    {
        const auto epsilon = 1.0 / (static_cast<double>(intervals) * 256.0);
        std::vector<std::vector<std::pair<float, float>>> shapes;

        const auto spike = [&host, epsilon, height](const double time, const double sign)
        {
            std::vector<std::pair<float, float>> shape;
            for (const auto offset : {-1.0, 0.0, 1.0})
            {
                const auto at = time + offset * epsilon;
                const auto value = Line(host, at) + (offset == 0.0 ? sign * height : 0.0);
                shape.emplace_back(F(at), F(value));
            }
            return shape;
        };

        for (auto i = 0; i <= intervals; i++)
        {
            for (const auto side : {-2.0, 2.0})
            {
                const auto time = static_cast<double>(host.times[i]) + side * epsilon;
                if (time <= 0.0 || time >= 1.0)
                    continue;
                for (const auto sign : {1.0, -1.0})
                    shapes.emplace_back(spike(time, sign));
            }
        }

        for (auto s = 1; s < target; s++)
        {
            const auto point = static_cast<double>(s) / target;
            const auto grid = point * intervals;
            if (std::fabs(grid - std::round(grid)) * 256.0 < 4.0)
                continue;

            for (const auto sign : {1.0, -1.0})
            {
                std::vector<std::pair<float, float>> shape;
                shape.emplace_back(F(point - 2.0 * epsilon), F(Line(host, point - 2.0 * epsilon)));
                shape.emplace_back(F(point - epsilon), F(Line(host, point - epsilon) - sign * height));
                shape.emplace_back(F(point), F(Line(host, point) + sign * height));
                shape.emplace_back(F(point + epsilon), F(Line(host, point + epsilon)));
                shapes.emplace_back(std::move(shape));
            }
        }

        return shapes;
    }

    bool Fits(const Host& host, const std::vector<std::pair<float, float>>& shape, const double spacing)
    {
        for (const auto& [time, value] : shape)
        {
            if (!(value >= host.min && value <= host.max))
                return false;

            for (const auto sample : host.times)
            {
                if (std::fabs(static_cast<double>(time) - sample) < spacing * 0.5)
                    return false;
            }

            for (const auto& feature : host.features)
            {
                if (std::fabs(static_cast<double>(time) - feature.first) < spacing * 0.5)
                    return false;
            }
        }

        return true;
    }

    bool IsReference(const Material* material)
    {
        return material->info.name && material->info.name[0] == ',';
    }

    const Material* ResolveMaterial(const Material* material)
    {
        if (!material || !IsReference(material))
            return nullptr;

        const auto* pools = GameGlobalAssetPools::GetGlobalPoolsForGame(GameId::IW3);
        if (!pools)
            return nullptr;

        const auto* info = pools->GetAsset<AssetMaterial>(AssetName(material->info.name));
        if (!info || !info->Asset() || IsReference(info->Asset()))
            return nullptr;

        return info->Asset();
    }

    enum class VelocityMode
    {
        NORMAL,
        SWAPPED,
        BACK_COMPAT,
        SWAPPED_BACK_COMPAT,
        SPLIT,
        COUNT,
    };

    class Reconstructor
    {
    public:
        Reconstructor(const FxEffectDef& effect, std::vector<const FxEffectDef*> candidates)
            : m_effect(effect),
              m_candidates(std::move(candidates))
        {
        }

        efx::Effect Build(std::vector<std::string>& problems)
        {
            efx::Effect result;
            const auto count = m_effect.elemDefCountLooping + m_effect.elemDefCountOneShot;
            for (auto i = 0; i < count; i++)
            {
                const auto& def = m_effect.elemDefs[i];
                const auto looping = i < m_effect.elemDefCountLooping;

                std::optional<efx::Elem> first;
                std::vector<std::string> firstProblems;
                std::optional<efx::Elem> chosen;
                for (auto mode = 0; mode < static_cast<int>(VelocityMode::COUNT) && !chosen; mode++)
                {
                    m_velocityMode = static_cast<VelocityMode>(mode);
                    m_problems.clear();
                    auto elem = BuildElem(def, looping, i);
                    if (!m_applicable)
                        continue;

                    FixCounts(elem, def);
                    auto problem = Verify(elem, def);
                    if (problem.empty() && m_problems.empty())
                    {
                        chosen = std::move(elem);
                        break;
                    }

                    auto problems = m_problems;
                    if (!problem.empty())
                        problems.emplace_back(std::format("[mode {}] {}", mode, problem));
                    if (!first || problems.size() < firstProblems.size())
                    {
                        first = std::move(elem);
                        firstProblems = std::move(problems);
                    }
                }

                if (!chosen)
                {
                    chosen = std::move(first);
                    for (const auto& problem : firstProblems)
                        problems.emplace_back(std::format("element {}: {}", i, problem));
                }

                result.elems.emplace_back(std::move(*chosen));
            }

            AssignEmissions(result, problems);
            return result;
        }

        static bool SameEmitted(const FxElemDef& copy, const FxElemDef& source)
        {
            auto a = copy;
            auto b = source;
            if ((b.flags & 0xC0) == 0x40)
                b.flags &= ~0xC0;

            const auto decal = static_cast<unsigned char>(a.elemType) == FX_ELEM_TYPE_DECAL;
            const auto array = static_cast<unsigned char>(a.visualCount) > 1;
            for (auto* d : {&a, &b})
            {
                d->velSamples = nullptr;
                d->visSamples = nullptr;
                d->effectOnImpact.name = nullptr;
                d->effectOnDeath.name = nullptr;
                d->effectEmitted.name = nullptr;
                d->trailDef = nullptr;
                if (decal || array)
                    d->visuals.instance.anonymous = nullptr;
            }

            if (std::memcmp(&a, &b, sizeof(FxElemDef)) != 0)
                return false;

            const auto velCount = static_cast<unsigned char>(copy.velIntervalCount) + 1u;
            if (std::memcmp(copy.velSamples, source.velSamples, velCount * sizeof(FxElemVelStateSample)) != 0)
                return false;

            if ((copy.visSamples == nullptr) != (source.visSamples == nullptr))
                return false;
            if (copy.visSamples)
            {
                const auto visCount = static_cast<unsigned char>(copy.visStateIntervalCount) + 1u;
                if (std::memcmp(copy.visSamples, source.visSamples, visCount * sizeof(FxElemVisStateSample)) != 0)
                    return false;
            }

            return AssetName(copy.effectOnImpact.name) == AssetName(source.effectOnImpact.name)
                   && AssetName(copy.effectOnDeath.name) == AssetName(source.effectOnDeath.name)
                   && AssetName(copy.effectEmitted.name) == AssetName(source.effectEmitted.name);
        }

        const FxEffectDef* MatchEmitted(const int position, const std::string& preferred) const
        {
            const auto* emission = m_effect.elemDefs + m_effect.elemDefCountLooping + m_effect.elemDefCountOneShot;
            const auto remaining = m_effect.elemDefCountEmission - position;

            const auto matches = [emission, position, remaining](const FxEffectDef* source)
            {
                const auto count = source->elemDefCountOneShot;
                if (count <= 0 || count > remaining)
                    return false;

                for (auto i = 0; i < count; i++)
                {
                    if (!SameEmitted(emission[position + i], source->elemDefs[source->elemDefCountLooping + i]))
                        return false;
                }

                return true;
            };

            for (const auto* candidate : m_candidates)
            {
                if (AssetName(candidate->name) == preferred && matches(candidate))
                    return candidate;
            }

            for (const auto* candidate : m_candidates)
            {
                if (candidate != &m_effect && matches(candidate))
                    return candidate;
            }

            return nullptr;
        }

        static void Interleave(efx::Effect& result, const std::vector<std::string>& order)
        {
            std::vector<efx::Elem> looping;
            std::vector<efx::Elem> oneShot;
            for (auto& elem : result.elems)
                (elem.editorFlags & efx::ED_LOOPING ? looping : oneShot).emplace_back(std::move(elem));

            std::vector<efx::Elem> merged;
            std::vector<std::string> seen;
            auto next = 0uz;
            auto a = 0uz;
            auto b = 0uz;
            const auto fits = [&seen, &order, &next](const efx::Elem& elem)
            {
                return elem.emission.empty() || std::ranges::find(seen, elem.emission) != seen.end() || (next < order.size() && order[next] == elem.emission);
            };
            const auto take = [&merged, &seen, &order, &next](efx::Elem& elem)
            {
                if (!elem.emission.empty() && std::ranges::find(seen, elem.emission) == seen.end())
                {
                    seen.emplace_back(elem.emission);
                    while (next < order.size() && std::ranges::find(seen, order[next]) != seen.end())
                        next++;
                }
                merged.emplace_back(std::move(elem));
            };

            while (a < looping.size() || b < oneShot.size())
            {
                if (a < looping.size() && (b == oneShot.size() || fits(looping[a])))
                    take(looping[a++]);
                else
                    take(oneShot[b++]);
            }

            result.elems = std::move(merged);
        }

        void AssignEmissions(efx::Effect& result, std::vector<std::string>& problems) const
        {
            if (m_effect.elemDefCountEmission == 0)
                return;

            std::vector<std::string> named;
            for (const auto& elem : result.elems)
            {
                if (!elem.emission.empty() && std::ranges::find(named, elem.emission) == named.end())
                    named.emplace_back(elem.emission);
            }

            std::vector<std::string> order;
            auto position = 0;
            while (position < m_effect.elemDefCountEmission)
            {
                const auto preferred = order.size() < named.size() ? named[order.size()] : std::string();
                const auto* source = MatchEmitted(position, preferred);
                if (!source)
                {
                    problems.emplace_back(std::format("emitted element {} matches no effect in the zone", position));
                    return;
                }

                order.emplace_back(AssetName(source->name));
                position += source->elemDefCountOneShot;
            }

            Interleave(result, order);

            auto next = 0uz;
            std::vector<std::string> seen;
            for (auto& elem : result.elems)
            {
                if (elem.emission.empty() && next < order.size() && std::ranges::find(named, order[next]) == named.end())
                    elem.emission = order[next];

                if (!elem.emission.empty() && std::ranges::find(seen, elem.emission) == seen.end())
                {
                    seen.emplace_back(elem.emission);
                    while (next < order.size() && std::ranges::find(seen, order[next]) != seen.end())
                        next++;
                }
            }

            if (seen != order)
                problems.emplace_back("emitted effects cannot be ordered");
        }

    private:
        static void FixCounts(efx::Elem& elem, const FxElemDef& def)
        {
            const int velIntervals = static_cast<unsigned char>(def.velIntervalCount);
            if (efx::VelStateCount(elem) != velIntervals + 1)
                ForceVelocityIntervals(elem, velIntervals);

            const int visIntervals = static_cast<unsigned char>(def.visStateIntervalCount);
            if (!def.visSamples || !visIntervals || efx::VisStateCount(elem) == visIntervals + 1)
                return;

            if (FreeVisualKnob(elem, def, visIntervals))
                return;

            const auto tryShrinks = [&elem, &def, visIntervals](const std::array<float, 4>& shrinks)
            {
                auto candidate = elem;
                std::vector<std::string> ignored;
                BuildVisualStates(def, candidate, ignored, shrinks);
                if (!ignored.empty() || efx::VisStateCount(candidate) != visIntervals + 1)
                    return false;

                elem = std::move(candidate);
                return true;
            };

            std::vector<float> factors;
            for (auto factor = 0.995; factor > 0.02; factor *= 0.99)
                factors.emplace_back(F(factor));

            for (auto graph = 0; graph < 4; graph++)
            {
                for (const auto factor : factors)
                {
                    std::array<float, 4> shrinks{1.0f, 1.0f, 1.0f, 1.0f};
                    shrinks[graph] = factor;
                    if (tryShrinks(shrinks))
                        return;
                }
            }

            std::vector<std::array<float, 4>> combinations;
            for (auto a = 0; a < 6; a++)
                for (auto b = 0; b < 6; b++)
                    for (auto c = 0; c < 6; c++)
                        for (auto d = 0; d < 6; d++)
                            if (a + b + c + d > 0)
                                combinations.push_back({std::ldexp(1.0f, -a), std::ldexp(1.0f, -b), std::ldexp(1.0f, -c), std::ldexp(1.0f, -d)});
            std::ranges::stable_sort(combinations,
                                     [](const std::array<float, 4>& x, const std::array<float, 4>& y)
                                     {
                                         return x[0] * x[1] * x[2] * x[3] > y[0] * y[1] * y[2] * y[3];
                                     });

            for (const auto& shrinks : combinations)
            {
                if (tryShrinks(shrinks))
                    return;
            }

            auto searched = elem;
            if (ForceVisualIntervals(searched, visIntervals) && efx::VisStateCount(searched) == visIntervals + 1)
            {
                elem = std::move(searched);
                return;
            }

            for (const auto& shrinks : combinations)
            {
                if (shrinks[0] * shrinks[1] * shrinks[2] * shrinks[3] < 0.125f)
                    break;

                auto candidate = elem;
                std::vector<std::string> ignored;
                BuildVisualStates(def, candidate, ignored, shrinks);
                if (ignored.empty() && ForceVisualIntervals(candidate, visIntervals) && efx::VisStateCount(candidate) == visIntervals + 1)
                {
                    elem = std::move(candidate);
                    return;
                }
            }

            ForceVisualIntervals(elem, visIntervals);
        }

        static bool SameVisualSamples(const efx::Elem& elem, const FxElemDef& def)
        {
            MemoryManager memory;
            FxElemDef converted{};
            efx::ConvertElem(elem, efx::VelStateCount(elem), efx::VisStateCount(elem), converted, memory);
            if (converted.visStateIntervalCount != def.visStateIntervalCount || !converted.visSamples)
                return false;

            const auto count = static_cast<unsigned char>(def.visStateIntervalCount) + 1u;
            return std::memcmp(converted.visSamples, def.visSamples, count * sizeof(FxElemVisStateSample)) == 0;
        }

        static bool FreeVisualKnob(efx::Elem& elem, const FxElemDef& def, const int intervals)
        {
            if (FreeCurveKnob(elem, def, intervals))
                return true;

            auto black = true;
            for (auto i = 0; i <= intervals; i++)
            {
                for (const auto* color : {def.visSamples[i].base.color, def.visSamples[i].amplitude.color})
                {
                    const auto* bytes = reinterpret_cast<const unsigned char*>(color);
                    black = black && bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 255;
                }
            }
            if (!black)
                return false;

            const auto backup = elem;
            elem.editorFlags |= efx::ED_MOD_COLOR_BY_ALPHA;
            elem.editorFlags &= ~(efx::ED_USE_RAND_COLOR | efx::ED_USE_RAND_ALPHA);
            ZeroCurve(elem.alphaGraph.curves[0], intervals);
            ZeroCurve(elem.alphaGraph.curves[1], intervals);
            if (FreeCurveKnob(elem, def, intervals))
                return true;

            elem = backup;
            return false;
        }

        static bool FreeCurveKnob(efx::Elem& elem, const FxElemDef& def, const int intervals)
        {
            for (const auto* constCurve : efx::VisStateCurves(elem))
            {
                auto* curve = const_cast<efx::Curve*>(constCurve);
                const auto rotation = curve == &elem.rotGraph.curves[0] || curve == &elem.rotGraph.curves[1];
                const auto low = rotation ? -0.5f : 0.0f;
                const auto high = rotation ? 0.5f : 1.0f;

                for (const auto phase : {0, 1})
                {
                    const auto backup = *curve;
                    std::vector<float> values;
                    for (auto i = 0; i <= intervals; i++)
                        for (auto j = 0; j < curve->dimensions; j++)
                            values.emplace_back((i + phase) % 2 ? high : low);
                    FillCurve(*curve, values, curve->dimensions);

                    if (efx::VisStateCount(elem) == intervals + 1 && SameVisualSamples(elem, def))
                        return true;

                    *curve = backup;
                }
            }

            return false;
        }

        static void BuildFlags(const FxElemDef& def, efx::Elem& elem)
        {
            elem.flags = static_cast<uint32_t>(def.flags) & ~DERIVED_FLAGS;
        }

        void BuildVelocity(const FxElemDef& def, efx::Elem& elem, const VelocityMode mode, std::vector<std::string>& problems)
        {
            const int intervals = static_cast<unsigned char>(def.velIntervalCount);
            const auto samples = intervals + 1;

            bool present[2]{};
            for (auto i = 0; i < samples; i++)
            {
                for (auto frame = 0; frame < 2; frame++)
                {
                    const auto& state = frame ? def.velSamples[i].world : def.velSamples[i].local;
                    for (auto axis = 0; axis < 3; axis++)
                        present[frame] = present[frame] || NonZero(state.velocity.base[axis]) || NonZero(state.velocity.amplitude[axis]);
                }
            }

            const auto both = present[0] && present[1];
            const auto swapped = mode == VelocityMode::SWAPPED || mode == VelocityMode::SWAPPED_BACK_COMPAT;
            const auto backCompat = mode == VelocityMode::BACK_COMPAT || mode == VelocityMode::SWAPPED_BACK_COMPAT;
            const auto split = mode == VelocityMode::SPLIT;
            m_applicable = (both || (!swapped && !backCompat)) && !(both && split);

            int frames[2]{0, 0};
            if (both)
            {
                frames[0] = swapped ? 1 : 0;
                frames[1] = swapped ? 0 : 1;
            }
            else if (present[1])
            {
                frames[0] = 1;
                frames[1] = 1;
            }

            if (frames[0])
                elem.editorFlags |= efx::ED_ABS_VEL_0;
            if (frames[1])
                elem.editorFlags |= efx::ED_ABS_VEL_1;
            if (backCompat)
                elem.editorFlags |= efx::ED_USE_BACK_COMPAT_VEL;

            const auto inverse = F(1.0 / (static_cast<double>(intervals) * 1000.0));
            const auto multiplierOf = [inverse](const float scale)
            {
                return F(static_cast<double>(inverse) * scale);
            };
            const auto scaleFor = [inverse, &multiplierOf](const float multiplier)
            {
                return Invert(multiplier, static_cast<double>(multiplier) / inverse, multiplierOf).value_or(F(static_cast<double>(multiplier) / inverse));
            };

            std::array<Target, 3> targets[2];
            for (auto graph = 0; graph < 2; graph++)
            {
                const auto frame = frames[graph];
                const auto carries = graph == 0 || both || split;
                for (auto axis = 0; axis < 3; axis++)
                {
                    auto& target = targets[graph][axis];
                    for (auto i = 0; i < samples; i++)
                    {
                        const auto& state = frame ? def.velSamples[i].world : def.velSamples[i].local;
                        const auto base = state.velocity.base[axis];
                        const auto amplitude = state.velocity.amplitude[axis];
                        if (!carries)
                        {
                            target.base.emplace_back(0.0f);
                            target.random.emplace_back(0.0f);
                            continue;
                        }

                        if (split)
                        {
                            target.base.emplace_back(graph == 0 ? base : 0.0f);
                            target.random.emplace_back(graph == 0 ? base : amplitude);
                            continue;
                        }

                        target.base.emplace_back(base);
                        if (graph == 1 && backCompat)
                            target.random.emplace_back(amplitude);
                        else if (const auto random = TryInvertDifference(amplitude, base))
                            target.random.emplace_back(*random);
                        else
                        {
                            target.random.emplace_back(F(static_cast<double>(amplitude) + base));
                            problems.emplace_back(std::format("velocity amplitude {} of graph {} axis {} is not reachable", i, graph, axis));
                        }
                    }
                }
            }

            for (auto graph = 0; graph < 2; graph++)
            {
                auto random = false;
                if (split)
                    random = true;
                else
                {
                    for (auto axis = 0; axis < 3; axis++)
                    {
                        const auto frame = frames[graph];
                        for (auto i = 0; i < samples; i++)
                        {
                            const auto& state = frame ? def.velSamples[i].world : def.velSamples[i].local;
                            const auto carries = graph == 0 || both;
                            random = random || (carries && NonZero(state.velocity.amplitude[axis]));
                        }
                    }
                }

                if (random)
                    elem.editorFlags |= graph ? efx::ED_USE_RAND_VEL_1 : efx::ED_USE_RAND_VEL_0;

                for (auto axis = 0; axis < 3; axis++)
                {
                    auto& target = targets[graph][axis];
                    target.hasRandom = random;
                    if (!SolveGraph(elem.velGraphs[graph][axis], target, intervals, -0.5f, 0.5f, multiplierOf, scaleFor))
                        problems.emplace_back(std::format("velocity graph {} axis {} is not exact", graph, axis));
                }
            }
        }

        static std::optional<float> ColorValue(const unsigned char byte)
        {
            return Invert(std::bit_cast<float>(static_cast<uint32_t>(byte)),
                          static_cast<double>(byte) / 255.0,
                          [](const float value)
                          {
                              const auto scaled = F(static_cast<double>(value) * 255.0);
                              const auto rounded = static_cast<int>(std::nearbyint(static_cast<double>(scaled) + 9.313225746154785e-10));
                              const auto clamped = rounded >= 255 ? 255 : (rounded <= 0 ? 0 : rounded);
                              return std::bit_cast<float>(static_cast<uint32_t>(clamped));
                          });
        }

        static void BuildVisualStates(const FxElemDef& def, efx::Elem& elem, std::vector<std::string>& problems, const std::array<float, 4>& shrinks = {1.0f, 1.0f, 1.0f, 1.0f})
        {
            const int intervals = static_cast<unsigned char>(def.visStateIntervalCount);
            const auto curveIntervals = std::max(intervals, 1);

            for (auto* graph : {&elem.rotGraph, &elem.sizeGraphs[0], &elem.sizeGraphs[1], &elem.scaleGraph, &elem.alphaGraph})
            {
                graph->scale = 0.0f;
                ZeroCurve(graph->curves[0], curveIntervals);
                ZeroCurve(graph->curves[1], curveIntervals);
            }
            elem.colorGraph.scale = 1.0f;
            elem.alphaGraph.scale = 1.0f;
            ZeroCurve(elem.colorGraph.curves[0], curveIntervals, 3);
            ZeroCurve(elem.colorGraph.curves[1], curveIntervals, 3);

            if (!def.visSamples || intervals == 0)
                return;

            const auto samples = intervals + 1;
            const auto type = static_cast<unsigned char>(def.elemType);
            const auto sprite = type <= FX_ELEM_TYPE_TRAIL;
            const auto hasColor = type <= FX_ELEM_TYPE_CLOUD || type == FX_ELEM_TYPE_OMNI_LIGHT || type == FX_ELEM_TYPE_SPOT_LIGHT || type == FX_ELEM_TYPE_DECAL;
            const auto hasRotation = sprite || type == FX_ELEM_TYPE_SPOT_LIGHT || type == FX_ELEM_TYPE_DECAL;

            if (hasColor)
            {
                std::vector<float> rgb[2];
                std::vector<float> alpha[2];
                auto randColor = false;
                auto randAlpha = false;
                for (auto i = 0; i < samples; i++)
                {
                    const auto& sample = def.visSamples[i];
                    const auto* base = reinterpret_cast<const unsigned char*>(sample.base.color);
                    const auto* amplitude = reinterpret_cast<const unsigned char*>(sample.amplitude.color);
                    randColor = randColor || base[0] != amplitude[0] || base[1] != amplitude[1] || base[2] != amplitude[2];
                    randAlpha = randAlpha || base[3] != amplitude[3];
                    for (auto set = 0; set < 2; set++)
                    {
                        const auto* bytes = set ? amplitude : base;
                        rgb[set].emplace_back(ColorValue(bytes[2]).value_or(0.0f));
                        rgb[set].emplace_back(ColorValue(bytes[1]).value_or(0.0f));
                        rgb[set].emplace_back(ColorValue(bytes[0]).value_or(0.0f));
                        alpha[set].emplace_back(ColorValue(bytes[3]).value_or(0.0f));
                    }
                }

                FillCurve(elem.colorGraph.curves[0], rgb[0], 3);
                FillCurve(elem.alphaGraph.curves[0], alpha[0]);
                if (randColor)
                {
                    elem.editorFlags |= efx::ED_USE_RAND_COLOR;
                    FillCurve(elem.colorGraph.curves[1], rgb[1], 3);
                }
                if (randAlpha)
                {
                    elem.editorFlags |= efx::ED_USE_RAND_ALPHA;
                    FillCurve(elem.alphaGraph.curves[1], alpha[1]);
                }
            }

            const auto channel = [&def, samples, &problems](const int slot, const char* what)
            {
                Target target;
                for (auto i = 0; i < samples; i++)
                {
                    const auto& base = def.visSamples[i].base;
                    const auto& amplitude = def.visSamples[i].amplitude;
                    float b;
                    float a;
                    switch (slot)
                    {
                    case 0:
                    case 1:
                        b = base.size[slot];
                        a = amplitude.size[slot];
                        break;
                    case 2:
                        b = base.scale;
                        a = amplitude.scale;
                        break;
                    default:
                        b = base.rotationDelta;
                        a = amplitude.rotationDelta;
                        break;
                    }

                    target.base.emplace_back(b);
                    target.hasRandom = target.hasRandom || NonZero(a);
                    if (const auto random = TryInvertDifference(a, b))
                        target.random.emplace_back(*random);
                    else
                    {
                        target.random.emplace_back(F(static_cast<double>(a) + b));
                        problems.emplace_back(std::format("{} amplitude {} is not reachable", what, i));
                    }
                }

                return target;
            };

            const auto solve = [&elem, &problems, intervals](
                                   efx::Graph& graph, const Target& target, const float factor, const uint32_t randomFlag, const char* what, const float shrink)
            {
                if (target.hasRandom)
                    elem.editorFlags |= randomFlag;

                const auto multiplierOf = [factor](const float scale)
                {
                    return F(static_cast<double>(scale) * factor);
                };
                const auto scaleFor = [factor](const float multiplier)
                {
                    return F(static_cast<double>(multiplier) / factor);
                };
                if (!SolveGraph(graph, target, intervals, 0.0f, 1.0f, multiplierOf, scaleFor, shrink))
                    problems.emplace_back(std::format("{} graph is not exact", what));
            };

            if (hasRotation)
            {
                const auto target = channel(3, "rotation");
                if (target.hasRandom)
                    elem.editorFlags |= efx::ED_USE_RAND_ROT_DELTA;

                const auto multiplierOf = [intervals](const float scale)
                {
                    return F((static_cast<double>(scale) * DEG_TO_RAD) / (static_cast<double>(intervals) * 1000.0));
                };
                const auto scaleFor = [intervals, &multiplierOf](const float multiplier)
                {
                    const auto guess = static_cast<double>(multiplier) * intervals * 1000.0 / DEG_TO_RAD;
                    return Invert(multiplier, guess, multiplierOf).value_or(F(guess));
                };
                if (!SolveGraph(elem.rotGraph, target, intervals, -0.5f, 0.5f, multiplierOf, scaleFor, shrinks[0]))
                    problems.emplace_back("rotation graph is not exact");
            }

            if (type <= FX_ELEM_TYPE_CLOUD || type == FX_ELEM_TYPE_OMNI_LIGHT || type == FX_ELEM_TYPE_SPOT_LIGHT || type == FX_ELEM_TYPE_DECAL)
                solve(elem.sizeGraphs[0], channel(0, "size 0"), 0.5f, efx::ED_USE_RAND_SIZE_0, "size 0", shrinks[1]);

            if (type == FX_ELEM_TYPE_CLOUD || (sprite && (type == FX_ELEM_TYPE_TAIL || (elem.flags & 0x10000000u))))
                solve(elem.sizeGraphs[1], channel(1, "size 1"), 0.5f, efx::ED_USE_RAND_SIZE_1, "size 1", shrinks[2]);

            if (type == FX_ELEM_TYPE_CLOUD || type == FX_ELEM_TYPE_MODEL || type == FX_ELEM_TYPE_SOUND)
                solve(elem.scaleGraph, channel(2, "scale"), 1.0f, efx::ED_USE_RAND_SCALE, "scale", shrinks[3]);
        }

        static bool ForceVelocityIntervals(efx::Elem& elem, const int intervals)
        {
            for (auto graph = 0; graph < 2; graph++)
            {
                const auto randomFlag = graph ? efx::ED_USE_RAND_VEL_1 : efx::ED_USE_RAND_VEL_0;
                if (elem.editorFlags & randomFlag)
                    continue;

                ZigZagCurve(elem.velGraphs[graph][0].curves[1], intervals, 0.5f);
                return true;
            }

            for (auto graph = 0; graph < 2; graph++)
            {
                for (auto axis = 0; axis < 3; axis++)
                {
                    auto& target = elem.velGraphs[graph][axis];
                    if (target.scale == 0.0f && target.curves[0].KeyCount() == static_cast<size_t>(intervals + 1))
                    {
                        ZigZagSigned(target.curves[0], 0.5f);
                        ZigZagSigned(target.curves[1], 0.5f);
                        return true;
                    }
                }
            }

            return SearchVelocityIntervals(elem, intervals);
        }

        static bool ForceVisualIntervals(efx::Elem& elem, const int intervals)
        {
            const auto type = elem.elemType;
            const auto sprite = type <= FX_ELEM_TYPE_TRAIL;
            std::vector<efx::Graph*> graphs;
            if (sprite || type == FX_ELEM_TYPE_SPOT_LIGHT || type == FX_ELEM_TYPE_DECAL)
                graphs.emplace_back(&elem.rotGraph);
            if (type <= FX_ELEM_TYPE_CLOUD || type == FX_ELEM_TYPE_OMNI_LIGHT || type == FX_ELEM_TYPE_SPOT_LIGHT || type == FX_ELEM_TYPE_DECAL)
                graphs.emplace_back(&elem.sizeGraphs[0]);
            if (type == FX_ELEM_TYPE_CLOUD || (sprite && (type == FX_ELEM_TYPE_TAIL || (elem.flags & 0x10000000u))))
                graphs.emplace_back(&elem.sizeGraphs[1]);
            if (type == FX_ELEM_TYPE_CLOUD || type == FX_ELEM_TYPE_MODEL || type == FX_ELEM_TYPE_SOUND)
                graphs.emplace_back(&elem.scaleGraph);

            for (auto* graph : graphs)
            {
                if (graph->scale == 0.0f && graph->curves[0].KeyCount() == static_cast<size_t>(intervals + 1))
                {
                    const auto high = graph == &elem.rotGraph ? 0.5f : 1.0f;
                    ZigZagSigned(graph->curves[0], high);
                    ZigZagSigned(graph->curves[1], high);
                    return true;
                }
            }

            return SearchVisualIntervals(elem, intervals);
        }

        static float Deficit(const std::vector<const efx::Curve*>& curves, const int intervals, const int maxIntervals)
        {
            const auto chosen = Error(curves, intervals);
            auto deficit = 0.0f;
            for (auto n = 1; n < intervals; n++)
                deficit += std::max(0.0f, chosen + 0.0201f - Error(curves, n));
            if (chosen > 0.02f)
            {
                for (auto n = intervals + 1; n <= maxIntervals; n++)
                    deficit += std::max(0.0f, chosen - 0.0199f - Error(curves, n));
            }

            return deficit;
        }

        static int FailingIntervals(const std::vector<const efx::Curve*>& curves, const int intervals, const int maxIntervals)
        {
            constexpr auto slack = 0.019999999552965164;
            auto best = FLT_MAX;
            auto lastImprover = 1;
            for (auto n = 1; n <= maxIntervals; n++)
            {
                const auto error = Error(curves, n);
                if (error < best)
                {
                    if (n > intervals)
                        return n;

                    best = F(static_cast<double>(error) - slack);
                    if (best <= 0.0f)
                        return n < intervals ? n : 0;

                    if (n < intervals)
                        lastImprover = n;
                }
                else if (n == intervals)
                    return lastImprover;
            }

            return 0;
        }

        static bool SearchVisualIntervals(efx::Elem& elem, const int intervals)
        {
            return SearchIntervals(efx::VisStateCurves(elem),
                                   efx::MaxIntervals(elem),
                                   intervals,
                                   [&elem](const efx::Curve* curve) -> std::optional<std::pair<float, float>>
                                   {
                                       if (curve == &elem.colorGraph.curves[0] || curve == &elem.colorGraph.curves[1])
                                           return std::nullopt;
                                       if (curve == &elem.rotGraph.curves[0] || curve == &elem.rotGraph.curves[1])
                                           return std::make_pair(-0.5f, 0.5f);
                                       return std::make_pair(0.0f, 1.0f);
                                   });
        }

        static bool SearchVelocityIntervals(efx::Elem& elem, const int intervals)
        {
            std::vector<const efx::Curve*> curves;
            for (const auto& graphs : elem.velGraphs)
                for (const auto& graph : graphs)
                    for (const auto& curve : graph.curves)
                        curves.emplace_back(&curve);

            return SearchIntervals(curves,
                                   efx::MaxIntervals(elem),
                                   intervals,
                                   [](const efx::Curve*) -> std::optional<std::pair<float, float>>
                                   {
                                       return std::make_pair(-0.5f, 0.5f);
                                   });
        }

        template<typename ClampFor>
        static bool SearchIntervals(const std::vector<const efx::Curve*>& curves, const int maxIntervals, const int intervals, ClampFor clampFor)
        {
            if (intervals > maxIntervals)
                return false;

            std::vector<Host> hosts;
            for (const auto* curve : curves)
            {
                const auto clamp = clampFor(curve);
                if (!clamp || curve->dimensions != 1)
                    continue;
                if (curve->KeyCount() != static_cast<size_t>(intervals + 1))
                    continue;

                Host host;
                host.curve = const_cast<efx::Curve*>(curve);
                host.min = clamp->first;
                host.max = clamp->second;
                for (auto i = 0uz; i < curve->KeyCount(); i++)
                {
                    host.times.emplace_back(curve->keys[i * 2]);
                    host.values.emplace_back(curve->keys[i * 2 + 1]);
                    host.exact.emplace_back(efx::SampleCurve(*curve, curve->keys[i * 2]));
                }
                hosts.emplace_back(std::move(host));
            }

            if (hosts.empty())
                return false;

            const auto spacing = 1.0 / (static_cast<double>(intervals) * 256.0);
            for (const auto height : {0.1f, 0.05f, 0.2f, 0.3f, 0.03f, 0.4f})
            {
                for (auto& host : hosts)
                {
                    host.features.clear();
                    Apply(host);
                }

                for (auto iteration = 0; iteration < 160; iteration++)
                {
                    if (efx::SampleCountOf(curves, maxIntervals) == intervals + 1)
                        return true;

                    const auto failing = FailingIntervals(curves, intervals, maxIntervals);
                    if (!failing)
                        break;

                    struct Candidate
                    {
                        float error;
                        Host* host;
                        std::vector<std::pair<float, float>> shape;
                    };

                    std::vector<Candidate> candidates;
                    for (auto& host : hosts)
                    {
                        for (auto& shape : Shapes(host, failing, intervals, height))
                        {
                            if (!Fits(host, shape, spacing))
                                continue;

                            host.features.insert(host.features.end(), shape.begin(), shape.end());
                            Apply(host);
                            if (Intact(host))
                                candidates.push_back({Error(curves, failing), &host, shape});
                            host.features.resize(host.features.size() - shape.size());
                            Apply(host);
                        }
                    }

                    std::ranges::sort(candidates,
                                      [](const Candidate& x, const Candidate& y)
                                      {
                                          return x.error > y.error;
                                      });
                    if (candidates.size() > 12)
                        candidates.resize(12);

                    auto bestDeficit = FLT_MAX;
                    Host* bestHost = nullptr;
                    std::vector<std::pair<float, float>> bestShape;
                    for (auto& candidate : candidates)
                    {
                        auto& host = *candidate.host;
                        host.features.insert(host.features.end(), candidate.shape.begin(), candidate.shape.end());
                        Apply(host);
                        const auto deficit = Deficit(curves, intervals, maxIntervals);
                        if (deficit < bestDeficit)
                        {
                            bestDeficit = deficit;
                            bestHost = &host;
                            bestShape = candidate.shape;
                        }
                        host.features.resize(host.features.size() - candidate.shape.size());
                        Apply(host);
                    }

                    if (!bestHost)
                        break;

                    bestHost->features.insert(bestHost->features.end(), bestShape.begin(), bestShape.end());
                    Apply(*bestHost);
                    if (bestHost->curve->keys.size() > 500)
                        break;
                }
            }

            for (auto& host : hosts)
            {
                host.features.clear();
                Apply(host);
            }

            return false;
        }

        static void BuildVisuals(const FxElemDef& def, efx::Elem& elem)
        {
            const auto type = static_cast<unsigned char>(def.elemType);
            const auto count = static_cast<unsigned char>(def.visualCount);
            if (type == FX_ELEM_TYPE_OMNI_LIGHT || type == FX_ELEM_TYPE_SPOT_LIGHT)
                return;

            for (auto i = 0u; i < count; i++)
            {
                auto& visual = elem.visuals.emplace_back();
                if (type == FX_ELEM_TYPE_DECAL)
                {
                    const auto& mark = def.visuals.markArray[i];
                    visual.marks[0] = mark.materials[0];
                    visual.marks[1] = mark.materials[1];
                    visual.atlasMaterial = ResolveMaterial(mark.materials[0]);
                    auto name = mark.materials[0] ? AssetName(mark.materials[0]->info.name) : std::string();
                    if (name.starts_with("mc/"))
                        name.erase(0, 3);
                    visual.name = name;
                    continue;
                }

                const auto& source = count == 1 ? def.visuals.instance : def.visuals.array[i];
                visual.asset = source.anonymous;
                switch (type)
                {
                case FX_ELEM_TYPE_MODEL:
                    visual.name = source.model ? AssetName(source.model->name) : "";
                    break;
                case FX_ELEM_TYPE_RUNNER:
                    visual.name = AssetName(source.effectDef.name);
                    break;
                case FX_ELEM_TYPE_SOUND:
                    visual.name = AssetName(source.soundName);
                    break;
                default:
                    visual.name = source.material ? AssetName(source.material->info.name) : "";
                    visual.atlasMaterial = ResolveMaterial(source.material);
                    break;
                }
            }
        }

        static FxFloatRange InvertElasticity(const FxFloatRange& range)
        {
            if (0.0f <= range.base && static_cast<double>(range.base) + range.amplitude <= 1.0)
                return range;

            const auto base = InvertDifference(range.base, -9.999999747378752e-05);
            const auto amplitude = InvertDifference(range.amplitude, 0.00019999999494757503);
            return {base, amplitude};
        }

        efx::Elem BuildElem(const FxElemDef& def, const bool looping, const int index)
        {
            efx::Elem elem;
            efx::InitDefaultElem(elem, efx::FORMAT_VERSION);

            elem.elemType = static_cast<unsigned char>(def.elemType);
            elem.name = std::format("{}{}", efx::VISUAL_KEYWORDS[std::min<unsigned>(elem.elemType, efx::ELEM_TYPE_NONE - 1)], index);
            BuildFlags(def, elem);

            if (looping)
            {
                elem.editorFlags |= efx::ED_LOOPING;
                elem.spawnLooping = {def.spawn.looping.intervalMsec, def.spawn.looping.count};
                elem.spawnOneShot = {1, 0};
            }
            else
            {
                elem.spawnLooping = {200, 0};
                elem.spawnOneShot = def.spawn.oneShot.count;
            }

            elem.spawnRange = def.spawnRange;
            elem.fadeInRange = def.fadeInRange;
            elem.fadeOutRange = def.fadeOutRange;
            elem.spawnFrustumCullRadius = def.spawnFrustumCullRadius;
            elem.spawnDelayMsec = def.spawnDelayMsec;
            elem.lifeSpanMsec = def.lifeSpanMsec;
            for (auto i = 0; i < 3; i++)
                elem.spawnOrigin[i] = def.spawnOrigin[i];
            elem.spawnOffsetRadius = def.spawnOffsetRadius;
            elem.spawnOffsetHeight = def.spawnOffsetHeight;
            for (auto i = 0; i < 3; i++)
                elem.spawnAngles[i] = InvertScaled(def.spawnAngles[i], DEG_TO_RAD);
            for (auto i = 0; i < 3; i++)
                elem.angularVelocity[i] = InvertScaled(def.angularVelocity[i], DEG_PER_SEC_TO_RAD_PER_MSEC);
            elem.initialRotation = InvertScaled(def.initialRotation, DEG_TO_RAD);
            elem.gravity = InvertScaled(def.gravity, GRAVITY_SCALE);
            elem.elasticity = InvertElasticity(def.reflectionFactor);

            elem.atlasBehavior = static_cast<unsigned char>(def.atlas.behavior);
            elem.atlasIndex = static_cast<unsigned char>(def.atlas.index);
            elem.atlasFps = static_cast<unsigned char>(def.atlas.fps);
            elem.atlasLoopCount = static_cast<unsigned char>(def.atlas.loopCount - 1);
            elem.atlasColIndexBits = static_cast<unsigned char>(def.atlas.colIndexBits);
            elem.atlasRowIndexBits = static_cast<unsigned char>(def.atlas.rowIndexBits);
            elem.atlasEntryCount = def.atlas.entryCount;

            BuildVisuals(def, elem);
            BuildVelocity(def, elem, m_velocityMode, m_problems);
            BuildVisualStates(def, elem, m_problems);

            const auto lighting = static_cast<unsigned char>(def.lightingFrac);
            elem.lightingFrac = Invert(std::bit_cast<float>(static_cast<uint32_t>(lighting)),
                                       (lighting + 0.5) / 255.0,
                                       [](const float value)
                                       {
                                           return std::bit_cast<float>(static_cast<uint32_t>(static_cast<int>(static_cast<double>(value) * 255.0) & 0xFF));
                                       })
                                    .value_or(F((lighting + 0.5) / 255.0));

            auto hasCollision = false;
            for (auto i = 0; i < 3; i++)
                hasCollision = hasCollision || NonZero(def.collMins[i]) || NonZero(def.collMaxs[i]);
            if (hasCollision)
            {
                elem.editorFlags |= efx::ED_BOUNDING_SPHERE;
                BuildCollision(def, elem);
            }

            if (def.useItemClip)
                elem.editorFlags |= efx::ED_USE_ITEM_CLIP;

            if (def.effectOnImpact.name)
            {
                elem.editorFlags |= efx::ED_PLAY_ON_TOUCH;
                elem.fxOnImpact = AssetName(def.effectOnImpact.name);
            }
            if (def.effectOnDeath.name)
            {
                elem.editorFlags |= efx::ED_PLAY_ON_DEATH;
                elem.fxOnDeath = AssetName(def.effectOnDeath.name);
            }
            if (def.effectEmitted.name)
            {
                elem.editorFlags |= efx::ED_PLAY_ON_RUN;
                elem.emission = AssetName(def.effectEmitted.name);
            }

            elem.sortOrder = static_cast<unsigned char>(def.sortOrder);
            elem.emitDist = def.emitDist;
            elem.emitDistVariance = def.emitDistVariance;

            if (def.trailDef)
            {
                const auto& trail = *def.trailDef;
                elem.trailSplitDist = trail.splitDist;
                elem.trailRepeatDist = trail.repeatDist;
                const auto ms = trail.scrollTimeMsec;
                elem.trailScrollTime = F((ms + (ms < 0 ? -0.5 : 0.5)) / 1000.0);
                for (auto i = 0; i < trail.vertCount; i++)
                    elem.trailVerts.push_back({
                        {trail.verts[i].pos[0], trail.verts[i].pos[1]},
                        trail.verts[i].texCoord
                    });
                elem.trailInds.assign(trail.inds, trail.inds + trail.indCount);
            }

            return elem;
        }

        static void BuildCollision(const FxElemDef& def, efx::Elem& elem)
        {
            const auto solve = [&def](const float radius, float (&offset)[3])
            {
                for (auto i = 0; i < 3; i++)
                {
                    const auto guess = (static_cast<double>(def.collMins[i]) + def.collMaxs[i]) * 0.5;
                    const auto found = Invert(def.collMins[i],
                                              guess,
                                              [radius, &def, i](const float value)
                                              {
                                                  return Same(F(static_cast<double>(radius) + value), def.collMaxs[i]) ? F(static_cast<double>(value) - radius)
                                                                                                                     : NAN;
                                              });
                    if (!found)
                        return false;

                    offset[i] = *found;
                }

                return true;
            };

            for (auto axis = 0; axis < 3; axis++)
            {
                auto radius = F((static_cast<double>(def.collMaxs[axis]) - def.collMins[axis]) * 0.5);
                for (auto step = 0; step < 16; step++)
                {
                    float offset[3];
                    if (solve(radius, offset))
                    {
                        elem.collRadius = radius;
                        std::ranges::copy(offset, elem.collOffset);
                        return;
                    }

                    radius = std::nextafter(radius, step % 2 ? -INFINITY : INFINITY);
                }
            }

            elem.collRadius = F((static_cast<double>(def.collMaxs[0]) - def.collMins[0]) * 0.5);
            for (auto i = 0; i < 3; i++)
                elem.collOffset[i] = F((static_cast<double>(def.collMins[i]) + def.collMaxs[i]) * 0.5);
        }

    public:
        static std::string Verify(const efx::Elem& elem, const FxElemDef& def)
        {
            MemoryManager memory;
            FxElemDef converted;
            const auto velCount = efx::VelStateCount(elem);
            const auto visCount = efx::VisStateCount(elem);
            efx::ConvertElem(elem, velCount, visCount, converted, memory);

            if (converted.velIntervalCount != def.velIntervalCount)
                return std::format("velocity intervals {} instead of {}", static_cast<int>(converted.velIntervalCount), static_cast<int>(def.velIntervalCount));
            if (converted.visStateIntervalCount != def.visStateIntervalCount)
                return std::format("visual state intervals {} instead of {}",
                                   static_cast<int>(converted.visStateIntervalCount),
                                   static_cast<int>(def.visStateIntervalCount));

            auto a = converted;
            auto b = def;
            for (auto* d : {&a, &b})
            {
                d->velSamples = nullptr;
                d->visSamples = nullptr;
                d->effectOnImpact.name = nullptr;
                d->effectOnDeath.name = nullptr;
                d->effectEmitted.name = nullptr;
                d->trailDef = nullptr;
                if (static_cast<unsigned char>(d->elemType) == FX_ELEM_TYPE_DECAL || static_cast<unsigned char>(d->visualCount) > 1
                    || static_cast<unsigned char>(d->elemType) == FX_ELEM_TYPE_RUNNER || static_cast<unsigned char>(d->elemType) == FX_ELEM_TYPE_SOUND)
                    d->visuals.instance.anonymous = nullptr;
            }

            if (std::memcmp(&a, &b, sizeof(FxElemDef)) != 0)
            {
                const auto* pa = reinterpret_cast<const unsigned char*>(&a);
                const auto* pb = reinterpret_cast<const unsigned char*>(&b);
                auto offset = 0uz;
                while (pa[offset] == pb[offset])
                    offset++;
                std::string bytes;
                for (auto k = offset; k < offset + 8 && k < sizeof(FxElemDef); k++)
                    bytes += std::format(" {:02x}/{:02x}", pa[k], pb[k]);
                return std::format("element differs at offset 0x{:x}:{}", offset, bytes);
            }

            const auto velSamples = static_cast<unsigned char>(def.velIntervalCount) + 1u;
            for (auto i = 0u; i < velSamples; i++)
            {
                if (std::memcmp(&converted.velSamples[i], &def.velSamples[i], sizeof(FxElemVelStateSample)) != 0)
                {
                    const auto* pa = reinterpret_cast<const float*>(&converted.velSamples[i]);
                    const auto* pb = reinterpret_cast<const float*>(&def.velSamples[i]);
                    auto k = 0;
                    while (Same(pa[k], pb[k]))
                        k++;
                    return std::format("velocity sample {} float {} is {} instead of {}", i, k, pa[k], pb[k]);
                }
            }

            if (def.visSamples)
            {
                const auto visSamples = static_cast<unsigned char>(def.visStateIntervalCount) + 1u;
                for (auto i = 0u; i < visSamples; i++)
                {
                    if (std::memcmp(&converted.visSamples[i], &def.visSamples[i], sizeof(FxElemVisStateSample)) != 0)
                    {
                        const auto* pa = reinterpret_cast<const float*>(&converted.visSamples[i]);
                        const auto* pb = reinterpret_cast<const float*>(&def.visSamples[i]);
                        auto k = 0;
                        while (Same(pa[k], pb[k]))
                            k++;
                        return std::format("visual sample {} float {} is {} instead of {}", i, k, pa[k], pb[k]);
                    }
                }
            }

            const auto type = static_cast<unsigned char>(def.elemType);
            const auto visualCount = static_cast<unsigned char>(def.visualCount);
            if (type == FX_ELEM_TYPE_DECAL)
            {
                if (visualCount && std::memcmp(converted.visuals.markArray, def.visuals.markArray, visualCount * sizeof(FxElemMarkVisuals)) != 0)
                    return "decal materials differ";
            }
            else if (visualCount > 1 || type == FX_ELEM_TYPE_RUNNER || type == FX_ELEM_TYPE_SOUND)
            {
                for (auto i = 0u; i < visualCount; i++)
                {
                    const auto& x = visualCount == 1 ? converted.visuals.instance : converted.visuals.array[i];
                    const auto& y = visualCount == 1 ? def.visuals.instance : def.visuals.array[i];
                    if (type == FX_ELEM_TYPE_RUNNER || type == FX_ELEM_TYPE_SOUND)
                    {
                        if (AssetName(static_cast<const char*>(x.anonymous)) != AssetName(static_cast<const char*>(y.anonymous)))
                            return "visual names differ";
                    }
                    else if (x.anonymous != y.anonymous)
                        return "visuals differ";
                }
            }

            if ((converted.trailDef == nullptr) != (def.trailDef == nullptr))
                return "trail presence differs";
            if (def.trailDef)
            {
                const auto& x = *converted.trailDef;
                const auto& y = *def.trailDef;
                if (x.scrollTimeMsec != y.scrollTimeMsec || x.repeatDist != y.repeatDist || x.splitDist != y.splitDist || x.vertCount != y.vertCount
                    || x.indCount != y.indCount)
                    return "trail header differs";
                if (std::memcmp(x.verts, y.verts, sizeof(FxTrailVertex) * static_cast<size_t>(x.vertCount)) != 0
                    || std::memcmp(x.inds, y.inds, sizeof(uint16_t) * static_cast<size_t>(x.indCount)) != 0)
                    return "trail geometry differs";
            }

            return "";
        }

    private:
        const FxEffectDef& m_effect;
        std::vector<const FxEffectDef*> m_candidates;
        VelocityMode m_velocityMode = VelocityMode::NORMAL;
        bool m_applicable = true;
        std::vector<std::string> m_problems;
    };
} // namespace

namespace fx
{
    void EffectDefDumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetFx::Type>& asset)
    {
        const auto* effect = asset.Asset();
        const auto assetFile = context.OpenAssetFile(GetEfxFileNameForAssetName(asset.m_name));
        if (!assetFile)
            return;

        std::vector<std::string> problems;
        std::vector<const FxEffectDef*> candidates;
        for (const auto* info : context.m_zone.m_pools.PoolAssets<AssetFx>())
        {
            if (info->Asset() && !info->IsReference())
                candidates.emplace_back(info->Asset());
        }

        const auto editorEffect = Reconstructor(*effect, std::move(candidates)).Build(problems);

        std::stringstream text;
        efx::Write(text, editorEffect);

        if (problems.empty())
        {
            efx::Effect parsed;
            std::string error;
            if (!efx::Parse(text, parsed, error))
                problems.emplace_back(std::format("written effect does not parse: {}", error));
            else if (parsed.elems.size() != editorEffect.elems.size())
                problems.emplace_back("written effect has a different element count");
            else
            {
                auto loopingIndex = 0;
                auto oneShotIndex = effect->elemDefCountLooping;
                for (auto i = 0uz; i < parsed.elems.size(); i++)
                {
                    auto& elem = parsed.elems[i];
                    const auto& original = editorEffect.elems[i];
                    const auto runtimeIndex = elem.editorFlags & efx::ED_LOOPING ? loopingIndex++ : oneShotIndex++;
                    for (auto j = 0uz; j < elem.visuals.size() && j < original.visuals.size(); j++)
                    {
                        elem.visuals[j].asset = original.visuals[j].asset;
                        elem.visuals[j].marks[0] = original.visuals[j].marks[0];
                        elem.visuals[j].marks[1] = original.visuals[j].marks[1];
                        elem.visuals[j].atlasMaterial = original.visuals[j].atlasMaterial;
                    }

                    if (const auto problem = Reconstructor::Verify(elem, effect->elemDefs[runtimeIndex]); !problem.empty())
                        problems.emplace_back(std::format("written element {}: {}", i, problem));
                }
            }
        }

        for (const auto& problem : problems)
            con::warn("Effect \"{}\" will not round trip: {}", asset.m_name, problem);

        *assetFile << text.str();
    }
} // namespace fx
