#pragma once

#include "Asset/IAssetCreator.h"
#include "Game/IW4/IW4.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/MemoryManager.h"
#include "Zone/Zone.h"

#include <memory>

namespace map_d3dbsp
{
    std::unique_ptr<AssetCreator<IW4::AssetClipMapSp>> CreateClipMapSpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetClipMapMp>> CreateClipMapMpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetComWorld>> CreateComWorldLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetFxWorld>> CreateFxWorldLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetGameWorldSp>> CreateGameWorldSpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath, Zone& zone);
    std::unique_ptr<AssetCreator<IW4::AssetGameWorldMp>> CreateGameWorldMpLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetGfxWorld>> CreateGfxWorldLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetMapEnts>> CreateMapEntsLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW4::AssetAddonMapEnts>> CreateAddonMapEntsLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
} // namespace map_d3dbsp
