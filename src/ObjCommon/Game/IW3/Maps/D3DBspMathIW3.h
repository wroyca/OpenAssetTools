#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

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

        using Extended = double;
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

    struct ReflectionProbeColorCorrection
    {
        std::string name;
        float blackLevel;
        float whiteLevel;
        float gamma;
        float saturation;
    };

    [[nodiscard]] inline const std::vector<ReflectionProbeColorCorrection>& KnownReflectionProbeColorCorrections()
    {
        static const std::vector<ReflectionProbeColorCorrection> corrections{
            {.name = "default", .blackLevel = 0.3f,  .whiteLevel = 0.7f,  .gamma = 1.2f, .saturation = 0.5f},
            {.name = "linear",  .blackLevel = 0.1f,  .whiteLevel = 0.7f,  .gamma = 1.0f, .saturation = 1.0f},
            {.name = "none",    .blackLevel = 0.0f,  .whiteLevel = 1.0f,  .gamma = 1.0f, .saturation = 1.0f},
            {.name = "dim",     .blackLevel = 0.15f, .whiteLevel = 0.35f, .gamma = 1.0f, .saturation = 0.8f},
            {.name = "muted",   .blackLevel = 0.1f,  .whiteLevel = 0.45f, .gamma = 1.0f, .saturation = 0.8f},
            {.name = "vivid",   .blackLevel = 0.1f,  .whiteLevel = 0.45f, .gamma = 1.0f, .saturation = 1.5f},
            {.name = "soft",    .blackLevel = 0.2f,  .whiteLevel = 0.8f,  .gamma = 1.2f, .saturation = 0.6f},
            {.name = "rich",    .blackLevel = 0.1f,  .whiteLevel = 0.7f,  .gamma = 1.0f, .saturation = 1.2f},
            {.name = "pale",    .blackLevel = 0.2f,  .whiteLevel = 1.0f,  .gamma = 1.2f, .saturation = 0.6f},
            {.name = "deep",    .blackLevel = 0.2f,  .whiteLevel = 0.8f,  .gamma = 1.5f, .saturation = 0.6f},
            {.name = "bright",  .blackLevel = 0.1f,  .whiteLevel = 0.8f,  .gamma = 1.0f, .saturation = 1.0f},
            {.name = "flat",    .blackLevel = 0.2f,  .whiteLevel = 0.7f,  .gamma = 1.0f, .saturation = 1.0f},
            {.name = "dark",    .blackLevel = 0.1f,  .whiteLevel = 0.35f, .gamma = 1.0f, .saturation = 1.0f},
            {.name = "hazy",    .blackLevel = 0.15f, .whiteLevel = 0.5f,  .gamma = 0.8f, .saturation = 0.6f},
            {.name = "misty",   .blackLevel = 0.25f, .whiteLevel = 0.6f,  .gamma = 1.0f, .saturation = 0.8f},
            {.name = "gloomy",  .blackLevel = 0.07f, .whiteLevel = 0.4f,  .gamma = 1.0f, .saturation = 0.8f},
        };

        return corrections;
    }

    [[nodiscard]] inline uint32_t
        TransformReflectionProbeColor(const ReflectionProbeColorCorrection& correction, const uint8_t r, const uint8_t g, const uint8_t b)
    {
        constexpr double LUMA_R = 0.1140000000596046;
        constexpr double LUMA_G = 0.5870000123977661;
        constexpr double LUMA_B = 0.2989999949932098;
        constexpr float MAX_CHANNEL = 4.0f;
        constexpr float MIN_SCALE = 0.1f;

        const auto range = static_cast<float>(static_cast<double>(correction.whiteLevel) - static_cast<double>(correction.blackLevel));
        const uint8_t in[3]{r, g, b};
        float color[3];
        for (auto i = 0uz; i < 3uz; i++)
        {
            const auto value = static_cast<float>(static_cast<double>(in[i]) / 255.0);
            const auto level = static_cast<float>((static_cast<double>(value) - correction.blackLevel) / range);
            color[i] = static_cast<float>(std::pow(static_cast<double>(std::max(level, 0.0f)), static_cast<double>(correction.gamma)));
        }

        const auto luma = static_cast<float>(LUMA_G * color[1] + LUMA_R * color[0] + LUMA_B * color[2]);
        for (auto& channel : color)
            channel = static_cast<float>(correction.saturation * static_cast<double>(channel) + (1.0 - correction.saturation) * luma);

        auto scale = MIN_SCALE;
        for (auto& channel : color)
        {
            if (static_cast<float>(static_cast<double>(MAX_CHANNEL) - channel) < 0.0f)
                channel = MAX_CHANNEL;

            scale = std::max(scale, channel);
        }

        uint8_t out[3];
        for (auto i = 0uz; i < 3uz; i++)
        {
            const auto value = std::clamp(static_cast<float>(static_cast<double>(color[i]) / scale), 0.0f, 1.0f);
            out[i] = static_cast<uint8_t>(static_cast<int>(static_cast<double>(value) * 255.0));
        }

        const auto alpha = static_cast<uint8_t>(std::clamp(static_cast<int>(static_cast<double>(scale) * 0.25 * 255.0), 0, 255));
        return static_cast<uint32_t>(out[0]) | (static_cast<uint32_t>(out[1]) << 8u) | (static_cast<uint32_t>(out[2]) << 16u)
               | (static_cast<uint32_t>(alpha) << 24u);
    }
} // namespace IW3::d3dbsp
