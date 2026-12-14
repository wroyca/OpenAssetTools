#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Utils/MemoryManager.h"

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr auto LIGHT_GRID_SUN_INDEX = 255u;
    constexpr auto LIGHT_GRID_XY_SHIFT = 5u;
    constexpr auto LIGHT_GRID_Z_SHIFT = 6u;
    constexpr auto LIGHT_GRID_ORIGIN = 0x20000;
    constexpr auto LIGHTMAP_LOOKUP_ROW_WIDTH = 512u;

    enum class ProbeRole : std::uint8_t
    {
        LIT,
        WATER
    };

    [[nodiscard]] std::uint8_t ProbeChannel(ProbeRole role, std::uint8_t channel, std::uint8_t alpha);
    [[nodiscard]] double Iw3ProbeValue(ProbeRole role, double channel, double alpha);
    [[nodiscard]] double Iw4ProbeValue(double channel);
    [[nodiscard]] std::optional<std::string> CheckReflectionProbe(const IW3::GfxImage& image);
    [[nodiscard]] std::vector<std::uint8_t> IwiCubeToFaceMajor(std::span<const std::uint8_t> payload, unsigned size, bool hasMipMaps);
    void ConvertProbePixels(ProbeRole role, std::span<const std::uint8_t> source, std::span<std::uint8_t> destination);

    constexpr auto PROBE_TOLERANCE = 1.0 / 255.0;

    struct ProbeComparison
    {
        double m_texel;
        double m_interpolated;
    };

    [[nodiscard]] ProbeComparison CompareProbeDecoding(ProbeRole role, std::span<const std::uint8_t> pixels, unsigned size, bool hasMipMaps);

    struct LightGridColumn
    {
        unsigned m_row;
        unsigned m_column;
        unsigned m_z_start;
        unsigned m_height;
        unsigned m_first_entry;
    };

    [[nodiscard]] std::optional<std::string> WalkLightGridRows(unsigned rowAxis,
                                                               unsigned colAxis,
                                                               const std::uint16_t* mins,
                                                               const std::uint16_t* maxs,
                                                               const std::uint16_t* rowDataStart,
                                                               std::span<const std::uint8_t> rawRowData,
                                                               const std::function<void(const LightGridColumn&)>& visit);

    [[nodiscard]] std::optional<std::string> CheckLightGrid(const IW3::GfxLightGrid& grid, unsigned primaryLightCount);
    [[nodiscard]] std::expected<IW4::GfxLightGrid, std::string>
        ConvertLightGrid(const IW3::GfxLightGrid& grid, unsigned primaryLightCount, MemoryManager& memory);

    [[nodiscard]] double LightmapLookupCoordinate(int lmapLookupStart, unsigned attenuationWidth, double distanceFraction);
} // namespace porting::iw3_iw4
