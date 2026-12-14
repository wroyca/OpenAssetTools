#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW4/IW4.h"
#include "Zone/Zone.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lit_test
{
    using Bits = std::pair<std::uint32_t, std::uint32_t>;

    inline const std::vector<unsigned char> IW3_ENTRIES_CULL_BACK{0, 1, 2, 3, 1, 255, 255, 1,   1,   1,   1,   1, 1,   1, 1, 1, 1,
                                                                  1, 1, 1, 1, 4, 4,   4,   255, 255, 255, 255, 5, 255, 1, 6, 1, 1};
    inline const std::vector<Bits> IW3_BITS_CULL_BACK{
        {0x00128812u, 0x0000000du},
        {0x18128812u, 0x0000000du},
        {0x00128812u, 0x0000003du},
        {0x18124812u, 0x0000000du},
        {0x18128928u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
        {0x18128941u, 0x0000002cu},
    };
    inline const std::vector<unsigned char> IW3_ENTRIES_CULL_NONE{0, 1, 2, 1, 1, 255, 255, 1,   1,   1,   1,   1, 1,   1, 1, 1, 1,
                                                                  1, 1, 1, 1, 3, 3,   3,   255, 255, 255, 255, 4, 255, 1, 5, 1, 1};
    inline const std::vector<Bits> IW3_BITS_CULL_NONE{
        {0x00124812u, 0x0000000du},
        {0x18124812u, 0x0000000du},
        {0x00124812u, 0x0000003du},
        {0x18124928u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
        {0x18124941u, 0x0000002cu},
    };

    inline std::vector<unsigned char> Iw4Entries()
    {
        return {0, 1, 2, 1, 3, 255, 255, 255, 255, 3, 3, 3, 3, 3, 3, 3, 3,   3,   3,   3,   3, 3,   3, 3,
                3, 3, 3, 3, 3, 3,   3,   3,   3,   3, 3, 3, 3, 4, 4, 4, 255, 255, 255, 255, 5, 255, 3, 3};
    }

    inline const std::vector<Bits> IW4_BITS_CULL_BACK{
        {0x00128812u, 0xe49e490du},
        {0x18128812u, 0x0000000du},
        {0x00128812u, 0x0000003du},
        {0x58128812u, 0x0000000du},
        {0x58128922u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
    };
    inline const std::vector<Bits> IW4_BITS_CULL_NONE{
        {0x00124812u, 0xe49e490du},
        {0x18124812u, 0x0000000du},
        {0x00124812u, 0x0000003du},
        {0x58124812u, 0x0000000du},
        {0x58124922u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
    };

    inline const std::vector<unsigned char> IW3_ALPHA_TESTED_ENTRIES_CULL_BACK{0, 1, 2, 3, 4, 255, 255, 4,   4,   4,   4,   4, 4,   4,   4,   4, 4,
                                                                               4, 4, 4, 4, 5, 5,   5,   255, 255, 255, 255, 6, 255, 255, 255, 4, 4};
    inline const std::vector<Bits> IW3_ALPHA_TESTED_BITS_CULL_BACK{
        {0x0012b012u, 0x0000000du},
        {0x18128812u, 0x0000000du},
        {0x0012b012u, 0x0000003du},
        {0x18127012u, 0x0000000du},
        {0x1812b012u, 0x0000000du},
        {0x1812b128u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
    };
    inline const std::vector<unsigned char> IW3_ALPHA_TESTED_ENTRIES_CULL_NONE{0, 1, 2, 3, 3, 255, 255, 3,   3,   3,   3,   3, 3,   3,   3,   3, 3,
                                                                               3, 3, 3, 3, 4, 4,   4,   255, 255, 255, 255, 5, 255, 255, 255, 3, 3};
    inline const std::vector<Bits> IW3_ALPHA_TESTED_BITS_CULL_NONE{
        {0x00127012u, 0x0000000du},
        {0x18124812u, 0x0000000du},
        {0x00127012u, 0x0000003du},
        {0x18127012u, 0x0000000du},
        {0x18127128u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
    };

    inline std::vector<unsigned char> Iw4AlphaTestedEntries()
    {
        return {0, 1, 2, 3, 4, 255, 255, 255, 255, 4, 4, 4, 4, 4, 4, 4, 4,   4,   4,   4,   4, 4,   4, 4,
                4, 4, 4, 4, 4, 4,   4,   4,   4,   4, 4, 4, 4, 5, 5, 5, 255, 255, 255, 255, 6, 255, 4, 4};
    }

    inline const std::vector<Bits> IW4_ALPHA_TESTED_BITS_CULL_BACK{
        {0x0012b012u, 0xe49e490du},
        {0x18128812u, 0x0000000du},
        {0x0012b012u, 0x0000003du},
        {0x1812b012u, 0x0000000du},
        {0x5812b012u, 0x0000000du},
        {0x5812b122u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
    };
    inline const std::vector<Bits> IW4_ALPHA_TESTED_BITS_CULL_NONE{
        {0x00127012u, 0xe49e490du},
        {0x18124812u, 0x0000000du},
        {0x00127012u, 0x0000003du},
        {0x18127012u, 0x0000000du},
        {0x58127012u, 0x0000000du},
        {0x58127122u, 0xe0040048u},
        {0x88128812u, 0xe49e492cu},
    };

    inline const std::vector<unsigned char> IW3_BLENDED_ENTRIES{255, 255, 255, 255, 0, 255, 255, 1,   1,   1,   1,   1, 1,   1,   1,   1, 1,
                                                                1,   1,   1,   1,   2, 2,   2,   255, 255, 255, 255, 3, 255, 255, 255, 0, 0};
    inline const std::vector<Bits> IW3_BLENDED_BITS_CULL_BACK{
        {0x19289165u, 0x0000000cu},
        {0x19289162u, 0x0000000cu},
        {0x18129128u, 0xe004004cu},
        {0x88128812u, 0xe49e492cu},
    };
    inline const std::vector<Bits> IW3_BLENDED_BITS_CULL_NONE{
        {0x19285165u, 0x0000000cu},
        {0x19285162u, 0x0000000cu},
        {0x18125128u, 0xe004004cu},
        {0x88128812u, 0xe49e492cu},
    };

    inline std::vector<unsigned char> Iw4BlendedEntries()
    {
        return {255, 255, 255, 255, 0, 255, 255, 255, 255, 1, 1, 1, 1, 1, 1, 1, 1,   1,   1,   1,   1, 1,   1, 1,
                1,   1,   1,   1,   1, 1,   1,   1,   1,   1, 1, 1, 1, 2, 2, 2, 255, 255, 255, 255, 3, 255, 0, 0};
    }

    inline const std::vector<Bits> IW4_BLENDED_BITS_CULL_BACK{
        {0x59289165u, 0x0000000cu},
        {0x58129162u, 0x0000000cu},
        {0x58129125u, 0xe004004cu},
        {0x88128812u, 0xe49e492cu},
    };
    inline const std::vector<Bits> IW4_BLENDED_BITS_CULL_NONE{
        {0x59285165u, 0x0000000cu},
        {0x58125162u, 0x0000000cu},
        {0x58125125u, 0xe004004cu},
        {0x88128812u, 0xe49e492cu},
    };

    constexpr unsigned char STATE_FLAGS_BLENDED_CULL_BACK = 49;
    constexpr unsigned char STATE_FLAGS_BLENDED_CULL_NONE = 48;

    constexpr unsigned SPECULAR_MAP_HASH = 0x34ecccb3u;
    constexpr unsigned NORMAL_MAP_HASH = 0x59d30d0fu;
    constexpr unsigned COLOR_MAP_HASH = 0xa0ab1041u;
    constexpr unsigned DETAIL_MAP_HASH = 0xeb529b4du;
    constexpr unsigned char STATE_FLAGS_CULL_BACK = 121;
    constexpr unsigned char STATE_FLAGS_CULL_NONE = 56;

    struct LitSpec
    {
        bool m_specular = true;
        bool m_cull_back = true;
        unsigned char m_sort_key = 0;
        unsigned char m_game_flags = 0x50;
        unsigned m_surface_type_bits = 1u << 12;
        std::array<float, 4> m_env_map_parms{};
        std::array<float, 4> m_color_tint{1.0f, 1.0f, 1.0f, 1.0f};
        std::optional<std::array<float, 4>> m_detail_scale;
        bool m_detail_texture = true;
        unsigned char m_sampler_state = 11;
        std::vector<Bits> m_bits;
        std::vector<unsigned char> m_entries;
        unsigned char m_state_flags = 0;
        bool m_state_flags_set = false;
    };

    template<typename Techset_t, typename Technique_t, typename Argument_t>
    XAssetInfoGeneric* AddSyntheticLitTechset(Zone& zone, const asset_type_t type, const std::string& name, const std::vector<unsigned char>& entries)
    {
        auto& memory = zone.Memory();
        auto* technique = memory.Alloc<Technique_t>();
        technique->name = memory.Dup("synthetic_lit");
        technique->passCount = 1;
        auto& pass = technique->passArray[0];
        auto* args = memory.Alloc<Argument_t>(3);
        args[0].type = 4;
        args[0].dest = 4;
        args[0].u.codeSampler = 3;
        args[1].type = 2;
        args[1].dest = 0;
        args[1].u.nameHash = COLOR_MAP_HASH;
        args[2].type = 2;
        args[2].dest = 5;
        args[2].u.nameHash = NORMAL_MAP_HASH;
        pass.perObjArgCount = 1;
        pass.stableArgCount = 2;
        pass.args = args;

        auto* techset = memory.Alloc<Techset_t>();
        techset->name = memory.Dup(name.c_str());
        for (auto i = 0u; i < entries.size(); i++)
        {
            if (entries[i] != 255)
                techset->techniques[i] = technique;
        }

        return zone.m_pools.AddAsset(type, name, techset, {}, {}, {});
    }

    template<typename Material_t, typename Image_t>
    Material_t* MakeLitMaterial(Zone& zone,
                                const std::string& name,
                                const std::vector<XAssetInfoGeneric*>& images,
                                XAssetInfoGeneric* techset,
                                const LitSpec& spec,
                                const unsigned char detailSemantic)
    {
        using TextureDef_t = std::remove_pointer_t<decltype(Material_t::textureTable)>;
        using ConstantDef_t = std::remove_pointer_t<decltype(Material_t::constantTable)>;
        using StateBits_t = std::remove_pointer_t<decltype(Material_t::stateBitsTable)>;

        auto& memory = zone.Memory();
        auto* material = memory.Alloc<Material_t>();
        material->info.name = memory.Dup(name.c_str());
        material->info.gameFlags = spec.m_game_flags;
        material->info.sortKey = spec.m_sort_key;
        material->info.textureAtlasRowCount = 1;
        material->info.textureAtlasColumnCount = 1;
        material->info.surfaceTypeBits = spec.m_surface_type_bits;
        material->techniqueSet = static_cast<decltype(material->techniqueSet)>(techset->m_ptr);

        struct Role
        {
            unsigned m_hash;
            char m_start;
            unsigned char m_semantic;
        };

        std::vector<Role> roles;
        if (spec.m_specular)
            roles.emplace_back(Role{SPECULAR_MAP_HASH, 's', 8});
        roles.emplace_back(Role{NORMAL_MAP_HASH, 'n', 5});
        roles.emplace_back(Role{COLOR_MAP_HASH, 'c', 2});
        if (spec.m_detail_scale && spec.m_detail_texture)
            roles.emplace_back(Role{DETAIL_MAP_HASH, 'd', detailSemantic});

        auto* textures = memory.Alloc<TextureDef_t>(roles.size());
        for (auto i = 0u; i < roles.size(); i++)
        {
            textures[i].nameHash = roles[i].m_hash;
            textures[i].nameStart = roles[i].m_start;
            textures[i].nameEnd = 'p';
            std::memcpy(&textures[i].samplerState, &spec.m_sampler_state, 1);
            textures[i].semantic = roles[i].m_semantic;
            textures[i].u.image = static_cast<Image_t*>(images[spec.m_specular ? i : i + 1]->m_ptr);
        }
        material->textureTable = textures;
        material->textureCount = static_cast<unsigned char>(roles.size());

        const auto constantCount = 1u + (spec.m_specular ? 1u : 0u) + (spec.m_detail_scale ? 1u : 0u);
        auto* constants = memory.Alloc<ConstantDef_t>(constantCount);
        auto setConstant = [](ConstantDef_t& constant, const unsigned hash, const char* constantName, const std::array<float, 4>& value)
        {
            constant.nameHash = hash;
            std::strncpy(constant.name, constantName, sizeof(constant.name));
            constant.literal.x = value[0];
            constant.literal.y = value[1];
            constant.literal.z = value[2];
            constant.literal.w = value[3];
        };
        auto next = 0u;
        if (spec.m_detail_scale)
            setConstant(constants[next++], porting::iw3_iw4::DETAIL_SCALE_HASH, "detailScale", *spec.m_detail_scale);
        if (spec.m_specular)
            setConstant(constants[next++], porting::iw3_iw4::ENV_MAP_PARMS_HASH, "envMapParms", spec.m_env_map_parms);
        setConstant(constants[constantCount - 1], porting::iw3_iw4::COLOR_TINT_HASH, "colorTint", spec.m_color_tint);
        material->constantTable = constants;
        material->constantCount = static_cast<unsigned char>(constantCount);

        std::ranges::copy(spec.m_entries, reinterpret_cast<unsigned char*>(material->stateBitsEntry));
        auto* stateBits = memory.Alloc<StateBits_t>(spec.m_bits.size());
        for (auto i = 0u; i < spec.m_bits.size(); i++)
        {
            stateBits[i].loadBits.raw[0] = spec.m_bits[i].first;
            stateBits[i].loadBits.raw[1] = spec.m_bits[i].second;
        }
        material->stateBitsTable = stateBits;
        material->stateBitsCount = static_cast<unsigned char>(spec.m_bits.size());
        material->stateFlags = spec.m_state_flags_set ? spec.m_state_flags : (spec.m_cull_back ? STATE_FLAGS_CULL_BACK : STATE_FLAGS_CULL_NONE);
        return material;
    }

    inline XAssetInfoGeneric*
        AddIW3LitMaterial(Zone& zone, const std::string& name, const std::vector<XAssetInfoGeneric*>& images, XAssetInfoGeneric* techset, LitSpec spec = {})
    {
        if (spec.m_sort_key == 0)
            spec.m_sort_key = porting::iw3_iw4::LIT_OPAQUE_SORT_KEY_IW3;
        if (spec.m_env_map_parms == std::array<float, 4>{})
            spec.m_env_map_parms = {0.8f, 2.0f, 2.5f, 0.625f};
        if (spec.m_entries.empty())
        {
            spec.m_entries = spec.m_cull_back ? IW3_ENTRIES_CULL_BACK : IW3_ENTRIES_CULL_NONE;
            spec.m_bits = spec.m_cull_back ? IW3_BITS_CULL_BACK : IW3_BITS_CULL_NONE;
        }

        auto* material = MakeLitMaterial<IW3::Material, IW3::GfxImage>(zone, name, images, techset, spec, 2);
        material->cameraRegion = IW3::CAMERA_REGION_LIT;

        std::vector<XAssetInfoGeneric*> dependencies{techset};
        for (auto i = spec.m_specular ? 0u : 1u; i < images.size() && (i < 3u || (spec.m_detail_scale && spec.m_detail_texture)); i++)
            dependencies.emplace_back(images[i]);
        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_MATERIAL, name, material, std::move(dependencies), {}, {});
    }

    inline XAssetInfoGeneric*
        AddIW4LitMaterial(Zone& zone, const std::string& name, const std::vector<XAssetInfoGeneric*>& images, XAssetInfoGeneric* techset, LitSpec spec = {})
    {
        if (spec.m_sort_key == 0)
            spec.m_sort_key = porting::iw3_iw4::LIT_OPAQUE_SORT_KEY_IW4;
        if (spec.m_env_map_parms == std::array<float, 4>{})
            spec.m_env_map_parms = {0.2f, 0.5f, 2.5f, 2.0f};
        if (spec.m_entries.empty())
        {
            spec.m_entries = Iw4Entries();
            spec.m_bits = spec.m_cull_back ? IW4_BITS_CULL_BACK : IW4_BITS_CULL_NONE;
        }

        auto* material = MakeLitMaterial<IW4::Material, IW4::GfxImage>(zone, name, images, techset, spec, 3);
        material->cameraRegion = IW4::CAMERA_REGION_LIT_OPAQUE;

        std::vector<XAssetInfoGeneric*> dependencies{techset};
        for (auto i = spec.m_specular ? 0u : 1u; i < images.size() && (i < 3u || (spec.m_detail_scale && spec.m_detail_texture)); i++)
            dependencies.emplace_back(images[i]);
        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_MATERIAL, name, material, std::move(dependencies), {}, {});
    }
} // namespace lit_test
