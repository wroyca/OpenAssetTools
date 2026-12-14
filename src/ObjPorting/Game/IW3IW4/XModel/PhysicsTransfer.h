#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Utils/MemoryManager.h"

#include <expected>
#include <string>

namespace porting::iw3_iw4
{
    constexpr int IW3_PHYS_GEOM_BRUSH = 0;
    constexpr int IW3_PHYS_GEOM_BOX = 1;
    constexpr int IW3_PHYS_GEOM_CYLINDER = 4;

    constexpr int IW4_PHYS_GEOM_BRUSH = 0;
    constexpr int IW4_PHYS_GEOM_BOX = 1;
    constexpr int IW4_PHYS_GEOM_CYLINDER = 5;

    [[nodiscard]] std::expected<IW4::PhysCollmap*, std::string>
        CreatePhysCollmap(MemoryManager& memory, const IW3::PhysGeomList& source, const std::string& name);

    [[nodiscard]] std::expected<IW3::PhysGeomList*, std::string> CreatePhysGeomList(MemoryManager& memory, const IW4::PhysCollmap& source);
} // namespace porting::iw3_iw4
