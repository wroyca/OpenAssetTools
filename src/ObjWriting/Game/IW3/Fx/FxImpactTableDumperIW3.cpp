#include "FxImpactTableDumperIW3.h"

#include "Csv/CsvStream.h"
#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Utils/Logging/Log.h"

#include <format>

using namespace IW3;

namespace
{
    std::string AssetName(const char* name)
    {
        if (!name)
            return "";

        return name[0] == ',' ? name + 1 : name;
    }

    void WriteRow(CsvOutputStream& csv, const char* impactType, const char* surfaceType, const FxEffectDef* effect)
    {
        csv.WriteColumn(impactType);
        csv.WriteColumn(surfaceType);
        csv.WriteColumn(effect ? AssetName(effect->name) : "");
        csv.NextRow();
    }
} // namespace

namespace fx
{
    void ImpactTableDumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetImpactFx::Type>& asset)
    {
        const auto& table = *asset.Asset();
        auto name = AssetName(asset.m_name.c_str());
        if (name.empty())
            name = context.m_zone.m_name;

        const auto assetFile = context.OpenAssetFile(std::format("impactfx/{}.csv", name));
        if (!assetFile)
            return;

        CsvOutputStream csv(*assetFile);
        for (auto impactType = 0uz; impactType < fx_constants::IMPACT_TYPE_COUNT; impactType++)
        {
            const auto& entry = table.table[impactType];
            const auto* impactName = fx_constants::IMPACT_TYPE_NAMES[impactType];

            for (auto surfaceType = 0uz; surfaceType < SURF_TYPE_NUM; surfaceType++)
                WriteRow(csv, impactName, surfaceTypeNames[surfaceType], entry.nonflesh[surfaceType]);

            for (auto fleshType = 0uz; fleshType < FX_FLESHTYPE_COUNT; fleshType++)
            {
                const auto* effect = entry.flesh[fleshType];
                if (effect == entry.nonflesh[SURF_TYPE_FLESH])
                    continue;

                if (!effect)
                    con::warn("Impact table \"{}\" has no {} effect for {}, which will inherit the flesh effect",
                              name,
                              fx_constants::FLESH_TYPE_NAMES[fleshType],
                              impactName);

                WriteRow(csv, impactName, fx_constants::FLESH_TYPE_NAMES[fleshType], effect);
            }
        }
    }
} // namespace fx
