#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::uint32_t IW3_TRIGGER_BRUSH_CONTENTS = 0x08000001u;
    constexpr std::uint32_t IW4_TRIGGER_HULL_CONTENTS = 0x28000001u;

    struct TriggerGeometry
    {
        std::vector<IW4::TriggerModel> m_models;
        std::vector<IW4::TriggerHull> m_hulls;
        std::vector<IW4::TriggerSlab> m_slabs;
    };

    [[nodiscard]] std::expected<std::vector<unsigned>, std::string> BrushModelBrushes(const IW3::clipMap_t& clipMap, unsigned model);
    [[nodiscard]] std::expected<TriggerGeometry, std::string> BuildTriggerGeometry(const IW3::clipMap_t& clipMap, const std::vector<unsigned>& sourceModels);
} // namespace porting::iw3_iw4
