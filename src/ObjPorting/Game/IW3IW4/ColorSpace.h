#pragma once

float stbir_srgb_to_linear_float(float value);
float stbir_linear_to_srgb_float(float value);

namespace porting::iw3_iw4
{
    [[nodiscard]] inline float SrgbToLinear(const float value)
    {
        return stbir_srgb_to_linear_float(value);
    }

    [[nodiscard]] inline float LinearToSrgb(const float value)
    {
        return stbir_linear_to_srgb_float(value);
    }
} // namespace porting::iw3_iw4
