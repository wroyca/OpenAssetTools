#pragma once

#include "Asset/AssetCreationContext.h"
#include "Asset/AssetRegistration.h"
#include "Csv/CsvStream.h"
#include "FX/FxCommon.h"
#include "SearchPath/ISearchPath.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace fx
{
    template<size_t N> [[nodiscard]] std::optional<size_t> FindImpactTableName(const char* (&names)[N], const std::string& name)
    {
        for (auto i = 0uz; i < N; i++)
        {
            if (name == names[i])
                return i;
        }

        return std::nullopt;
    }

    [[nodiscard]] inline std::vector<std::string> FindImpactTableFiles(ISearchPath& searchPath)
    {
        std::vector<std::string> fileNames;
        searchPath.Find(SearchPathSearchOptions().FilterPrefix("fx/").FilterExtensions(".csv"),
                        [&fileNames](const std::string& path)
                        {
                            auto fileName = path;
                            std::ranges::replace(fileName, '\\', '/');
                            fileNames.emplace_back(std::move(fileName));
                        });

        std::ranges::sort(fileNames);
        fileNames.erase(std::ranges::unique(fileNames).begin(), fileNames.end());

        return fileNames;
    }

    template<typename AssetFxType, typename AssetImpactFxType, typename Entry, size_t ImpactTypeCount, size_t SurfaceTypeCount, size_t FleshTypeCount>
    [[nodiscard]] bool LoadImpactTableCsv(ISearchPath& searchPath,
                                          const std::vector<std::string>& fileNames,
                                          Entry* entries,
                                          const char* (&impactTypeNames)[ImpactTypeCount],
                                          const char* (&surfaceTypeNames)[SurfaceTypeCount],
                                          const char* (&fleshTypeNames)[FleshTypeCount],
                                          const size_t fleshSurfaceType,
                                          AssetCreationContext& context,
                                          AssetRegistration<AssetImpactFxType>& registration)
    {
        bool fleshListed[ImpactTypeCount][FleshTypeCount]{};

        for (const auto& fileName : fileNames)
        {
            const auto file = searchPath.Open(fileName);
            if (!file.IsOpen())
                continue;

            const CsvInputStream csv(*file.m_stream);
            std::vector<std::string> row;
            auto line = 0u;
            while (csv.NextRow(row))
            {
                line++;
                if (row.empty() || row[0].empty() || row[0][0] == '#')
                    continue;

                if (row.size() < 2)
                {
                    con::error("{} line {}: expected an impact type and a surface type", fileName, line);
                    return false;
                }

                const auto impactType = FindImpactTableName(impactTypeNames, row[0]);
                if (!impactType)
                {
                    con::error("{} line {}: unknown impact type \"{}\"", fileName, line, row[0]);
                    return false;
                }

                typename AssetFxType::Type* effect = nullptr;
                if (row.size() > 2 && !row[2].empty())
                {
                    auto* effectInfo = context.LoadDependency<AssetFxType>(row[2]);
                    if (!effectInfo)
                    {
                        con::error("{} line {}: failed to load effect \"{}\"", fileName, line, row[2]);
                        return false;
                    }

                    registration.AddDependency(effectInfo);
                    effect = effectInfo->Asset();
                }

                auto& entry = entries[*impactType];
                if (const auto surfaceType = FindImpactTableName(surfaceTypeNames, row[1]))
                    entry.nonflesh[*surfaceType] = effect;
                else if (const auto fleshType = FindImpactTableName(fleshTypeNames, row[1]))
                {
                    entry.flesh[*fleshType] = effect;
                    fleshListed[*impactType][*fleshType] = effect != nullptr;
                }
                else
                {
                    con::error("{} line {}: unknown surface type \"{}\"", fileName, line, row[1]);
                    return false;
                }
            }
        }

        for (auto impactType = 0uz; impactType < ImpactTypeCount; impactType++)
        {
            for (auto fleshType = 0uz; fleshType < FleshTypeCount; fleshType++)
            {
                if (!fleshListed[impactType][fleshType])
                    entries[impactType].flesh[fleshType] = entries[impactType].nonflesh[fleshSurfaceType];
            }
        }

        return true;
    }
} // namespace fx
