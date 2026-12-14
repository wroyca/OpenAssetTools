#pragma once

#include "Dumping/AbstractAssetDumper.h"
#include "Game/IW4/IW4.h"

namespace map_d3dbsp
{
    class DumperIW4 final : public AbstractAssetDumper<IW4::AssetGfxWorld>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW4::GfxWorld>& asset) override;
    };

    class AddonMapEntsDumperIW4 final : public AbstractAssetDumper<IW4::AssetAddonMapEnts>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW4::AddonMapEnts>& asset) override;
    };
} // namespace map_d3dbsp
