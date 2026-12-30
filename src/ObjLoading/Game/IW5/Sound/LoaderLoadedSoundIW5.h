#pragma once

#include "Asset/IAssetCreator.h"
#include "Game/IW5/IW5.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/MemoryManager.h"

#include <memory>

namespace sound
{
    std::unique_ptr<AssetCreator<IW5::AssetLoadedSound>> CreateLoadedSoundLoaderIW5(MemoryManager& memory, ISearchPath& searchPath);
} // namespace sound
