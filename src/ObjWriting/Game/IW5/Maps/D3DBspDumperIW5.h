#pragma once

#include "Dumping/AbstractAssetDumper.h"
#include "Game/IW5/IW5.h"

namespace map_d3dbsp
{
    class DumperIW5 final : public AbstractAssetDumper<IW5::AssetGfxWorld>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW5::GfxWorld>& asset) override;
    };

    class PathDataDumperIW5 final : public AbstractAssetDumper<IW5::AssetPathData>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW5::PathData>& asset) override;
    };

    class AddonMapEntsDumperIW5 final : public AbstractAssetDumper<IW5::AssetAddonMapEnts>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW5::AddonMapEnts>& asset) override;
    };
} // namespace map_d3dbsp
