#pragma once

#include "Dumping/IZoneAssetDumperState.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace techset
{
    class ShaderDumpingZoneState final : public IZoneAssetDumperState
    {
    public:
        bool ShouldDumpTechnique(const void* technique);
        bool ShouldDumpVertexShader(const void* vertexShader);
        bool ShouldDumpPixelShader(const void* pixelShader);

        struct ShaderFile
        {
            uint32_t m_version;
            std::string m_data;
        };

        ShaderFile ClaimVertexShaderName(const std::string& name, ShaderFile file, bool& plain);
        ShaderFile ClaimPixelShaderName(const std::string& name, ShaderFile file, bool& plain);

    private:
        std::unordered_set<const void*> m_dumped_techniques;
        std::unordered_set<const void*> m_dumped_vertex_shaders;
        std::unordered_set<const void*> m_dumped_pixel_shaders;
        std::unordered_map<std::string, ShaderFile> m_vertex_shader_names;
        std::unordered_map<std::string, ShaderFile> m_pixel_shader_names;
    };
} // namespace techset
