#include "ShaderDumpingZoneState.h"

#include <utility>

namespace techset
{
    bool ShaderDumpingZoneState::ShouldDumpTechnique(const void* technique)
    {
        if (m_dumped_techniques.contains(technique))
            return false;

        m_dumped_techniques.emplace(technique);
        return true;
    }

    bool ShaderDumpingZoneState::ShouldDumpVertexShader(const void* vertexShader)
    {
        if (m_dumped_vertex_shaders.contains(vertexShader))
            return false;

        m_dumped_vertex_shaders.emplace(vertexShader);
        return true;
    }

    bool ShaderDumpingZoneState::ShouldDumpPixelShader(const void* pixelShader)
    {
        if (m_dumped_pixel_shaders.contains(pixelShader))
            return false;

        m_dumped_pixel_shaders.emplace(pixelShader);
        return true;
    }

    namespace
    {
        ShaderDumpingZoneState::ShaderFile ClaimShaderName(std::unordered_map<std::string, ShaderDumpingZoneState::ShaderFile>& names,
                                                           const std::string& name,
                                                           ShaderDumpingZoneState::ShaderFile file,
                                                           bool& plain)
        {
            const auto [it, inserted] = names.try_emplace(name, file);
            if (inserted || it->second.m_version == file.m_version)
            {
                plain = true;
                return {};
            }

            if (file.m_version < it->second.m_version)
            {
                plain = false;
                return file;
            }

            plain = true;
            return std::exchange(it->second, std::move(file));
        }
    } // namespace

    ShaderDumpingZoneState::ShaderFile ShaderDumpingZoneState::ClaimVertexShaderName(const std::string& name, ShaderFile file, bool& plain)
    {
        return ClaimShaderName(m_vertex_shader_names, name, std::move(file), plain);
    }

    ShaderDumpingZoneState::ShaderFile ShaderDumpingZoneState::ClaimPixelShaderName(const std::string& name, ShaderFile file, bool& plain)
    {
        return ClaimShaderName(m_pixel_shader_names, name, std::move(file), plain);
    }
} // namespace techset
