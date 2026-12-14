#include "Porting/StockEquivalence.h"

#include "Game/IW4/IW4.h"

#include <cstring>

namespace
{
    bool SameName(const char* first, const char* second)
    {
        return first && second && std::strcmp(first, second) == 0;
    }

    template<typename Shader_t> bool SameShader(const Shader_t& first, const Shader_t& second)
    {
        const auto& firstProgram = first.prog.loadDef;
        const auto& secondProgram = second.prog.loadDef;
        return SameName(first.name, second.name) && firstProgram.program && secondProgram.program && firstProgram.programSize == secondProgram.programSize
               && firstProgram.loadForRenderer == secondProgram.loadForRenderer
               && std::memcmp(firstProgram.program, secondProgram.program, firstProgram.programSize * sizeof(*firstProgram.program)) == 0;
    }

    bool SameVertexDecl(const IW4::MaterialVertexDeclaration& first, const IW4::MaterialVertexDeclaration& second)
    {
        if (!SameName(first.name, second.name) || first.streamCount != second.streamCount || first.hasOptionalSource != second.hasOptionalSource)
            return false;

        for (auto i = 0u; i < first.streamCount; i++)
        {
            if (first.routing.data[i].source != second.routing.data[i].source || first.routing.data[i].dest != second.routing.data[i].dest)
                return false;
        }

        return true;
    }
} // namespace

namespace porting
{
    bool HaveSameStockContents(const GameId game, const XAssetInfoGeneric& first, const XAssetInfoGeneric& second)
    {
        if (first.m_type != second.m_type || first.IsReference() || second.IsReference() || !first.m_ptr || !second.m_ptr)
            return false;

        if (first.m_ptr == second.m_ptr)
            return true;

        if (game != GameId::IW4)
            return false;

        switch (first.m_type)
        {
        case IW4::ASSET_TYPE_VERTEXSHADER:
            return SameShader(*static_cast<const IW4::MaterialVertexShader*>(first.m_ptr), *static_cast<const IW4::MaterialVertexShader*>(second.m_ptr));
        case IW4::ASSET_TYPE_PIXELSHADER:
            return SameShader(*static_cast<const IW4::MaterialPixelShader*>(first.m_ptr), *static_cast<const IW4::MaterialPixelShader*>(second.m_ptr));
        case IW4::ASSET_TYPE_VERTEXDECL:
            return SameVertexDecl(*static_cast<const IW4::MaterialVertexDeclaration*>(first.m_ptr),
                                  *static_cast<const IW4::MaterialVertexDeclaration*>(second.m_ptr));
        default:
            return false;
        }
    }
} // namespace porting
