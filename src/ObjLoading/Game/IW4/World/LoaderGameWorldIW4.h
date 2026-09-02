#pragma once

#include "Asset/IAssetCreator.h"
#include "Game/IW4/IW4.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/MemoryManager.h"
#include "Zone/Zone.h"

#include <memory>

namespace world
{
    std::unique_ptr<AssetCreator<IW4::AssetGameWorldSp>> CreateGameWorldSpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath, Zone& zone);
    std::unique_ptr<AssetCreator<IW4::AssetGameWorldMp>> CreateGameWorldMpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
} // namespace world
