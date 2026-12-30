#pragma once

#include "Asset/IAssetCreator.h"
#include "Game/IW5/IW5.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/MemoryManager.h"
#include "Zone/Zone.h"

#include <memory>

namespace map_d3dbsp
{
    std::unique_ptr<AssetCreator<IW5::AssetClipMap>> CreateClipMapLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetComWorld>> CreateComWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetFxWorld>> CreateFxWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetGlassWorld>> CreateGlassWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetPathData>> CreatePathDataLoaderIW5(MemoryManager& memory, ISearchPath& searchPath, Zone& zone);
    std::unique_ptr<AssetCreator<IW5::AssetVehicleTrack>> CreateVehicleTrackLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetGfxWorld>> CreateGfxWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetMapEnts>> CreateMapEntsLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
    std::unique_ptr<AssetCreator<IW5::AssetAddonMapEnts>> CreateAddonMapEntsLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
} // namespace map_d3dbsp
