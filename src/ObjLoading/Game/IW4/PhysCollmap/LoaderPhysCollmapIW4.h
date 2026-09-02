#pragma once

#include "Asset/IAssetCreator.h"
#include "Game/IW4/IW4.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/MemoryManager.h"

#include <memory>

namespace phys_collmap
{
    std::unique_ptr<AssetCreator<IW4::AssetPhysCollMap>> CreateLoaderIW4(MemoryManager& memory, ISearchPath& searchPath);
} // namespace phys_collmap
