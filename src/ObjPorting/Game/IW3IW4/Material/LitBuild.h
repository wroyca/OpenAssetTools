#pragma once

#include "Game/IW3IW4/WaterTransfer.h"
#include "MaterialLit.h"
#include "Utils/MemoryManager.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace porting::iw3_iw4
{
    template<typename Material_t, typename Image_t, typename Techset_t>
    Material_t* BuildLitMaterial(MemoryManager& memory,
                                 const std::string& name,
                                 const LitProperties& properties,
                                 const std::vector<Image_t*>& images,
                                 const std::array<float, 4>* envMapParms,
                                 const std::array<float, 4>* waterColor,
                                 const unsigned char detailSemantic,
                                 const StateTable& states,
                                 const unsigned char sortKey,
                                 const unsigned char gameFlags,
                                 Techset_t* techset,
                                 const unsigned char stateFlags,
                                 const unsigned char cameraRegion)
    {
        using TextureDef_t = std::remove_pointer_t<decltype(Material_t::textureTable)>;
        using ConstantDef_t = std::remove_pointer_t<decltype(Material_t::constantTable)>;
        using StateBits_t = std::remove_pointer_t<decltype(Material_t::stateBitsTable)>;

        auto* textures = memory.Alloc<TextureDef_t>(properties.m_textures.size());
        for (auto i = 0u; i < properties.m_textures.size(); i++)
        {
            const auto& texture = properties.m_textures[i];
            textures[i].nameHash = texture.m_name_hash;
            textures[i].nameStart = texture.m_name_start;
            textures[i].nameEnd = texture.m_name_end;
            std::memcpy(&textures[i].samplerState, &texture.m_sampler_state, 1);
            textures[i].semantic = properties.m_family->m_shading == LitShading::WATER && texture.m_name_hash == NORMAL_MAP_HASH
                                       ? WATER_MAP_SEMANTIC
                                       : LitTextureSemantic(texture.m_name_hash, detailSemantic);
            textures[i].u.image = images[i];
        }

        struct Constant
        {
            unsigned m_hash;
            const char* m_name;
            std::array<float, 4> m_value;
        };

        std::vector<Constant> values;
        if (properties.m_detail_scale)
            values.emplace_back(DETAIL_SCALE_HASH, "detailScale", DetailScaleConstant(*properties.m_detail_scale));
        if (envMapParms)
            values.emplace_back(ENV_MAP_PARMS_HASH, "envMapParms", *envMapParms);
        if (waterColor)
            values.emplace_back(WATER_COLOR_HASH, "waterColor", *waterColor);
        if (properties.m_color_tint)
            values.emplace_back(COLOR_TINT_HASH, "colorTint", *properties.m_color_tint);
        if (properties.m_feather)
            values.emplace_back(FEATHER_PARMS_HASH, "featherParms", *properties.m_feather);
        if (properties.m_distortion_scale)
            values.emplace_back(DISTORTION_SCALE_HASH, "distortionScale", *properties.m_distortion_scale);
        if (properties.m_eye_offset)
            values.emplace_back(EYE_OFFSET_PARMS_HASH, "eyeOffsetParms", *properties.m_eye_offset);
        if (properties.m_falloff)
        {
            values.emplace_back(FALLOFF_BEGIN_COLOR_HASH, "falloffBeginColor", properties.m_falloff->m_begin_color);
            values.emplace_back(FALLOFF_END_COLOR_HASH, "falloffEndColor", properties.m_falloff->m_end_color);
            values.emplace_back(FALLOFF_PARMS_HASH, "falloffParms", properties.m_falloff->m_parms);
        }
        if constexpr (std::is_same_v<Material_t, IW4::Material>)
        {
            if (properties.m_family->m_flag)
                values.emplace_back(FLAG_PARMS_HASH, "flagParms", IW3_FLAG_PARMS);
            if (properties.m_family->m_zero_eye_offset)
                values.emplace_back(EYE_OFFSET_PARMS_HASH, "eyeOffsetParms", ZERO_EYE_OFFSET);
        }
        std::ranges::sort(values, {}, &Constant::m_hash);

        const auto constantCount = static_cast<unsigned>(values.size());
        auto* constants = constantCount > 0u ? memory.Alloc<ConstantDef_t>(constantCount) : nullptr;
        for (auto i = 0u; i < constantCount; i++)
        {
            constants[i].nameHash = values[i].m_hash;
            std::strncpy(constants[i].name, values[i].m_name, sizeof(constants[i].name));
            constants[i].literal.x = values[i].m_value[0];
            constants[i].literal.y = values[i].m_value[1];
            constants[i].literal.z = values[i].m_value[2];
            constants[i].literal.w = values[i].m_value[3];
        }

        auto* stateBits = memory.Alloc<StateBits_t>(states.m_bits.size());
        for (auto i = 0u; i < states.m_bits.size(); i++)
        {
            stateBits[i].loadBits.raw[0] = states.m_bits[i].first;
            stateBits[i].loadBits.raw[1] = states.m_bits[i].second;
        }

        auto* material = memory.Alloc<Material_t>();
        material->info.name = memory.Dup(name.c_str());
        material->info.gameFlags = gameFlags;
        material->info.sortKey = sortKey;
        material->info.textureAtlasRowCount = properties.m_atlas_rows;
        material->info.textureAtlasColumnCount = properties.m_atlas_columns;
        material->info.surfaceTypeBits = properties.m_surface_type ? 1u << (properties.m_surface_type - 1u) : 0u;
        std::ranges::copy(states.m_entries, reinterpret_cast<unsigned char*>(material->stateBitsEntry));
        material->textureCount = static_cast<unsigned char>(properties.m_textures.size());
        material->constantCount = static_cast<unsigned char>(constantCount);
        material->stateBitsCount = static_cast<unsigned char>(states.m_bits.size());
        material->stateFlags = stateFlags;
        material->cameraRegion = cameraRegion;
        material->techniqueSet = techset;
        material->textureTable = textures;
        material->constantTable = constants;
        material->stateBitsTable = stateBits;
        return material;
    }
} // namespace porting::iw3_iw4
