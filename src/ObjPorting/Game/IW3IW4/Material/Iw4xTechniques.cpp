#include "Iw4xTechniques.h"

#include "Shader/D3D9ShaderAnalyser.h"

#include <array>
#include <cstring>
#include <format>
#include <unordered_map>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::uint32_t END_TOKEN = 0x0000FFFFu;
        constexpr std::uint32_t COMMENT_OPCODE = 0xFFFEu;
        constexpr std::uint32_t MUL_OPCODE = 5u;
        constexpr std::uint32_t TEXLDL_OPCODE = 95u;
        constexpr std::uint32_t REGISTER_MASK = 0x30001FFFu;
        constexpr std::uint32_t REGISTER_NUMBER_MASK = 0x7FFu;
        constexpr std::uint32_t SOURCE_MODIFIER_MASK = 0x0F000000u;
        constexpr std::uint32_t WRITE_XYZ = 0x7u;
        constexpr std::uint32_t CONSTANT_WWWW = 0xA0FF0000u;
        constexpr auto SKIN_MARKER = "r0c0n0s0";

        unsigned InstructionLength(const std::uint32_t token)
        {
            return (token >> 24) & 0xFu;
        }

        std::optional<unsigned> FindConstant(const d3d9::ShaderInfo& info, const char* name, const d3d9::RegisterSet registerSet)
        {
            for (const auto& constant : info.m_constants)
            {
                if (constant.m_name == name && constant.m_register_set == registerSet)
                    return constant.m_register_index;
            }
            return std::nullopt;
        }

        template<typename Shader_t> const Shader_t* ResolveShader(const Shader_t* shader, const DestinationStock& stock, const asset_type_t type)
        {
            if (!shader || !shader->name || shader->name[0] != ',')
                return shader;
            const auto* resolved = stock.Find(type, shader->name + 1);
            return resolved ? static_cast<const Shader_t*>(resolved->m_ptr) : nullptr;
        }
    } // namespace

    std::expected<std::optional<std::vector<std::uint32_t>>, std::string> ScaleProbeByEnvMapW(const std::span<const std::uint32_t> program)
    {
        const auto info = d3d9::ShaderAnalyser::GetShaderInfo(program.data(), program.size_bytes());
        if (!info)
            return std::unexpected("its constant table could not be read");

        const auto probe = FindConstant(*info, "reflectionProbeSampler", d3d9::RegisterSet::SAMPLER);
        if (!probe)
            return std::nullopt;
        const auto env = FindConstant(*info, "envMapParms", d3d9::RegisterSet::FLOAT_4);
        if (!env)
            return std::unexpected("it samples the reflection probe without envMapParms in a constant register");

        std::optional<std::size_t> sample;
        auto position = std::size_t{1};
        while (position < program.size() && program[position] != END_TOKEN)
        {
            const auto token = program[position];
            if ((token & 0xFFFFu) == COMMENT_OPCODE)
            {
                position += 1u + ((token >> 16) & 0x7FFFu);
                continue;
            }

            const auto length = InstructionLength(token);
            if (position + length >= program.size())
                return std::unexpected("its last instruction runs past the end of the program");
            if ((token & 0xFFFFu) == TEXLDL_OPCODE && (program[position + 3] & REGISTER_NUMBER_MASK) == *probe)
            {
                if (sample)
                    return std::unexpected("it samples the reflection probe more than once");
                sample = position;
            }
            position += 1u + length;
        }
        if (position >= program.size())
            return std::unexpected("its program has no end token");
        if (!sample)
            return std::unexpected("it declares the reflection probe but never samples it with texldl");

        const auto sampled = program[*sample + 1] & REGISTER_MASK;
        const auto square = *sample + 1u + InstructionLength(program[*sample]);
        if (square + 4u > program.size() || (program[square] & 0xFFFFu) != MUL_OPCODE || InstructionLength(program[square]) != 3u
            || (program[square + 1] & REGISTER_MASK) != sampled || ((program[square + 1] >> 16) & 0xFu) != WRITE_XYZ
            || (program[square + 2] & REGISTER_MASK) != sampled || (program[square + 3] & REGISTER_MASK) != sampled)
            return std::unexpected("it doesn't square the reflection probe sample right after taking it");

        std::vector<std::uint32_t> patched(program.begin(), program.end());
        const std::array scale{
            (program[square] & 0xFFFFu) | (3u << 24), program[square + 1], program[square + 2] & ~SOURCE_MODIFIER_MASK, CONSTANT_WWWW | *env};
        patched.insert(patched.begin() + static_cast<std::ptrdiff_t>(square + 4u), scale.begin(), scale.end());
        return patched;
    }

    std::expected<std::string, std::string> Iw4xSkinName(const char* name)
    {
        if (!name)
            return std::unexpected("it has no name");
        const std::string text(name[0] == ',' ? name + 1 : name);
        const auto marker = text.find(SKIN_MARKER);
        if (marker == std::string::npos)
            return std::unexpected(std::format(R"("{}" doesn't name the {} shading it changes)", text, SKIN_MARKER));
        return std::format("{}skin_{}", text.substr(0, marker), text.substr(marker));
    }

    std::expected<std::unique_ptr<Zone>, std::string> CreateIw4xStockZone(const DestinationStock& stock)
    {
        const auto* baseAsset = stock.Find(IW4::ASSET_TYPE_TECHNIQUE_SET, IW4X_SKIN_BASE_TECHSET);
        if (!baseAsset || baseAsset->IsReference())
            return std::unexpected(
                std::format(R"(the destination stock has no technique set "{}" to build "{}" from)", IW4X_SKIN_BASE_TECHSET, IW4X_SKIN_TECHSET));
        const auto& base = *static_cast<const IW4::MaterialTechniqueSet*>(baseAsset->m_ptr);

        auto zone = std::make_unique<Zone>(IW4X_STOCK_ZONE, 0, GameId::IW4, GamePlatform::PC);
        auto& memory = zone->Memory();
        auto* techset = memory.Alloc<IW4::MaterialTechniqueSet>();
        *techset = base;
        techset->name = memory.Dup(IW4X_SKIN_TECHSET);
        techset->hasBeenUploaded = false;
        if (base.remappedTechniqueSet == &base)
            techset->remappedTechniqueSet = techset;

        std::unordered_map<const IW4::MaterialTechnique*, IW4::MaterialTechnique*> techniques;
        std::unordered_map<const IW4::MaterialPixelShader*, IW4::MaterialPixelShader*> shaders;
        for (auto& slot : techset->techniques)
        {
            if (!slot)
                continue;
            if (const auto done = techniques.find(slot); done != techniques.end())
            {
                slot = done->second;
                continue;
            }

            const auto* technique = slot;
            const auto size = sizeof(IW4::MaterialTechnique) + sizeof(IW4::MaterialPass) * (technique->passCount > 0 ? technique->passCount - 1u : 0u);
            auto* copy = static_cast<IW4::MaterialTechnique*>(memory.AllocRaw(size));
            std::memcpy(copy, technique, size);

            auto changed = false;
            for (auto p = 0u; p < copy->passCount; p++)
            {
                auto& pass = copy->passArray[p];
                const auto* shader = ResolveShader(pass.pixelShader, stock, IW4::ASSET_TYPE_PIXELSHADER);
                if (!shader || !shader->prog.loadDef.program)
                    return std::unexpected(std::format(R"(the pixel shader of pass {} of technique "{}" has no program)", p, technique->name));

                if (const auto done = shaders.find(shader); done != shaders.end())
                {
                    pass.pixelShader = done->second;
                    changed = true;
                    continue;
                }

                const auto& loadDef = shader->prog.loadDef;
                auto patched = ScaleProbeByEnvMapW(std::span(loadDef.program, loadDef.programSize));
                if (!patched)
                    return std::unexpected(
                        std::format(R"(the pixel shader "{}" of technique "{}" can't be changed: {})", shader->name, technique->name, patched.error()));
                if (!*patched)
                    continue;

                auto shaderName = Iw4xSkinName(shader->name);
                if (!shaderName)
                    return std::unexpected(std::format(R"(the pixel shader of technique "{}" can't be named: {})", technique->name, shaderName.error()));

                auto* program = memory.Alloc<std::uint32_t>((*patched)->size());
                std::memcpy(program, (*patched)->data(), (*patched)->size() * sizeof(std::uint32_t));
                auto* skinShader = memory.Alloc<IW4::MaterialPixelShader>();
                skinShader->name = memory.Dup(shaderName->c_str());
                skinShader->prog.loadDef.program = program;
                skinShader->prog.loadDef.programSize = static_cast<std::uint16_t>((*patched)->size());
                skinShader->prog.loadDef.loadForRenderer = loadDef.loadForRenderer;
                shaders.emplace(shader, skinShader);
                pass.pixelShader = skinShader;
                changed = true;
            }

            if (changed)
            {
                auto techniqueName = Iw4xSkinName(technique->name);
                if (!techniqueName)
                    return std::unexpected(std::format("a technique can't be named: {}", techniqueName.error()));
                copy->name = memory.Dup(techniqueName->c_str());
                techniques.emplace(technique, copy);
                slot = copy;
            }
            else
                techniques.emplace(technique, const_cast<IW4::MaterialTechnique*>(technique));
        }

        zone->m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, IW4X_SKIN_TECHSET, techset, {}, {}, {});
        return zone;
    }
} // namespace porting::iw3_iw4
