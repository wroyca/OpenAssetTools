#pragma once

#include "Asset/AssetRegistration.h"
#include "FxEffectTransfer.h"
#include "Game/IW3/Fx/FxConstantsIW3.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Game/IW4/FX/FxConstantsIW4.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/MaterialConstantsIW4.h"
#include "Porting/AssetLookup.h"
#include "Porting/ConversionContext.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    inline constexpr std::array<int, 12> IW3_TO_IW4_IMPACT_ROWS{0, 1, 2, 3, 5, 6, 8, 9, 10, 12, 13, 14};
    inline constexpr std::size_t SHARED_SURFACE_TYPES = 29u;
    inline constexpr std::size_t FLESH_TYPES = 4u;

    struct ImpactIw3ToIw4
    {
        using SourceImpact_t = IW3::AssetImpactFx;
        using DestinationImpact_t = IW4::AssetImpactFx;
        using SourceFx_t = IW3::AssetFx;
        using DestinationFx_t = IW4::AssetFx;
        using SourceTable_t = IW3::FxImpactTable;
        using DestinationTable_t = IW4::FxImpactTable;
        using DestinationEntry_t = IW4::FxImpactEntry;
        using FxDirection_t = FxIw3ToIw4;
        static constexpr std::size_t SOURCE_ROWS = 12u;
        static constexpr std::size_t DESTINATION_ROWS = 15u;

        static constexpr std::optional<int> DestinationRow(const std::size_t sourceRow)
        {
            return IW3_TO_IW4_IMPACT_ROWS[sourceRow];
        }

        static constexpr std::optional<int> SourceRow(const std::size_t destinationRow)
        {
            for (auto i = 0uz; i < IW3_TO_IW4_IMPACT_ROWS.size(); i++)
            {
                if (IW3_TO_IW4_IMPACT_ROWS[i] == static_cast<int>(destinationRow))
                    return static_cast<int>(i);
            }
            return std::nullopt;
        }

        static const char* SourceRowName(const std::size_t row)
        {
            return IW3::fx_constants::IMPACT_TYPE_NAMES[row];
        }

        static const char* DestinationRowName(const std::size_t row)
        {
            return IW4::fx_constants::IMPACT_TYPE_NAMES[row];
        }

        static const char* SurfaceName(const std::size_t surface)
        {
            return IW3::surfaceTypeNames[surface];
        }
    };

    struct ImpactIw4ToIw3
    {
        using SourceImpact_t = IW4::AssetImpactFx;
        using DestinationImpact_t = IW3::AssetImpactFx;
        using SourceFx_t = IW4::AssetFx;
        using DestinationFx_t = IW3::AssetFx;
        using SourceTable_t = IW4::FxImpactTable;
        using DestinationTable_t = IW3::FxImpactTable;
        using DestinationEntry_t = IW3::FxImpactEntry;
        using FxDirection_t = FxIw4ToIw3;
        static constexpr std::size_t SOURCE_ROWS = 15u;
        static constexpr std::size_t DESTINATION_ROWS = 12u;

        static constexpr std::optional<int> DestinationRow(const std::size_t sourceRow)
        {
            return ImpactIw3ToIw4::SourceRow(sourceRow);
        }

        static constexpr std::optional<int> SourceRow(const std::size_t destinationRow)
        {
            return IW3_TO_IW4_IMPACT_ROWS[destinationRow];
        }

        static const char* SourceRowName(const std::size_t row)
        {
            return IW4::fx_constants::IMPACT_TYPE_NAMES[row];
        }

        static const char* DestinationRowName(const std::size_t row)
        {
            return IW3::fx_constants::IMPACT_TYPE_NAMES[row];
        }

        static const char* SurfaceName(const std::size_t surface)
        {
            return IW4::surfaceTypeNames[surface];
        }
    };

    inline constexpr std::size_t IMPACT_COLUMNS = SHARED_SURFACE_TYPES + FLESH_TYPES;

    template<typename Entry_t> inline constexpr std::size_t ENTRY_COLUMNS = std::extent_v<decltype(std::remove_cv_t<Entry_t>::nonflesh)> + FLESH_TYPES;

    template<typename Entry_t> auto& ImpactCell(Entry_t& entry, const std::size_t column)
    {
        if (column < SHARED_SURFACE_TYPES)
            return entry.nonflesh[column];
        if (column < IMPACT_COLUMNS)
            return entry.flesh[column - SHARED_SURFACE_TYPES];
        return entry.nonflesh[column - FLESH_TYPES];
    }

    inline std::string ImpactColumnName(const std::size_t column)
    {
        if (column < SHARED_SURFACE_TYPES)
            return std::format("surface {}", IW3::surfaceTypeNames[column]);
        if (column < IMPACT_COLUMNS)
            return std::format("flesh type {}", IW3::fx_constants::FLESH_TYPE_NAMES[column - SHARED_SURFACE_TYPES]);
        return std::format("surface {}", IW4::surfaceTypeNames[column - FLESH_TYPES]);
    }

    template<typename Direction_t> class ImpactTableTransfer
    {
        using SourceTable_t = typename Direction_t::SourceTable_t;
        using DestinationTable_t = typename Direction_t::DestinationTable_t;
        using DestinationEntry_t = typename Direction_t::DestinationEntry_t;
        using DestinationEffect_t = typename Direction_t::DestinationFx_t::Type;

    public:
        ImpactTableTransfer(ConversionContext& conversion, AssetRegistration<typename Direction_t::DestinationImpact_t>& registration)
            : m_conversion(conversion),
              m_registration(registration)
        {
        }

        static std::vector<std::pair<asset_type_t, std::string>> EffectDependencies(const XAssetInfoGeneric& source)
        {
            std::vector<std::pair<asset_type_t, std::string>> dependencies;
            const auto& table = *static_cast<const SourceTable_t*>(source.m_ptr);
            if (!table.table)
                return dependencies;
            for (auto row = 0uz; row < Direction_t::SOURCE_ROWS; row++)
            {
                if (!Direction_t::DestinationRow(row))
                    continue;
                for (auto column = 0uz; column < IMPACT_COLUMNS; column++)
                {
                    const auto* effect = ImpactCell(table.table[row], column);
                    if (!effect || !effect->name)
                        continue;
                    auto name = StripReferencePrefix(effect->name);
                    const auto entry = std::make_pair(Direction_t::SourceFx_t::EnumEntry, std::move(name));
                    if (std::ranges::find(dependencies, entry) == dependencies.end())
                        dependencies.emplace_back(entry);
                }
            }
            return dependencies;
        }

        std::expected<DestinationTable_t*, std::string> Convert(const SourceTable_t& source)
        {
            if (!source.table)
                return std::unexpected("it has no impact entries");

            auto& memory = m_conversion.GetMemory();
            auto* destination = memory.template Alloc<DestinationTable_t>();
            destination->name = memory.Dup(m_conversion.GetDestinationName().c_str());
            destination->table = memory.template Alloc<DestinationEntry_t>(Direction_t::DESTINATION_ROWS);

            for (auto row = 0uz; row < Direction_t::SOURCE_ROWS; row++)
            {
                const auto destinationRow = Direction_t::DestinationRow(row);
                if (!destinationRow)
                    continue;
                for (auto column = 0uz; column < IMPACT_COLUMNS; column++)
                {
                    const auto* effect = ImpactCell(source.table[row], column);
                    if (!effect)
                        continue;
                    auto ported = PortEffect(effect);
                    if (!ported)
                        return std::unexpected(
                            std::format("its {} entry for {}: {}", Direction_t::SourceRowName(row), ImpactColumnName(column), ported.error()));
                    ImpactCell(destination->table[*destinationRow], column) = *ported;
                }
            }

            return destination;
        }

    private:
        std::expected<DestinationEffect_t*, std::string> PortEffect(const typename Direction_t::SourceFx_t::Type* effect)
        {
            if (const auto known = m_ported.find(effect); known != m_ported.end())
                return known->second;

            auto ported = m_conversion.template PortDependency<typename Direction_t::SourceFx_t, typename Direction_t::DestinationFx_t>(effect, m_registration);
            if (!ported)
                return std::unexpected(std::move(ported).error());

            m_ported.emplace(effect, *ported);
            return *ported;
        }

        ConversionContext& m_conversion;
        AssetRegistration<typename Direction_t::DestinationImpact_t>& m_registration;
        std::map<const void*, DestinationEffect_t*> m_ported;
    };

    enum class ImpactCellVerdict
    {
        SAME,
        DIFFERENT,
        INCONCLUSIVE,
    };

    struct ImpactCellComparison
    {
        std::size_t m_row;
        std::size_t m_column;
        ImpactCellVerdict m_verdict;
        std::string m_reason;
    };

    template<typename Direction_t>
    std::vector<ImpactCellComparison> CompareImpactCells(const typename Direction_t::DestinationTable_t& converted,
                                                         const AssetLookup& convertedLookup,
                                                         const typename Direction_t::DestinationTable_t& stock,
                                                         const AssetLookup& stockLookup)
    {
        using Effect_t = typename Direction_t::DestinationFx_t::Type;
        std::vector<ImpactCellComparison> cells;
        for (auto row = 0uz; row < Direction_t::DESTINATION_ROWS; row++)
        {
            for (auto column = 0uz; column < ENTRY_COLUMNS<typename Direction_t::DestinationEntry_t>; column++)
            {
                const Effect_t* first = converted.table ? ImpactCell(converted.table[row], column) : nullptr;
                const Effect_t* second = stock.table ? ImpactCell(stock.table[row], column) : nullptr;
                ImpactCellComparison cell{.m_row = row, .m_column = column, .m_verdict = ImpactCellVerdict::SAME, .m_reason = {}};
                if (!first || !second || !first->name || !second->name)
                {
                    if (first != second)
                    {
                        cell.m_verdict = ImpactCellVerdict::DIFFERENT;
                        cell.m_reason = first ? "the stock table has no effect there" : "the converted table has no effect there";
                    }
                    cells.emplace_back(std::move(cell));
                    continue;
                }

                const auto firstName = StripReferencePrefix(first->name);
                const auto secondName = StripReferencePrefix(second->name);
                const auto* firstInfo = convertedLookup(Direction_t::DestinationFx_t::EnumEntry, firstName);
                const auto* secondInfo = stockLookup(Direction_t::DestinationFx_t::EnumEntry, secondName);
                if (!firstInfo || !secondInfo)
                {
                    cell.m_verdict = ImpactCellVerdict::INCONCLUSIVE;
                    cell.m_reason = std::format(R"(effect "{}" can't be resolved)", !firstInfo ? firstName : secondName);
                }
                else if (firstInfo->IsReference())
                {
                    if (XAssetInfoGeneric::NormalizeAssetName(firstName) != XAssetInfoGeneric::NormalizeAssetName(secondName))
                    {
                        cell.m_verdict = ImpactCellVerdict::DIFFERENT;
                        cell.m_reason = std::format(R"(its stock effect "{}" is not the stock table's "{}")", firstName, secondName);
                    }
                }
                else if (auto error = CompareFxWithStock<typename Direction_t::FxDirection_t>(*firstInfo, convertedLookup, *secondInfo, stockLookup))
                {
                    cell.m_verdict = error->contains("is not established") || error->contains("is not verified") || error->contains("is only a reference")
                                         ? ImpactCellVerdict::INCONCLUSIVE
                                         : ImpactCellVerdict::DIFFERENT;
                    cell.m_reason = std::format(R"(effect "{}" against the stock table's "{}": {})", firstName, secondName, *error);
                }
                cells.emplace_back(std::move(cell));
            }
        }
        return cells;
    }

    template<typename Direction_t>
    std::optional<std::string> CompareImpactWithStock(const XAssetInfoGeneric& converted,
                                                      const AssetLookup& convertedLookup,
                                                      const XAssetInfoGeneric& stock,
                                                      const AssetLookup& stockLookup)
    {
        using Table_t = typename Direction_t::DestinationTable_t;
        if (stock.IsReference() || !stock.m_ptr || !converted.m_ptr)
            return "the stock table is only a reference";

        const auto cells = CompareImpactCells<Direction_t>(
            *static_cast<const Table_t*>(converted.m_ptr), convertedLookup, *static_cast<const Table_t*>(stock.m_ptr), stockLookup);
        for (const auto verdict : {ImpactCellVerdict::DIFFERENT, ImpactCellVerdict::INCONCLUSIVE})
        {
            const auto cell = std::ranges::find_if(cells,
                                                   [verdict](const ImpactCellComparison& candidate)
                                                   {
                                                       return candidate.m_verdict == verdict;
                                                   });
            if (cell != cells.end())
                return std::format("its {} entry for {} {}: {}",
                                   Direction_t::DestinationRowName(cell->m_row),
                                   ImpactColumnName(cell->m_column),
                                   verdict == ImpactCellVerdict::DIFFERENT ? "differs" : "can't be compared",
                                   cell->m_reason);
        }
        return std::nullopt;
    }
} // namespace porting::iw3_iw4
