#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetLookup.h"
#include "Shaders2d.h"
#include "Zone/Zone.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace material_test
{
    inline porting::AssetLookup ZoneLookup(const Zone& zone)
    {
        return [&zone](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
        {
            const auto* asset = zone.m_pools.GetAsset(type, name);
            return asset && !asset->IsReference() ? asset : nullptr;
        };
    }

    constexpr std::uint32_t BLEND_STATE_BITS_IW3 = 0x19285165u;
    constexpr std::uint32_t BLEND_STATE_BITS_IW4 = 0x18125165u;
    constexpr std::uint32_t REPLACE_STATE_BITS_IW3 = 0x18128812u;
    constexpr std::uint32_t REPLACE_STATE_BITS_IW4 = 0x18128812u;

    enum class TechsetVariant
    {
        STOCK,
        OTHER_PIXEL_SHADER,
        EXTRA_TECHNIQUE,
        NO_COLOR_MAP_ARGUMENT,
    };

    template<typename Shader_t> Shader_t* MakeShader(Zone& zone, const char* name, const std::span<const std::uint32_t> program, const bool alter)
    {
        auto& memory = zone.Memory();
        auto* shader = memory.Alloc<Shader_t>();
        shader->name = memory.Dup(name);
        auto* code = memory.Alloc<std::uint32_t>(program.size());
        std::ranges::copy(program, code);
        if (alter)
            code[program.size() - 2] ^= 1u;
        shader->prog.loadDef.program = reinterpret_cast<decltype(shader->prog.loadDef.program)>(code);
        shader->prog.loadDef.programSize = static_cast<uint16_t>(program.size());
        return shader;
    }

    template<typename Technique_t, typename Argument_t>
    Technique_t* MakeTechnique(Zone& zone, const char* name, const unsigned worldMatrix, const unsigned viewProjectionMatrix, const TechsetVariant variant)
    {
        auto& memory = zone.Memory();
        auto* technique = memory.Alloc<Technique_t>();
        technique->name = memory.Dup(name);
        technique->passCount = 1;

        auto& pass = technique->passArray[0];
        const auto argCount = variant == TechsetVariant::NO_COLOR_MAP_ARGUMENT ? 2u : 3u;
        auto* args = memory.Alloc<Argument_t>(argCount);
        args[0].type = 3;
        args[0].dest = 4;
        args[0].u.codeConst.index = static_cast<uint16_t>(worldMatrix);
        args[0].u.codeConst.rowCount = 4;
        args[1].type = 3;
        args[1].dest = 0;
        args[1].u.codeConst.index = static_cast<uint16_t>(viewProjectionMatrix);
        args[1].u.codeConst.rowCount = 4;
        if (argCount == 3)
        {
            args[2].type = 2;
            args[2].dest = 0;
            args[2].u.nameHash = porting::iw3_iw4::COLOR_MAP_HASH;
        }
        pass.perPrimArgCount = 1;
        pass.perObjArgCount = 1;
        pass.stableArgCount = static_cast<decltype(pass.stableArgCount)>(argCount - 2);
        pass.args = args;
        return technique;
    }

    template<typename Decl_t> void Route2d(Decl_t& decl, const unsigned texcoordDestination)
    {
        decl.streamCount = 3;
        decl.routing.data[0].source = 0;
        decl.routing.data[0].dest = 0;
        decl.routing.data[1].source = 1;
        decl.routing.data[1].dest = 2;
        decl.routing.data[2].source = 2;
        decl.routing.data[2].dest = static_cast<unsigned char>(texcoordDestination);
    }

    inline XAssetInfoGeneric* AddIW3Techset2d(Zone& zone, const TechsetVariant variant = TechsetVariant::STOCK)
    {
        auto& memory = zone.Memory();
        auto* technique = MakeTechnique<IW3::MaterialTechnique, IW3::MaterialShaderArgument>(
            zone, "vertcol_simple2d", IW3::CONST_SRC_CODE_TRANSPOSE_WORLD_MATRIX, IW3::CONST_SRC_CODE_TRANSPOSE_VIEW_PROJECTION_MATRIX, variant);

        auto& pass = technique->passArray[0];
        pass.vertexDecl = memory.Alloc<IW3::MaterialVertexDeclaration>();
        Route2d(*pass.vertexDecl, IW3::STREAM_DST_TEXCOORD_0);
        pass.vertexShader = MakeShader<IW3::MaterialVertexShader>(zone, "vertcol_simple.hlsl", porting::iw3_iw4::IW3_VERTCOL_SIMPLE_VS, false);
        pass.pixelShader = MakeShader<IW3::MaterialPixelShader>(
            zone, "vertcol_simple.hlsl", porting::iw3_iw4::IW3_VERTCOL_SIMPLE_PS, variant == TechsetVariant::OTHER_PIXEL_SHADER);
        pass.vertexShader->prog.loadDef.loadForRenderer = 1;
        pass.pixelShader->prog.loadDef.loadForRenderer = 1;

        auto* techset = memory.Alloc<IW3::MaterialTechniqueSet>();
        techset->name = memory.Dup("2d");
        techset->techniques[IW3::TECHNIQUE_UNLIT] = technique;
        if (variant == TechsetVariant::EXTRA_TECHNIQUE)
            techset->techniques[IW3::TECHNIQUE_EMISSIVE] = technique;

        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_TECHNIQUE_SET, "2d", techset, {}, {}, {});
    }

    inline XAssetInfoGeneric* AddIW4Techset2d(Zone& zone, const TechsetVariant variant = TechsetVariant::STOCK)
    {
        auto& memory = zone.Memory();
        auto* technique = MakeTechnique<IW4::MaterialTechnique, IW4::MaterialShaderArgument>(
            zone, "trivial_vertcol_simple2d", IW4::CONST_SRC_CODE_TRANSPOSE_WORLD_MATRIX0, IW4::CONST_SRC_CODE_TRANSPOSE_VIEW_PROJECTION_MATRIX, variant);

        auto& pass = technique->passArray[0];
        pass.vertexDecl = memory.Alloc<IW4::MaterialVertexDeclaration>();
        pass.vertexDecl->name = memory.Dup("ppcc0t0t0");
        Route2d(*pass.vertexDecl, IW4::STREAM_DST_TEXCOORD_0);
        pass.vertexShader = MakeShader<IW4::MaterialVertexShader>(zone, "trivial_vertcol_simple.hlsl", porting::iw3_iw4::IW4_TRIVIAL_VERTCOL_SIMPLE_VS, false);
        pass.pixelShader = MakeShader<IW4::MaterialPixelShader>(
            zone, "trivial_vertcol_simple.hlsl", porting::iw3_iw4::IW4_TRIVIAL_VERTCOL_SIMPLE_PS, variant == TechsetVariant::OTHER_PIXEL_SHADER);

        auto* decl = zone.m_pools.AddAsset(IW4::ASSET_TYPE_VERTEXDECL, pass.vertexDecl->name, pass.vertexDecl, {}, {}, {});
        auto* vertexShader = zone.m_pools.AddAsset(IW4::ASSET_TYPE_VERTEXSHADER, pass.vertexShader->name, pass.vertexShader, {}, {}, {});
        auto* pixelShader = zone.m_pools.AddAsset(IW4::ASSET_TYPE_PIXELSHADER, pass.pixelShader->name, pass.pixelShader, {}, {}, {});

        auto* techset = memory.Alloc<IW4::MaterialTechniqueSet>();
        techset->name = memory.Dup("2d");
        techset->techniques[IW4::TECHNIQUE_UNLIT] = technique;
        if (variant == TechsetVariant::EXTRA_TECHNIQUE)
            techset->techniques[IW4::TECHNIQUE_EMISSIVE] = technique;

        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "2d", techset, {decl, vertexShader, pixelShader}, {}, {});
    }

    struct Material2dSpec
    {
        unsigned char m_sort_key = 0;
        std::uint32_t m_state_bits_0 = 0;
        unsigned char m_game_flags = 0;
        unsigned char m_semantic = 2;
        unsigned char m_sampler_state = 0xe2;
        unsigned char m_atlas_rows = 1;
        bool m_with_color_map = true;
    };

    template<typename Material_t, typename Image_t, typename Techset_t, size_t EntryCount>
    Material_t* MakeMaterial2d(
        Zone& zone, const std::string& name, XAssetInfoGeneric* image, XAssetInfoGeneric* techset, const Material2dSpec& spec, const unsigned unlit)
    {
        auto& memory = zone.Memory();
        auto* material = memory.Alloc<Material_t>();
        material->info.name = memory.Dup(name.c_str());
        material->info.gameFlags = spec.m_game_flags;
        material->info.sortKey = spec.m_sort_key;
        material->info.textureAtlasRowCount = spec.m_atlas_rows;
        material->info.textureAtlasColumnCount = 1;
        std::fill_n(material->stateBitsEntry, EntryCount, -1);
        material->stateBitsEntry[unlit] = 0;
        material->stateBitsCount = 1;
        material->techniqueSet = static_cast<Techset_t*>(techset->m_ptr);

        if (spec.m_with_color_map)
        {
            auto* texture = memory.Alloc<std::remove_pointer_t<decltype(material->textureTable)>>();
            texture->nameHash = porting::iw3_iw4::COLOR_MAP_HASH;
            texture->nameStart = 'c';
            texture->nameEnd = 'p';
            std::memcpy(&texture->samplerState, &spec.m_sampler_state, 1);
            texture->semantic = spec.m_semantic;
            texture->u.image = static_cast<Image_t*>(image->m_ptr);
            material->textureTable = texture;
            material->textureCount = 1;
        }

        auto* stateBits = memory.Alloc<std::remove_pointer_t<decltype(material->stateBitsTable)>>();
        stateBits->loadBits.raw[0] = spec.m_state_bits_0;
        stateBits->loadBits.raw[1] = porting::iw3_iw4::STATE_BITS_1_2D;
        material->stateBitsTable = stateBits;
        return material;
    }

    inline XAssetInfoGeneric*
        AddIW3Material2d(Zone& zone, const std::string& name, XAssetInfoGeneric* image, XAssetInfoGeneric* techset, Material2dSpec spec = {})
    {
        if (spec.m_sort_key == 0)
            spec.m_sort_key = 43;
        if (spec.m_state_bits_0 == 0)
            spec.m_state_bits_0 = BLEND_STATE_BITS_IW3;

        auto* material = MakeMaterial2d<IW3::Material, IW3::GfxImage, IW3::MaterialTechniqueSet, IW3::TECHNIQUE_COUNT>(
            zone, name, image, techset, spec, IW3::TECHNIQUE_UNLIT);
        material->cameraRegion = IW3::CAMERA_REGION_NONE;

        std::vector<XAssetInfoGeneric*> dependencies{techset};
        if (spec.m_with_color_map)
            dependencies.emplace_back(image);
        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_MATERIAL, name, material, std::move(dependencies), {}, {});
    }

    inline XAssetInfoGeneric*
        AddIW4Material2d(Zone& zone, const std::string& name, XAssetInfoGeneric* image, XAssetInfoGeneric* techset, Material2dSpec spec = {})
    {
        if (spec.m_sort_key == 0)
            spec.m_sort_key = 47;
        if (spec.m_state_bits_0 == 0)
            spec.m_state_bits_0 = BLEND_STATE_BITS_IW4;

        auto* material = MakeMaterial2d<IW4::Material, IW4::GfxImage, IW4::MaterialTechniqueSet, IW4::TECHNIQUE_COUNT>(
            zone, name, image, techset, spec, IW4::TECHNIQUE_UNLIT);
        material->stateFlags = porting::iw3_iw4::Iw4StateFlagsFor2d(spec.m_state_bits_0);
        material->cameraRegion = IW4::CAMERA_REGION_NONE;

        std::vector<XAssetInfoGeneric*> dependencies{techset};
        if (spec.m_with_color_map)
            dependencies.emplace_back(image);
        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_MATERIAL, name, material, std::move(dependencies), {}, {});
    }
} // namespace material_test
