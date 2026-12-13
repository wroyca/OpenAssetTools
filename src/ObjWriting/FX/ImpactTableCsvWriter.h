#pragma once

#include "Csv/CsvStream.h"
#include "Dumping/ReferencedAssetName.h"

#include <cstddef>
#include <ostream>

namespace fx
{
    template<typename Entry, size_t ImpactTypeCount, size_t SurfaceTypeCount, size_t FleshTypeCount>
    void WriteImpactTableCsv(std::ostream& stream,
                             const Entry* entries,
                             const char* (&impactTypeNames)[ImpactTypeCount],
                             const char* (&surfaceTypeNames)[SurfaceTypeCount],
                             const char* (&fleshTypeNames)[FleshTypeCount],
                             const size_t fleshSurfaceType)
    {
        CsvOutputStream csv(stream);
        const auto writeRow = [&csv](const char* impactType, const char* surfaceType, const auto* effect)
        {
            csv.WriteColumn(impactType);
            csv.WriteColumn(surfaceType);
            csv.WriteColumn(effect ? dumping::ReferencedAssetName(effect->name) : "");
            csv.NextRow();
        };

        for (auto impactType = 0uz; impactType < ImpactTypeCount; impactType++)
        {
            const auto& entry = entries[impactType];

            for (auto surfaceType = 0uz; surfaceType < SurfaceTypeCount; surfaceType++)
                writeRow(impactTypeNames[impactType], surfaceTypeNames[surfaceType], entry.nonflesh[surfaceType]);

            for (auto fleshType = 0uz; fleshType < FleshTypeCount; fleshType++)
            {
                if (entry.flesh[fleshType] != entry.nonflesh[fleshSurfaceType])
                    writeRow(impactTypeNames[impactType], fleshTypeNames[fleshType], entry.flesh[fleshType]);
            }
        }
    }
} // namespace fx
