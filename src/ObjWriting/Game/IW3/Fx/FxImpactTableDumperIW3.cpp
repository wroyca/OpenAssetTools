#include "FxImpactTableDumperIW3.h"

#include "FX/FxCommon.h"
#include "FX/ImpactTableCsvWriter.h"
#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"

using namespace IW3;

namespace fx
{
    void ImpactTableDumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetImpactFx::Type>& asset)
    {
        const auto assetFile = context.OpenAssetFile(IMPACT_TABLE_FILE_NAME);
        if (!assetFile)
            return;

        WriteImpactTableCsv(
            *assetFile, asset.Asset()->table, fx_constants::IMPACT_TYPE_NAMES, surfaceTypeNames, fx_constants::FLESH_TYPE_NAMES, SURF_TYPE_FLESH);
    }
} // namespace fx
