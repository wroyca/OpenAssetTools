#pragma once

#include "Asset/IAssetCreator.h"
#include "Game/IW4/IW4.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/MemoryManager.h"

#include <memory>

namespace world
{
    std::unique_ptr<AssetCreator<IW4::AssetClipMapSp>> CreateClipMapSpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetClipMapMp>> CreateClipMapMpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
} // namespace world
