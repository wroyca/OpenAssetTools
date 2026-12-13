#include "ImpactTableDumperIW4.h"

#include "FX/FxCommon.h"
#include "FX/ImpactTableCsvWriter.h"
#include "Game/IW4/FX/FxConstantsIW4.h"
#include "Game/IW4/MaterialConstantsIW4.h"

using namespace IW4;

namespace fx
{
    void ImpactTableDumperIW4::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetImpactFx::Type>& asset)
    {
        const auto assetFile = context.OpenAssetFile(IMPACT_TABLE_FILE_NAME);
        if (!assetFile)
            return;

        WriteImpactTableCsv(
            *assetFile, asset.Asset()->table, fx_constants::IMPACT_TYPE_NAMES, surfaceTypeNames, fx_constants::FLESH_TYPE_NAMES, SURF_TYPE_FLESH);
    }
} // namespace fx
