#include "SoundCurveTransfer.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr int EXACT_MAX_SHIFT = 38;

        template<typename Curve_t> std::expected<FalloffCurve, std::string> RecoverKnots(const Curve_t& curve, const std::size_t capacity)
        {
            const auto knotCount = static_cast<long long>(curve.knotCount);
            if (knotCount < 0 || static_cast<unsigned long long>(knotCount) > capacity)
                return std::unexpected(std::format("its knot count {} is outside the 0 to {} knots the curve holds", knotCount, capacity));

            FalloffCurve result;
            result.m_knots.reserve(static_cast<std::size_t>(knotCount));
            for (auto i = 0; i < knotCount; i++)
            {
                const auto distance = curve.knots[i][0];
                const auto value = curve.knots[i][1];
                if (!std::isfinite(distance) || !std::isfinite(value))
                    return std::unexpected(std::format("its knot {} ({}, {}) is not finite", i, distance, value));

                result.m_knots.emplace_back(distance, value);
            }

            return result;
        }

        struct ExactFloat
        {
            std::int64_t m_mantissa;
            int m_exponent;
        };

        ExactFloat Decompose(const float value)
        {
            if (value == 0.0f)
                return {.m_mantissa = 0, .m_exponent = 0};

            int exponent;
            const auto fraction = std::frexp(value, &exponent);
            return {.m_mantissa = static_cast<std::int64_t>(std::ldexp(fraction, 24)), .m_exponent = exponent - 24};
        }

        std::optional<std::array<std::int64_t, 3>> Align(const float first, const float second, const float third)
        {
            const std::array values{Decompose(first), Decompose(second), Decompose(third)};

            std::optional<int> minimum;
            for (const auto& value : values)
            {
                if (value.m_mantissa != 0 && (!minimum || value.m_exponent < *minimum))
                    minimum = value.m_exponent;
            }

            std::array<std::int64_t, 3> result{};
            for (auto i = 0uz; i < values.size(); i++)
            {
                if (values[i].m_mantissa == 0)
                    continue;

                const auto shift = values[i].m_exponent - *minimum;
                if (shift > EXACT_MAX_SHIFT)
                    return std::nullopt;

                result[i] = values[i].m_mantissa * (std::int64_t{1} << shift);
            }

            return result;
        }

        bool AreExactlyCollinear(const CurveKnot& first, const CurveKnot& middle, const CurveKnot& last)
        {
            const auto distances = Align(first.m_distance, middle.m_distance, last.m_distance);
            const auto values = Align(first.m_value, middle.m_value, last.m_value);
            if (!distances || !values)
                return false;

            const auto middleDistance = static_cast<__int128>((*distances)[1] - (*distances)[0]);
            const auto lastDistance = static_cast<__int128>((*distances)[2] - (*distances)[0]);
            const auto middleValue = static_cast<__int128>((*values)[1] - (*values)[0]);
            const auto lastValue = static_cast<__int128>((*values)[2] - (*values)[0]);

            return middleDistance * lastValue == middleValue * lastDistance;
        }
    } // namespace

    std::expected<FalloffCurve, std::string> RecoverFalloffCurve(const IW3::SndCurve& curve)
    {
        return RecoverKnots(curve, IW3_CURVE_KNOT_CAPACITY);
    }

    std::expected<FalloffCurve, std::string> RecoverFalloffCurve(const IW4::SndCurve& curve)
    {
        return RecoverKnots(curve, IW4_CURVE_KNOT_CAPACITY);
    }

    double EvaluateFalloffCurve(const FalloffCurve& curve, const double fraction)
    {
        const auto& knots = curve.m_knots;
        for (auto i = 1uz; i < knots.size(); i++)
        {
            if (knots[i].m_distance < fraction)
                continue;

            const auto& previous = knots[i - 1u];
            const auto& next = knots[i];
            return previous.m_value
                   + (fraction - previous.m_distance) / (static_cast<double>(next.m_distance) - previous.m_distance)
                         * (static_cast<double>(next.m_value) - previous.m_value);
        }

        return CURVE_UNMATCHED_VALUE;
    }

    double EvaluateFalloff(const FalloffCurve& curve, const double distance, const double minDistance, const double maxDistance)
    {
        const auto beyond = distance - minDistance;
        if (beyond <= 0.0)
            return 1.0;

        const auto fraction = beyond / (maxDistance - minDistance);
        if (fraction >= 1.0)
            return 0.0;

        return EvaluateFalloffCurve(curve, fraction);
    }

    FalloffCurve ReduceFalloffCurve(const FalloffCurve& curve)
    {
        auto knots = curve.m_knots;

        for (auto i = 1uz; i < knots.size(); i++)
        {
            if (knots[i].m_distance >= 1.0f)
            {
                knots.resize(i + 1u);
                break;
            }
        }

        auto removed = true;
        while (removed)
        {
            removed = false;
            for (auto i = 1uz; i + 1u < knots.size(); i++)
            {
                const auto& previous = knots[i - 1u];
                const auto& middle = knots[i];
                const auto& next = knots[i + 1u];
                if (previous.m_distance < middle.m_distance && middle.m_distance < next.m_distance && AreExactlyCollinear(previous, middle, next))
                {
                    knots.erase(knots.begin() + static_cast<std::ptrdiff_t>(i));
                    removed = true;
                    break;
                }
            }
        }

        return FalloffCurve{.m_knots = std::move(knots)};
    }

    std::expected<FalloffCurve, std::string> FitFalloffCurve(const FalloffCurve& curve, const std::size_t capacity)
    {
        if (curve.m_knots.size() <= capacity)
            return curve;

        auto reduced = ReduceFalloffCurve(curve);
        if (reduced.m_knots.size() > capacity)
        {
            return std::unexpected(std::format("its {} knots reduce to no fewer than {} without changing the curve, more than the {} the destination holds",
                                               curve.m_knots.size(),
                                               reduced.m_knots.size(),
                                               capacity));
        }

        return reduced;
    }

    void BuildFalloffCurve(const FalloffCurve& curve, IW3::SndCurve& destination)
    {
        destination.knotCount = static_cast<int>(curve.m_knots.size());
        for (auto i = 0uz; i < curve.m_knots.size(); i++)
        {
            destination.knots[i][0] = curve.m_knots[i].m_distance;
            destination.knots[i][1] = curve.m_knots[i].m_value;
        }
    }

    void BuildFalloffCurve(const FalloffCurve& curve, IW4::SndCurve& destination)
    {
        destination.knotCount = static_cast<std::uint16_t>(curve.m_knots.size());
        for (auto i = 0uz; i < curve.m_knots.size(); i++)
        {
            destination.knots[i][0] = curve.m_knots[i].m_distance;
            destination.knots[i][1] = curve.m_knots[i].m_value;
        }
    }

    std::optional<std::string> CheckSameFalloff(const FalloffCurve& first, const FalloffCurve& second)
    {
        constexpr double TOLERANCE = 1e-6;

        std::vector<double> fractions;
        for (const auto* curve : {&first, &second})
        {
            for (const auto& knot : curve->m_knots)
                fractions.emplace_back(knot.m_distance);
        }

        for (const auto fraction : fractions)
        {
            const auto difference = std::abs(EvaluateFalloffCurve(first, fraction) - EvaluateFalloffCurve(second, fraction));
            if (difference > TOLERANCE)
                return std::format("its falloff at {} differs by {}", fraction, difference);
        }

        return std::nullopt;
    }
} // namespace porting::iw3_iw4
