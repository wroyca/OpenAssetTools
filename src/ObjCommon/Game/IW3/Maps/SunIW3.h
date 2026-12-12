#pragma once

#include <array>
#include <cmath>
#include <cstdlib>
#include <string>

namespace IW3::sun
{
    constexpr auto DVAR_SPRITE_SHADER = "r_sunsprite_shader";
    constexpr auto DVAR_SPRITE_SIZE = "r_sunsprite_size";
    constexpr auto DVAR_FLARE_SHADER = "r_sunflare_shader";
    constexpr auto DVAR_FLARE_MIN_SIZE = "r_sunflare_min_size";
    constexpr auto DVAR_FLARE_MIN_ANGLE = "r_sunflare_min_angle";
    constexpr auto DVAR_FLARE_MAX_SIZE = "r_sunflare_max_size";
    constexpr auto DVAR_FLARE_MAX_ANGLE = "r_sunflare_max_angle";
    constexpr auto DVAR_FLARE_MAX_ALPHA = "r_sunflare_max_alpha";
    constexpr auto DVAR_FLARE_FADE_IN = "r_sunflare_fadein";
    constexpr auto DVAR_FLARE_FADE_OUT = "r_sunflare_fadeout";
    constexpr auto DVAR_BLIND_MIN_ANGLE = "r_sunblind_min_angle";
    constexpr auto DVAR_BLIND_MAX_ANGLE = "r_sunblind_max_angle";
    constexpr auto DVAR_BLIND_MAX_DARKEN = "r_sunblind_max_darken";
    constexpr auto DVAR_BLIND_FADE_IN = "r_sunblind_fadein";
    constexpr auto DVAR_BLIND_FADE_OUT = "r_sunblind_fadeout";
    constexpr auto DVAR_GLARE_MIN_ANGLE = "r_sunglare_min_angle";
    constexpr auto DVAR_GLARE_MAX_ANGLE = "r_sunglare_max_angle";
    constexpr auto DVAR_GLARE_MAX_LIGHTEN = "r_sunglare_max_lighten";
    constexpr auto DVAR_GLARE_FADE_IN = "r_sunglare_fadein";
    constexpr auto DVAR_GLARE_FADE_OUT = "r_sunglare_fadeout";
    constexpr auto DVAR_FX_POSITION = "r_sun_fx_position";

    inline std::string GetFileNameForWorld(const std::string& bspName)
    {
        auto name = bspName;
        if (const auto separator = name.find_last_of("/\\"); separator != std::string::npos)
            name = name.substr(separator + 1);
        if (const auto extension = name.find('.'); extension != std::string::npos)
            name = name.substr(0, extension);

        return "sun/" + name + ".sun";
    }

    inline float ParseFloat(const std::string& text)
    {
        return static_cast<float>(std::strtod(text.c_str(), nullptr));
    }

    inline float AngleToDot(const float degrees)
    {
        const auto radians = static_cast<float>(static_cast<double>(degrees) * 0.01745329238474369);
        return static_cast<float>(std::cos(static_cast<double>(radians)));
    }

    inline int SecondsToMilliseconds(const float seconds)
    {
        const auto milliseconds = static_cast<float>(static_cast<double>(seconds) * 1000.0);
        return static_cast<int>(static_cast<double>(milliseconds) + 9.313225746154785e-10);
    }

    inline std::array<float, 3> AnglesToForward(const float pitch, const float yaw)
    {
        const auto yawRadians = static_cast<float>(static_cast<double>(yaw) * 0.01745329238474369);
        const auto cosYaw = static_cast<float>(std::cos(static_cast<double>(yawRadians)));
        const auto sinYaw = static_cast<float>(std::sin(static_cast<double>(yawRadians)));
        const auto pitchRadians = static_cast<float>(static_cast<double>(pitch) * 0.01745329238474369);
        const auto cosPitch = static_cast<float>(std::cos(static_cast<double>(pitchRadians)));
        const auto sinPitch = static_cast<float>(std::sin(static_cast<double>(pitchRadians)));

        return {
            static_cast<float>(static_cast<double>(cosPitch) * cosYaw),
            static_cast<float>(static_cast<double>(cosPitch) * sinYaw),
            -sinPitch,
        };
    }

    inline float HalfSize(const float size)
    {
        return static_cast<float>(static_cast<double>(size) * 0.5);
    }
} // namespace IW3::sun
