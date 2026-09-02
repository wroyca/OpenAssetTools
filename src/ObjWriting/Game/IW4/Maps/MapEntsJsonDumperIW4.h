#pragma once

#include "Dumping/AbstractAssetDumper.h"
#include "Game/IW4/IW4.h"

namespace map_ents
{
    class JsonDumperIW4 final : public AbstractAssetDumper<IW4::AssetMapEnts>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW4::AssetMapEnts::Type>& asset) override;
    };
} // namespace map_ents
