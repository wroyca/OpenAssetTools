#include "LightingTransfer.h"

#include "ImageTransfer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <initializer_list>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr auto D3DFMT_A8R8G8B8 = 21;
        constexpr unsigned char IW3_FLAG_NOMIPMAPS = 1u << 1u;
        constexpr unsigned char IW3_FLAG_CUBEMAP = 1u << 2u;
        constexpr auto ROW_HEADER_SIZE = 12u;
        constexpr auto EMPTY_ROW = 0xFFFFu;

        unsigned ReadU16(const std::span<const std::uint8_t> data, const std::size_t offset)
        {
            return data[offset] | (static_cast<unsigned>(data[offset + 1]) << 8u);
        }

        unsigned ReadU32(const std::span<const std::uint8_t> data, const std::size_t offset)
        {
            return ReadU16(data, offset) | (ReadU16(data, offset + 2) << 16u);
        }
    } // namespace

    std::uint8_t ProbeChannel(const ProbeRole role, const std::uint8_t channel, const std::uint8_t alpha)
    {
        const auto product = static_cast<unsigned>(channel) * alpha * (role == ProbeRole::WATER ? 4u : 1u);
        return static_cast<std::uint8_t>(std::min(255u, (product + 127u) / 255u));
    }

    double Iw3ProbeValue(const ProbeRole role, const double channel, const double alpha)
    {
        const auto value = channel / 255.0 * (alpha / 255.0);
        return role == ProbeRole::WATER ? std::min(1.0, value * 4.0) : value;
    }

    double Iw4ProbeValue(const double channel)
    {
        return channel / 255.0;
    }

    std::optional<std::string> CheckReflectionProbe(const IW3::GfxImage& image)
    {
        if (static_cast<int>(image.mapType) != MAP_TYPE_CUBE)
            return std::format("its map type {} is not a cube", static_cast<int>(image.mapType));
        if (!image.texture.loadDef)
            return "it has no load definition";

        const auto& loadDef = *image.texture.loadDef;
        if (loadDef.format != D3DFMT_A8R8G8B8)
            return std::format("its format {} is not A8R8G8B8, the only probe format whose decoding is established", loadDef.format);
        const auto flags = static_cast<unsigned char>(loadDef.flags);
        if ((flags & ~(IW3_FLAG_NOMIPMAPS | IW3_FLAG_CUBEMAP)) != 0 || !(flags & IW3_FLAG_CUBEMAP))
            return std::format("its load definition flags {:#x} do not describe a cube", flags);

        const auto hasMipMaps = !(flags & IW3_FLAG_NOMIPMAPS);
        if (loadDef.levelCount != (hasMipMaps ? 0 : 1))
            return std::format("its load definition levelCount {} does not match its mip flag", static_cast<int>(loadDef.levelCount));
        if (image.width != image.height || image.depth != 1 || loadDef.dimensions[0] != image.width || loadDef.dimensions[1] != image.height
            || loadDef.dimensions[2] != image.depth)
            return std::format("its dimensions {}x{}x{} do not describe square cube faces", image.width, image.height, image.depth);

        if (auto error = CheckMipChain(image.width, image.height, image.depth, hasMipMaps))
            return error;

        const auto expected = EmbeddedDataSize(loadDef.format, MAP_TYPE_CUBE, image.width, image.height, image.depth, hasMipMaps);
        if (!expected)
            return expected.error();
        if (loadDef.resourceSize == 0)
        {
            if (static_cast<int>(image.category) == CATEGORY_WATER)
                return "its pixels are made by the engine";
            return std::nullopt;
        }
        if (*expected != loadDef.resourceSize)
            return std::format("its {} bytes of pixel data differ from the {} bytes its description needs", loadDef.resourceSize, *expected);

        return std::nullopt;
    }

    std::vector<std::uint8_t> IwiCubeToFaceMajor(const std::span<const std::uint8_t> payload, const unsigned size, const bool hasMipMaps)
    {
        std::vector<unsigned> levels;
        for (auto level = size;; level = std::max(1u, level / 2u))
        {
            levels.emplace_back(level);
            if (!hasMipMaps || level == 1u)
                break;
        }

        std::vector<std::size_t> faceOffsets(levels.size());
        auto faceSize = 0uz;
        for (auto i = 0uz; i < levels.size(); i++)
        {
            faceOffsets[i] = faceSize;
            faceSize += static_cast<std::size_t>(levels[i]) * levels[i] * 4u;
        }

        std::vector<std::uint8_t> result(faceSize * 6u);
        auto position = 0uz;
        for (auto i = levels.size(); i-- > 0;)
        {
            const auto levelSize = static_cast<std::size_t>(levels[i]) * levels[i] * 4u;
            for (auto face = 0u; face < 6u; face++)
            {
                if (position + levelSize > payload.size())
                    return result;
                std::memcpy(result.data() + face * faceSize + faceOffsets[i], payload.data() + position, levelSize);
                position += levelSize;
            }
        }
        return result;
    }

    void ConvertProbePixels(const ProbeRole role, const std::span<const std::uint8_t> source, const std::span<std::uint8_t> destination)
    {
        for (auto i = 0uz; i + 3 < source.size(); i += 4)
        {
            const auto alpha = source[i + 3];
            destination[i] = ProbeChannel(role, source[i], alpha);
            destination[i + 1] = ProbeChannel(role, source[i + 1], alpha);
            destination[i + 2] = ProbeChannel(role, source[i + 2], alpha);
            destination[i + 3] = 255u;
        }
    }

    ProbeComparison CompareProbeDecoding(const ProbeRole role, const std::span<const std::uint8_t> pixels, const unsigned size, const bool hasMipMaps)
    {
        struct Level
        {
            std::size_t m_offset;
            unsigned m_size;
        };

        std::vector<Level> levels;
        auto offset = 0uz;
        for (auto face = 0u; face < 6u; face++)
        {
            for (auto level = size;; level = std::max(1u, level / 2u))
            {
                levels.emplace_back(Level{offset, level});
                offset += static_cast<std::size_t>(level) * level * 4u;
                if (!hasMipMaps || level == 1u)
                    break;
            }
        }

        const auto decode = [role](const double channel, const double alpha)
        {
            return Iw3ProbeValue(role, channel, alpha);
        };
        const auto converted = [role](const std::uint8_t* texel, const unsigned channel)
        {
            return Iw4ProbeValue(ProbeChannel(role, texel[channel], texel[3]));
        };

        ProbeComparison comparison{};
        const auto compare = [&](const std::initializer_list<const std::uint8_t*> texels)
        {
            const auto weight = 1.0 / static_cast<double>(texels.size());
            for (auto c = 0u; c < 3u; c++)
            {
                double channel = 0.0, alpha = 0.0, destination = 0.0;
                for (const auto* texel : texels)
                {
                    channel += texel[c] * weight;
                    alpha += texel[3] * weight;
                    destination += converted(texel, c) * weight;
                }
                const auto difference = std::fabs(decode(channel, alpha) - destination);
                if (texels.size() == 1u)
                    comparison.m_texel = std::max(comparison.m_texel, difference);
                comparison.m_interpolated = std::max(comparison.m_interpolated, difference);
            }
        };

        const auto levelsPerFace = levels.size() / 6u;
        for (auto i = 0uz; i < levels.size(); i++)
        {
            const auto& level = levels[i];
            if (level.m_offset + static_cast<std::size_t>(level.m_size) * level.m_size * 4u > pixels.size())
                break;
            const auto at = [&pixels](const Level& l, const unsigned x, const unsigned y)
            {
                return pixels.data() + l.m_offset + (static_cast<std::size_t>(y) * l.m_size + x) * 4u;
            };
            const auto hasParent = (i % levelsPerFace) + 1u < levelsPerFace;
            for (auto y = 0u; y < level.m_size; y++)
            {
                for (auto x = 0u; x < level.m_size; x++)
                {
                    const auto* texel = at(level, x, y);
                    compare({texel});
                    if (x + 1u < level.m_size)
                        compare({texel, at(level, x + 1u, y)});
                    if (y + 1u < level.m_size)
                        compare({texel, at(level, x, y + 1u)});
                    if (x + 1u < level.m_size && y + 1u < level.m_size)
                        compare({texel, at(level, x + 1u, y), at(level, x, y + 1u), at(level, x + 1u, y + 1u)});
                    if (hasParent)
                    {
                        const auto& parent = levels[i + 1u];
                        compare({texel, at(parent, std::min(x / 2u, parent.m_size - 1u), std::min(y / 2u, parent.m_size - 1u))});
                    }
                }
            }
        }

        return comparison;
    }

    std::optional<std::string> WalkLightGridRows(const unsigned rowAxis,
                                                 const unsigned colAxis,
                                                 const std::uint16_t* mins,
                                                 const std::uint16_t* maxs,
                                                 const std::uint16_t* rowDataStart,
                                                 const std::span<const std::uint8_t> rawRowData,
                                                 const std::function<void(const LightGridColumn&)>& visit)
    {
        if (rowAxis > 1u || colAxis > 1u || rowAxis == colAxis)
            return std::format("its row axis {} and column axis {} are not the two horizontal axes", rowAxis, colAxis);
        for (auto axis = 0u; axis < 3u; axis++)
        {
            if (mins[axis] > maxs[axis])
                return std::format("its bounds on axis {} are empty ({} to {})", axis, mins[axis], maxs[axis]);
        }

        const auto rowCount = static_cast<unsigned>(maxs[rowAxis]) - mins[rowAxis] + 1u;
        if (!rowDataStart)
            return "it has no row starts";

        for (auto row = 0u; row < rowCount; row++)
        {
            if (rowDataStart[row] == EMPTY_ROW)
                continue;

            const auto offset = static_cast<std::size_t>(rowDataStart[row]) * 4u;
            if (offset + ROW_HEADER_SIZE > rawRowData.size())
                return std::format("its row {} starts outside the {} bytes of row data", row, rawRowData.size());

            const auto colStart = ReadU16(rawRowData, offset);
            const auto colCount = ReadU16(rawRowData, offset + 2);
            const auto zStart = ReadU16(rawRowData, offset + 4);
            const auto zCount = ReadU16(rawRowData, offset + 6);
            auto entry = ReadU32(rawRowData, offset + 8);
            if (colCount == 0 || colStart < mins[colAxis] || colStart + colCount - 1u > maxs[colAxis])
                return std::format(
                    "its row {} covers columns {} to {} outside the bounds {} to {}", row, colStart, colStart + colCount - 1, mins[colAxis], maxs[colAxis]);
            if (zCount == 0 || zStart < mins[2] || zStart + zCount - 1u > maxs[2])
                return std::format("its row {} covers heights {} to {} outside the bounds {} to {}", row, zStart, zStart + zCount - 1, mins[2], maxs[2]);

            auto position = offset + ROW_HEADER_SIZE;
            auto covered = 0u;
            while (covered < colCount)
            {
                if (position + 2u > rawRowData.size())
                    return std::format("its row {} runs past the end of the row data", row);

                const auto count = static_cast<unsigned>(rawRowData[position]);
                const auto height = static_cast<unsigned>(rawRowData[position + 1]);
                const auto runSize = height == 0u ? 2u : zCount > 0xFFu ? 4u : 3u;
                if (position + runSize > rawRowData.size())
                    return std::format("its row {} runs past the end of the row data", row);

                auto zRun = 0u;
                if (height != 0u)
                {
                    zRun = rawRowData[position + 2];
                    if (zCount > 0xFFu)
                        zRun |= static_cast<unsigned>(rawRowData[position + 3]) << 8u;
                    if (zRun + height > zCount)
                        return std::format("its row {} has a column run of height {} from {} above its {} heights", row, height, zRun, zCount);
                }

                for (auto i = 0u; i < count && covered + i < colCount; i++)
                {
                    if (height != 0u)
                        visit(LightGridColumn{row + mins[rowAxis], colStart + covered + i, zStart + zRun, height, entry + height * i});
                }

                entry += height * count;
                covered += count;
                position += runSize;
            }
        }

        return std::nullopt;
    }

    std::optional<std::string> CheckLightGrid(const IW3::GfxLightGrid& grid, const unsigned primaryLightCount)
    {
        if (grid.sunPrimaryLightIndex != 1u || primaryLightCount < 2u)
            return std::format("its sun is primary light {}, and IW4 reads index 255 as the last sun, which a converted world places at index 1",
                               grid.sunPrimaryLightIndex);
        if (grid.colorCount == 0u || !grid.colors)
            return "it has no colours, and both engines fall back to the last colour outside the grid";
        if (grid.entryCount > 0u && !grid.entries)
            return "it has no entries";
        if (grid.rawRowDataSize > 0u && !grid.rawRowData)
            return "it has no row data";

        std::optional<std::string> columnError;
        auto error = WalkLightGridRows(grid.rowAxis,
                                       grid.colAxis,
                                       grid.mins,
                                       grid.maxs,
                                       grid.rowDataStart,
                                       std::span(reinterpret_cast<const std::uint8_t*>(grid.rawRowData), grid.rawRowDataSize),
                                       [&grid, &columnError](const LightGridColumn& column)
                                       {
                                           if (!columnError && static_cast<unsigned long long>(column.m_first_entry) + column.m_height > grid.entryCount)
                                               columnError = std::format("its column {},{} names entries {} to {} beyond its {} entries",
                                                                         column.m_row,
                                                                         column.m_column,
                                                                         column.m_first_entry,
                                                                         column.m_first_entry + column.m_height - 1,
                                                                         grid.entryCount);
                                       });
        if (error)
            return error;
        if (columnError)
            return columnError;

        for (auto i = 0u; i < grid.entryCount; i++)
        {
            const auto& entry = grid.entries[i];
            if (entry.colorsIndex >= grid.colorCount)
                return std::format("its entry {} names colour {} of {}", i, entry.colorsIndex, grid.colorCount);
            const auto light = static_cast<unsigned char>(entry.primaryLightIndex);
            if (light >= primaryLightCount && light != LIGHT_GRID_SUN_INDEX)
                return std::format("its entry {} names primary light {} of {}", i, light, primaryLightCount);
        }

        return std::nullopt;
    }

    std::expected<IW4::GfxLightGrid, std::string> ConvertLightGrid(const IW3::GfxLightGrid& grid, const unsigned primaryLightCount, MemoryManager& memory)
    {
        if (auto error = CheckLightGrid(grid, primaryLightCount))
            return std::unexpected(std::move(*error));

        IW4::GfxLightGrid converted{};
        converted.hasLightRegions = grid.hasLightRegions;
        converted.lastSunPrimaryLightIndex = grid.sunPrimaryLightIndex;
        std::memcpy(converted.mins, grid.mins, sizeof(converted.mins));
        std::memcpy(converted.maxs, grid.maxs, sizeof(converted.maxs));
        converted.rowAxis = grid.rowAxis;
        converted.colAxis = grid.colAxis;

        const auto rowCount = static_cast<std::size_t>(grid.maxs[grid.rowAxis]) - grid.mins[grid.rowAxis] + 1u;
        converted.rowDataStart = memory.Alloc<std::uint16_t>(rowCount);
        std::memcpy(converted.rowDataStart, grid.rowDataStart, rowCount * sizeof(std::uint16_t));

        converted.rawRowDataSize = grid.rawRowDataSize;
        if (grid.rawRowDataSize > 0u)
        {
            converted.rawRowData = memory.Alloc<char>(grid.rawRowDataSize);
            std::memcpy(converted.rawRowData, grid.rawRowData, grid.rawRowDataSize);
        }

        converted.entryCount = grid.entryCount;
        if (grid.entryCount > 0u)
        {
            converted.entries = memory.Alloc<IW4::GfxLightGridEntry>(grid.entryCount);
            for (auto i = 0u; i < grid.entryCount; i++)
            {
                converted.entries[i].colorsIndex = grid.entries[i].colorsIndex;
                converted.entries[i].primaryLightIndex = grid.entries[i].primaryLightIndex;
                converted.entries[i].needsTrace = grid.entries[i].needsTrace;
            }
        }

        converted.colorCount = grid.colorCount;
        converted.colors = memory.Alloc<IW4::GfxLightGridColors>(grid.colorCount);
        static_assert(sizeof(IW4::GfxLightGridColors) == sizeof(IW3::GfxLightGridColors));
        std::memcpy(converted.colors, grid.colors, grid.colorCount * sizeof(IW4::GfxLightGridColors));

        return converted;
    }

    double LightmapLookupCoordinate(const int lmapLookupStart, const unsigned attenuationWidth, const double distanceFraction)
    {
        return (distanceFraction * attenuationWidth + lmapLookupStart) / LIGHTMAP_LOOKUP_ROW_WIDTH;
    }
} // namespace porting::iw3_iw4
