#pragma once

#include "Game/IW3/IW3.h"
#include "Zone/Zone.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace string_table
{
    struct LocalizedValuesIW3
    {
        std::unordered_map<const IW3::StringTable*, std::vector<const char*>> m_keys;

        std::unordered_set<const XAssetInfoGeneric*> m_entries;
    };

    inline LocalizedValuesIW3 FindLocalizedValuesIW3(const Zone& zone)
    {
        LocalizedValuesIW3 result;

        std::vector<const XAssetInfo<IW3::LocalizeEntry>*> preceding;
        for (const auto* asset : zone.m_asset_list)
        {
            if (asset->m_type == IW3::ASSET_TYPE_LOCALIZE_ENTRY)
            {
                preceding.emplace_back(static_cast<const XAssetInfo<IW3::LocalizeEntry>*>(asset));
                continue;
            }

            if (asset->m_type == IW3::ASSET_TYPE_STRINGTABLE && !preceding.empty())
            {
                const auto* table = static_cast<const XAssetInfo<IW3::StringTable>*>(asset)->Asset();
                const auto cellCount = static_cast<size_t>(table->rowCount) * static_cast<size_t>(table->columnCount);

                std::unordered_set<std::string> values;
                for (auto cellIndex = 0uz; cellIndex < cellCount; cellIndex++)
                {
                    if (cellIndex % static_cast<size_t>(table->columnCount) != 0uz && table->values[cellIndex])
                        values.emplace(table->values[cellIndex]);
                }

                auto first = preceding.size();
                while (first > 0uz && preceding[first - 1uz]->Asset()->value && values.contains(preceding[first - 1uz]->Asset()->value))
                    first--;

                if (first < preceding.size())
                {
                    std::unordered_map<std::string, const char*> keyOfValue;
                    for (auto index = first; index < preceding.size(); index++)
                    {
                        keyOfValue.emplace(preceding[index]->Asset()->value, preceding[index]->m_name.c_str());
                        result.m_entries.emplace(preceding[index]);
                    }

                    std::vector<const char*> keys(cellCount, nullptr);
                    for (auto cellIndex = 0uz; cellIndex < cellCount; cellIndex++)
                    {
                        if (cellIndex % static_cast<size_t>(table->columnCount) == 0uz || !table->values[cellIndex])
                            continue;

                        if (const auto key = keyOfValue.find(table->values[cellIndex]); key != keyOfValue.end())
                            keys[cellIndex] = key->second;
                    }

                    result.m_keys.emplace(table, std::move(keys));
                }
            }

            preceding.clear();
        }

        return result;
    }
} // namespace string_table
