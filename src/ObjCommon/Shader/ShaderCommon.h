#pragma once

#include <string>

namespace shader
{
    std::string GetFileNameForPixelShaderAssetName(const std::string& assetName);
    std::string GetFileNameForVertexShaderAssetName(const std::string& assetName);

    std::string GetFileNameForPixelShaderAssetName(const std::string& assetName, unsigned versionMajor, unsigned versionMinor);
    std::string GetFileNameForVertexShaderAssetName(const std::string& assetName, unsigned versionMajor, unsigned versionMinor);

    std::string GetVersionedShaderAssetName(const std::string& assetName, unsigned versionMajor, unsigned versionMinor);
    bool SplitVersionedShaderAssetName(const std::string& versionedName, std::string& assetName, unsigned& versionMajor, unsigned& versionMinor);
} // namespace shader
