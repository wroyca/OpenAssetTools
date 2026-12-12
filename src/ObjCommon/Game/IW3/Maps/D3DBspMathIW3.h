#pragma once

#include <array>
#include <cmath>
#include <cstddef>

// Float math shared by the d3dbsp loader and dumper. The dumper uses it to
// pick entity values that the loader turns back into the exact runtime data.
namespace IW3::d3dbsp
{
    inline constexpr auto DEG_TO_RAD = 0.01745329238474369f;

    [[nodiscard]] inline float LinkerTrig(const float radians, const bool cosine)
    {
        return static_cast<float>(cosine ? std::cos(static_cast<double>(radians)) : std::sin(static_cast<double>(radians)));
    }

    [[nodiscard]] inline float LinkerFloat(const double value)
    {
        return static_cast<float>(value);
    }

    inline void AnglesToAxis(const std::array<float, 3>& angles, float (&axis)[3][3])
    {
        const auto pitch = angles[0] * DEG_TO_RAD;
        const auto yaw = angles[1] * DEG_TO_RAD;
        const auto roll = angles[2] * DEG_TO_RAD;

        const auto sp = LinkerTrig(pitch, false);
        const auto cp = LinkerTrig(pitch, true);
        const auto sy = LinkerTrig(yaw, false);
        const auto cy = LinkerTrig(yaw, true);
        const auto sr = LinkerTrig(roll, false);
        const auto cr = LinkerTrig(roll, true);

        // linker_pc keeps the products on the x87 stack, in extended
        // precision, until it stores the matrix. long double is that on x86;
        // rounding them early changes a few static-model axes.
        //
        using Extended = long double;
        axis[0][0] = static_cast<float>(static_cast<Extended>(cp) * cy);
        axis[0][1] = static_cast<float>(static_cast<Extended>(cp) * sy);
        axis[0][2] = -sp;

        const auto srSp = static_cast<Extended>(sr) * sp;
        axis[1][0] = static_cast<float>(static_cast<Extended>(cy) * srSp - static_cast<Extended>(cr) * sy);
        axis[1][1] = static_cast<float>(srSp * sy + static_cast<Extended>(cr) * cy);
        axis[1][2] = static_cast<float>(static_cast<Extended>(sr) * cp);

        const auto crSp = static_cast<Extended>(cr) * sp;
        axis[2][0] = static_cast<float>(static_cast<Extended>(cy) * crSp - -static_cast<Extended>(sy) * sr);
        axis[2][1] = static_cast<float>(static_cast<Extended>(sy) * crSp - static_cast<Extended>(cy) * sr);
        axis[2][2] = static_cast<float>(static_cast<Extended>(cr) * cp);
    }

    [[nodiscard]] inline float LinkerQuatSizeSq(const float (&candidate)[4], const size_t candidateIndex)
    {
        switch (candidateIndex)
        {
        case 0:
            return LinkerFloat(static_cast<double>(candidate[3]) * candidate[3] + static_cast<double>(candidate[1]) * candidate[1]
                               + static_cast<double>(candidate[0]) * candidate[0] + static_cast<double>(candidate[2]) * candidate[2]);

        case 1:
            return LinkerFloat(static_cast<double>(candidate[3]) * candidate[3] + static_cast<double>(candidate[2]) * candidate[2]
                               + static_cast<double>(candidate[0]) * candidate[0] + static_cast<double>(candidate[1]) * candidate[1]);

        case 2:
            return LinkerFloat(static_cast<double>(candidate[3]) * candidate[3] + static_cast<double>(candidate[2]) * candidate[2]
                               + static_cast<double>(candidate[0]) * candidate[0] + static_cast<double>(candidate[1]) * candidate[1]);

        default:
            return LinkerFloat(static_cast<double>(candidate[0]) * candidate[0] + static_cast<double>(candidate[1]) * candidate[1]
                               + static_cast<double>(candidate[2]) * candidate[2] + static_cast<double>(candidate[3]) * candidate[3]);
        }
    }

    inline void AxisToQuat(const float (&axis)[3][3], float (&quat)[4])
    {
        float candidates[4][4]{};
        candidates[0][0] = LinkerFloat(static_cast<double>(axis[1][2]) - axis[2][1]);
        candidates[0][1] = LinkerFloat(static_cast<double>(axis[2][0]) - axis[0][2]);
        candidates[0][2] = LinkerFloat(static_cast<double>(axis[0][1]) - axis[1][0]);
        candidates[0][3] = LinkerFloat(static_cast<double>(axis[1][1]) + axis[0][0] + axis[2][2] + 1.0);

        candidates[1][0] = LinkerFloat(static_cast<double>(axis[2][0]) + axis[0][2]);
        candidates[1][1] = LinkerFloat(static_cast<double>(axis[2][1]) + axis[1][2]);
        candidates[1][2] = LinkerFloat(static_cast<double>(axis[2][2]) - axis[1][1] - axis[0][0] + 1.0);
        candidates[1][3] = candidates[0][2];

        candidates[2][0] = LinkerFloat(static_cast<double>(axis[0][0]) - axis[1][1] - axis[2][2] + 1.0);
        candidates[2][1] = LinkerFloat(static_cast<double>(axis[1][0]) + axis[0][1]);
        candidates[2][2] = candidates[1][0];
        candidates[2][3] = candidates[0][0];

        candidates[3][0] = candidates[2][1];
        candidates[3][1] = LinkerFloat(static_cast<double>(axis[1][1]) - axis[0][0] - axis[2][2] + 1.0);
        candidates[3][2] = candidates[1][1];
        candidates[3][3] = candidates[0][1];

        auto selectedCandidate = 3uz;
        auto selectedSizeSq = 0.0f;

        for (auto candidateIndex = 0uz; candidateIndex < 4uz; candidateIndex++)
        {
            const auto sizeSq = LinkerQuatSizeSq(candidates[candidateIndex], candidateIndex);

            selectedCandidate = candidateIndex;
            selectedSizeSq = sizeSq;

            if (sizeSq >= 1.0f)
                break;
        }

        const auto sqrtSize = LinkerFloat(std::sqrt(static_cast<double>(selectedSizeSq)));
        const auto scale = LinkerFloat(1.0 / sqrtSize);
        for (auto component = 0uz; component < 4uz; component++)
            quat[component] = LinkerFloat(static_cast<double>(candidates[selectedCandidate][component]) * scale);
    }

    inline void StaticModelInvScaledAxis(const std::array<float, 3>& angles, const float scale, float (&invScaledAxis)[3][3])
    {
        float axis[3][3]{};
        AnglesToAxis(angles, axis);

        const auto invScale = LinkerFloat(1.0 / scale);
        for (auto row = 0u; row < 3u; row++)
        {
            for (auto column = 0u; column < 3u; column++)
                invScaledAxis[column][row] = LinkerFloat(static_cast<double>(axis[row][column]) * invScale);
        }
    }
} // namespace IW3::d3dbsp
