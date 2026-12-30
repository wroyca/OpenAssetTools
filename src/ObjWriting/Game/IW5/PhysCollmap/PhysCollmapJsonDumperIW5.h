#pragma once

#include "Dumping/AbstractAssetDumper.h"
#include "Game/IW5/IW5.h"

namespace phys_collmap
{
    class JsonDumperIW5 final : public AbstractAssetDumper<IW5::AssetPhysCollMap>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW5::AssetPhysCollMap::Type>& asset) override;
    };
} // namespace phys_collmap
