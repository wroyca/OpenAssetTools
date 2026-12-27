#pragma once

#include "Naming.h"

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/NamespaceIsolation.h"

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::size_t IW3_CURVE_KNOT_CAPACITY = std::extent_v<decltype(IW3::SndCurve::knots)>;
    constexpr std::size_t IW4_CURVE_KNOT_CAPACITY = std::extent_v<decltype(IW4::SndCurve::knots)>;
    constexpr float CURVE_UNMATCHED_VALUE = -1.0f;

    struct CurveKnot
    {
        float m_distance;
        float m_value;
    };

    struct FalloffCurve
    {
        std::vector<CurveKnot> m_knots;
    };

    [[nodiscard]] std::expected<FalloffCurve, std::string> RecoverFalloffCurve(const IW3::SndCurve& curve);
    [[nodiscard]] std::expected<FalloffCurve, std::string> RecoverFalloffCurve(const IW4::SndCurve& curve);

    [[nodiscard]] double EvaluateFalloffCurve(const FalloffCurve& curve, double fraction);
    [[nodiscard]] double EvaluateFalloff(const FalloffCurve& curve, double distance, double minDistance, double maxDistance);

    [[nodiscard]] FalloffCurve ReduceFalloffCurve(const FalloffCurve& curve);
    [[nodiscard]] std::expected<FalloffCurve, std::string> FitFalloffCurve(const FalloffCurve& curve, std::size_t capacity);

    void BuildFalloffCurve(const FalloffCurve& curve, IW3::SndCurve& destination);
    void BuildFalloffCurve(const FalloffCurve& curve, IW4::SndCurve& destination);

    [[nodiscard]] std::optional<std::string> CheckSameFalloff(const FalloffCurve& first, const FalloffCurve& second);

    template<typename SourceCurve_t, typename DestinationCurve_t> IsolationRule CurveIsolation()
    {
        return IsolationRule{
            .m_max_name_length = CurveNaming().m_max_name_length,
            .m_stock_equivalence = [](const XAssetInfoGeneric& source, const XAssetInfoGeneric& stock, const AssetLookup&) -> std::optional<std::string>
            {
                const auto sourceCurve = RecoverFalloffCurve(*static_cast<const SourceCurve_t*>(source.m_ptr));
                const auto stockCurve = RecoverFalloffCurve(*static_cast<const DestinationCurve_t*>(stock.m_ptr));
                if (!sourceCurve || !stockCurve)
                    return "its falloff can't be read";
                return CheckSameFalloff(*sourceCurve, *stockCurve);
            },
        };
    }
} // namespace porting::iw3_iw4
