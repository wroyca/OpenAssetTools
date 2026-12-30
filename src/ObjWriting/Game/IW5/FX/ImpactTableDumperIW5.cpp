#include "ImpactTableDumperIW5.h"

#include "FX/FxCommon.h"
#include "FX/ImpactTableCsvWriter.h"
#include "Game/IW5/FX/FxConstantsIW5.h"

using namespace IW5;

namespace fx
{
    void ImpactTableDumperIW5::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetImpactFx::Type>& asset)
    {
        const auto assetFile = context.OpenAssetFile(IMPACT_TABLE_FILE_NAME);
        if (!assetFile)
            return;

        WriteImpactTableCsv(*assetFile,
                            asset.Asset()->table,
                            fx_constants::IMPACT_TYPE_NAMES,
                            fx_constants::SURFACE_TYPE_NAMES,
                            fx_constants::FLESH_TYPE_NAMES,
                            SURF_TYPE_FLESH);
    }
} // namespace fx
