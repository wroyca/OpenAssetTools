#pragma once

#include "Game/IW3/IW3.h"
#include "Porting/NamespaceIsolation.h"

#include <cstdint>
#include <optional>
#include <string>

namespace porting::iw3_iw4
{
    constexpr auto MAX_PRIMARY_LIGHTS = 248u;

    enum class PrimaryLightType : std::uint8_t
    {
        NONE = 0,
        SUN = 1,
        SPOT = 2,
        OMNI = 3
    };

    [[nodiscard]] std::optional<std::string> CheckPrimaryLights(const IW3::ComWorld& world);
    [[nodiscard]] IsolationRule LightDefIsolation();
} // namespace porting::iw3_iw4
