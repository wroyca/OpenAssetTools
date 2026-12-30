#pragma once

#include "Dumping/AbstractAssetDumper.h"
#include "Game/IW5/IW5.h"

namespace structured_data_def
{
    class DumperIW5 final : public AbstractAssetDumper<IW5::AssetStructuredDataDef>
    {
    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW5::AssetStructuredDataDef::Type>& asset) override;
    };
} // namespace structured_data_def
