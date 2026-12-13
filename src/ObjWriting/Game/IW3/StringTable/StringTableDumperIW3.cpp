#include "StringTableDumperIW3.h"

#include "Csv/CsvStream.h"
#include "StringTableLocalizeIW3.h"

#include <format>

using namespace IW3;

namespace string_table
{
    void DumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<StringTable>& asset)
    {
        const auto* stringTable = asset.Asset();
        const auto assetFile = context.OpenAssetFile(asset.m_name);

        if (!assetFile)
            return;

        CsvOutputStream csv(*assetFile);

        const auto localizedValues = FindLocalizedValuesIW3(context.m_zone);
        const auto keys = localizedValues.m_keys.find(stringTable);

        for (auto row = 0; row < stringTable->rowCount; row++)
        {
            for (auto column = 0; column < stringTable->columnCount; column++)
            {
                const auto cellIndex = static_cast<size_t>(column + row * stringTable->columnCount);
                const auto* value = stringTable->values[cellIndex];
                if (column > 0 && keys != localizedValues.m_keys.end() && keys->second[cellIndex])
                    csv.WriteColumn(std::format("@{}", keys->second[cellIndex]));
                else if (column > 0 && value && (value[0] == '@' || value[0] == '\\'))
                    csv.WriteColumn(std::format("\\{}", value));
                else
                    csv.WriteColumn(value);
            }

            csv.NextRow();
        }
    }
} // namespace string_table
