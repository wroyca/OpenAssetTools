#pragma once

#include "Porting/NamespaceIsolation.h"

namespace porting::iw3_iw4
{
    [[nodiscard]] NamingPolicy MaterialNaming();
    [[nodiscard]] NamingPolicy ModelNaming();
    [[nodiscard]] NamingPolicy PhysPresetNaming();
    [[nodiscard]] NamingPolicy LoadedSoundNaming();
    [[nodiscard]] NamingPolicy CurveNaming();
    [[nodiscard]] NamingPolicy LightDefNaming();
    [[nodiscard]] NamingPolicy ImageNaming();
} // namespace porting::iw3_iw4
