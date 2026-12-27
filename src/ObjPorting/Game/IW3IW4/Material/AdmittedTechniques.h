#pragma once

#include "Porting/DestinationStock.h"
#include "Zone/Zone.h"

#include <array>
#include <expected>
#include <memory>
#include <span>
#include <string>

namespace porting::iw3_iw4
{
    inline constexpr auto ADMITTED_TECHNIQUE_ZONE = "admitted_techniques";
    inline constexpr std::array ADMITTED_TECHNIQUE_SETS{"wc_unlit_falloff_add_lin", "wc_l_sm_a0c0"};

    struct ComposedTechniqueSet
    {
        const char* m_name;
        const char* m_layout;
        const char* m_technique_set;
        unsigned m_technique_slot;
        const char* m_technique_name;
    };

    inline constexpr std::array COMPOSED_TECHNIQUE_SETS{
        ComposedTechniqueSet{
                             .m_name = "mc_unlit_nofog",
                             .m_layout = "mc_unlit_blend_lin",
                             .m_technique_set = "mc_effect_blend_nofog",
                             .m_technique_slot = 4u,
                             .m_technique_name = "vertcol_simple_dtex",
                             },
        ComposedTechniqueSet{
                             .m_name = "wc_unlit_nofog",
                             .m_layout = "wc_unlit_replace_lin_nocast",
                             .m_technique_set = "wc_l_sm_t0c0",
                             .m_technique_slot = 0u,
                             .m_technique_name = "vertcol_simple",
                             },
    };

    [[nodiscard]] std::expected<std::unique_ptr<Zone>, std::string> CreateAdmittedTechniqueZone(const DestinationStock& stock,
                                                                                                std::span<const Zone* const> techniqueZones);
} // namespace porting::iw3_iw4
