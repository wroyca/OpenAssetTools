#include "ShaderCommon.h"

#include <cstdio>
#include <format>

namespace shader
{
    std::string GetFileNameForPixelShaderAssetName(const std::string& assetName)
    {
        return std::format("shader_bin/ps_{}.cso", assetName);
    }

    std::string GetFileNameForVertexShaderAssetName(const std::string& assetName)
    {
        return std::format("shader_bin/vs_{}.cso", assetName);
    }

    std::string GetFileNameForPixelShaderAssetName(const std::string& assetName, const unsigned versionMajor, const unsigned versionMinor)
    {
        return std::format("shader_bin/ps_{}_{}/{}.cso", versionMajor, versionMinor, assetName);
    }

    std::string GetFileNameForVertexShaderAssetName(const std::string& assetName, const unsigned versionMajor, const unsigned versionMinor)
    {
        return std::format("shader_bin/vs_{}_{}/{}.cso", versionMajor, versionMinor, assetName);
    }

    std::string GetVersionedShaderAssetName(const std::string& assetName, const unsigned versionMajor, const unsigned versionMinor)
    {
        return std::format("{}@{}.{}", assetName, versionMajor, versionMinor);
    }

    bool SplitVersionedShaderAssetName(const std::string& versionedName, std::string& assetName, unsigned& versionMajor, unsigned& versionMinor)
    {
        const auto separator = versionedName.rfind('@');
        if (separator == std::string::npos)
            return false;

        if (std::sscanf(versionedName.c_str() + separator + 1, "%u.%u", &versionMajor, &versionMinor) != 2)
            return false;

        assetName = versionedName.substr(0, separator);
        return true;
    }
} // namespace shader
