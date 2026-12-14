#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/LightingTransfer.h"
#include "Game/IW4/IW4.h"
#include "Image/IwiLoader.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

using namespace stock_test;

namespace
{
    void Line(const std::string& game, const std::string& map, const std::string& key, const std::string& value)
    {
        std::cout << std::format("LIGHTING\t{}\t{}\t{}\t{}\n", game, map, key, value);
    }

    std::vector<std::string> MapNames(const fs::path& directory)
    {
        std::vector<std::string> maps;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            const auto stem = entry.path().stem().string();
            if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
                maps.emplace_back(stem);
        }
        std::ranges::sort(maps);
        return maps;
    }

    template<typename Image_t> std::string Describe(const Image_t* image)
    {
        if (!image)
            return "null";
        const auto* def = image->texture.loadDef;
        unsigned flags = 0;
        if (def)
            flags = static_cast<unsigned>(def->flags);
        return std::format("{} map={} fmt={} {}x{}x{} levels={} flags={:x} size={} cat={} sem={} picmip={},{} noPicmip={}",
                           image->name,
                           static_cast<int>(image->mapType),
                           def ? def->format : -1,
                           image->width,
                           image->height,
                           image->depth,
                           def ? static_cast<int>(def->levelCount) : -1,
                           flags,
                           def ? def->resourceSize : 0u,
                           static_cast<int>(image->category),
                           static_cast<int>(image->semantic),
                           static_cast<int>(image->picmip.platform[0]),
                           static_cast<int>(image->picmip.platform[1]),
                           image->noPicmip);
    }

    template<typename World_t, typename Image_t>
    void SurveyWorld(const std::string& game,
                     const std::string& map,
                     const World_t& world,
                     const Image_t* const* probeImages,
                     const unsigned probeCount,
                     const int lightmapCount,
                     const auto* lightmaps)
    {
        Line(game, map, "lightmaps", std::to_string(lightmapCount));
        for (auto i = 0; i < lightmapCount; i++)
        {
            Line(game, map, std::format("lightmap{}.primary", i), Describe(lightmaps[i].primary));
            Line(game, map, std::format("lightmap{}.secondary", i), Describe(lightmaps[i].secondary));
        }
        Line(game, map, "probes", std::to_string(probeCount));
        std::map<std::string, unsigned> shapes;
        for (auto i = 0u; i < probeCount; i++)
        {
            auto text = Describe(probeImages[i]);
            text = text.substr(text.find(' ') + 1);
            shapes[text]++;
        }
        for (const auto& [shape, count] : shapes)
            Line(game, map, "probeShape", std::format("{} x{}", shape, count));

        const auto& grid = world.lightGrid;
        unsigned needsTrace = 0;
        std::set<unsigned> colorIndices;
        for (auto i = 0u; i < grid.entryCount; i++)
        {
            needsTrace += grid.entries[i].needsTrace ? 1u : 0u;
            colorIndices.emplace(grid.entries[i].colorsIndex);
        }
        Line(game,
             map,
             "grid",
             std::format("regions={} mins={},{},{} maxs={},{},{} rowAxis={} colAxis={} rawRowDataSize={} entries={} colors={} needsTrace={} "
                         "colorIndexMax={} distinctColorIndices={}",
                         grid.hasLightRegions,
                         grid.mins[0],
                         grid.mins[1],
                         grid.mins[2],
                         grid.maxs[0],
                         grid.maxs[1],
                         grid.maxs[2],
                         grid.rowAxis,
                         grid.colAxis,
                         grid.rawRowDataSize,
                         grid.entryCount,
                         grid.colorCount,
                         needsTrace,
                         colorIndices.empty() ? 0u : *colorIndices.rbegin(),
                         colorIndices.size()));
    }

    struct Stat
    {
        double m_max = 0.0;
        double m_sum = 0.0;
        unsigned long long m_count = 0;

        void Add(const double value)
        {
            m_max = std::max(m_max, value);
            m_sum += value;
            m_count++;
        }

        [[nodiscard]] std::string Text() const
        {
            return std::format("max={:.6f} mean={:.6f} n={}", m_max, m_count ? m_sum / static_cast<double>(m_count) : 0.0, m_count);
        }
    };

    struct Face
    {
        const std::uint8_t* m_pixels;
        unsigned m_size;

        [[nodiscard]] const std::uint8_t* At(const unsigned x, const unsigned y) const
        {
            return m_pixels + (static_cast<std::size_t>(y) * m_size + x) * 4u;
        }
    };

    std::vector<std::vector<Face>> CubeFaces(const std::uint8_t* data, const unsigned size, const bool mips)
    {
        std::vector<std::vector<Face>> faces(6);
        auto offset = 0uz;
        for (auto face = 0u; face < 6u; face++)
        {
            for (auto level = size;; level = std::max(1u, level / 2u))
            {
                faces[face].emplace_back(Face{data + offset, level});
                offset += static_cast<std::size_t>(level) * level * 4u;
                if (!mips || level == 1u)
                    break;
            }
        }
        return faces;
    }

    void SurveyProbes(const std::string& game, const std::string& map, const auto* const* images, const unsigned count)
    {
        using porting::iw3_iw4::ProbeRole;
        Stat quantization, quantizationWater, pairError, quadError, convertedPairError, mipRgb, mipAlpha, trilinearError, mipDecoded;
        unsigned long long maxChannel255 = 0, maxChannelAbove240 = 0;
        unsigned minAlpha = 255u, maxAlpha = 0u;
        double maxValue = 0.0;
        unsigned long long texels = 0, waterSaturated = 0, alpha255 = 0;
        for (auto p = 0u; p < count; p++)
        {
            const auto* image = images[p];
            if (!image || !image->texture.loadDef || image->texture.loadDef->format != 21 || image->texture.loadDef->resourceSize == 0)
                continue;
            if (const auto* directory = std::getenv("OAT_SURVEY_PROBE_DIR"); directory && game == "iw3")
            {
                std::ofstream out(fs::path(directory)
                                      / std::format("{}.{}.{}.{}.bin", map, p, image->width, image->texture.loadDef->levelCount == 0 ? "mips" : "nomips"),
                                  std::ios::binary);
                out.write(image->texture.loadDef->data, image->texture.loadDef->resourceSize);
            }
            const auto mips = image->texture.loadDef->levelCount == 0;
            const auto faces = CubeFaces(reinterpret_cast<const std::uint8_t*>(image->texture.loadDef->data), image->width, mips);
            for (const auto& levels : faces)
            {
                for (auto l = 0uz; l < levels.size(); l++)
                {
                    const auto& face = levels[l];
                    for (auto y = 0u; y < face.m_size; y++)
                    {
                        for (auto x = 0u; x < face.m_size; x++)
                        {
                            const auto* t = face.At(x, y);
                            const auto a = t[3];
                            minAlpha = std::min<unsigned>(minAlpha, a);
                            maxAlpha = std::max<unsigned>(maxAlpha, a);
                            alpha255 += a == 255u ? 1u : 0u;
                            maxChannel255 += std::max({t[0], t[1], t[2]}) == 255u ? 1u : 0u;
                            maxChannelAbove240 += std::max({t[0], t[1], t[2]}) >= 240u ? 1u : 0u;
                            texels++;
                            for (auto c = 0u; c < 3u; c++)
                            {
                                const auto exact = porting::iw3_iw4::Iw3ProbeValue(ProbeRole::LIT, t[c], a);
                                maxValue = std::max(maxValue, exact);
                                waterSaturated += exact * 4.0 > 1.0 ? 1u : 0u;
                                quantization.Add(std::fabs(porting::iw3_iw4::Iw4ProbeValue(porting::iw3_iw4::ProbeChannel(ProbeRole::LIT, t[c], a)) - exact));
                                quantizationWater.Add(std::fabs(porting::iw3_iw4::Iw4ProbeValue(porting::iw3_iw4::ProbeChannel(ProbeRole::WATER, t[c], a))
                                                                - porting::iw3_iw4::Iw3ProbeValue(ProbeRole::WATER, t[c], a)));
                            }
                            for (const auto [dx, dy] : {
                                     std::pair{1u, 0u},
                                     std::pair{0u, 1u}
                            })
                            {
                                if (x + dx >= face.m_size || y + dy >= face.m_size)
                                    continue;
                                const auto* u = face.At(x + dx, y + dy);
                                for (auto c = 0u; c < 3u; c++)
                                {
                                    const auto iw3 = (t[c] + u[c]) / 2.0 / 255.0 * ((t[3] + u[3]) / 2.0 / 255.0);
                                    const auto premultiplied = (t[c] * t[3] + u[c] * u[3]) / 2.0 / 65025.0;
                                    pairError.Add(std::fabs(iw3 - premultiplied));
                                    const auto converted = (porting::iw3_iw4::ProbeChannel(ProbeRole::LIT, t[c], t[3])
                                                            + porting::iw3_iw4::ProbeChannel(ProbeRole::LIT, u[c], u[3]))
                                                           / 2.0 / 255.0;
                                    convertedPairError.Add(std::fabs(iw3 - converted));
                                }
                            }
                            if (x + 1u < face.m_size && y + 1u < face.m_size)
                            {
                                const std::uint8_t* q[4]{t, face.At(x + 1, y), face.At(x, y + 1), face.At(x + 1, y + 1)};
                                for (auto c = 0u; c < 3u; c++)
                                {
                                    double rgb = 0.0, alpha = 0.0, product = 0.0;
                                    for (const auto* v : q)
                                    {
                                        rgb += v[c] / 4.0;
                                        alpha += v[3] / 4.0;
                                        product += v[c] * v[3] / 4.0;
                                    }
                                    quadError.Add(std::fabs(rgb * alpha - product) / 65025.0);
                                }
                            }
                            if (l + 1 < levels.size() && face.m_size > 1u)
                            {
                                const auto& parent = levels[l + 1];
                                const auto* v = parent.At(std::min(x / 2u, parent.m_size - 1u), std::min(y / 2u, parent.m_size - 1u));
                                for (auto c = 0u; c < 3u; c++)
                                {
                                    const auto iw3 = (t[c] + v[c]) / 2.0 * ((t[3] + v[3]) / 2.0) / 65025.0;
                                    const auto premultiplied = (t[c] * t[3] + v[c] * v[3]) / 2.0 / 65025.0;
                                    trilinearError.Add(std::fabs(iw3 - premultiplied));
                                }
                            }
                        }
                    }
                    if (l + 1 < levels.size() && face.m_size > 1u)
                    {
                        const auto& parent = levels[l + 1];
                        for (auto y = 0u; y < parent.m_size; y++)
                        {
                            for (auto x = 0u; x < parent.m_size; x++)
                            {
                                for (auto c = 0u; c < 3u; c++)
                                {
                                    double decoded = 0.0;
                                    for (const auto [dx, dy] : {
                                             std::pair{0u, 0u},
                                             std::pair{1u, 0u},
                                             std::pair{0u, 1u},
                                             std::pair{1u, 1u}
                                    })
                                    {
                                        const auto* v = face.At(std::min(2u * x + dx, face.m_size - 1u), std::min(2u * y + dy, face.m_size - 1u));
                                        decoded += v[c] * v[3] / 4.0;
                                    }
                                    mipDecoded.Add(std::fabs(decoded - parent.At(x, y)[c] * parent.At(x, y)[3]) / 65025.0);
                                }
                                for (auto c = 0u; c < 4u; c++)
                                {
                                    double box = 0.0;
                                    for (const auto [dx, dy] : {
                                             std::pair{0u, 0u},
                                             std::pair{1u, 0u},
                                             std::pair{0u, 1u},
                                             std::pair{1u, 1u}
                                    })
                                        box += face.At(std::min(2u * x + dx, face.m_size - 1u), std::min(2u * y + dy, face.m_size - 1u))[c] / 4.0;
                                    (c == 3u ? mipAlpha : mipRgb).Add(std::fabs(box - parent.At(x, y)[c]));
                                }
                            }
                        }
                    }
                }
            }
        }
        for (const auto role : {ProbeRole::LIT, ProbeRole::WATER})
        {
            auto passing = 0u, measured = 0u;
            double worst = 0.0, best = 1.0, worstTexel = 0.0;
            for (auto p = 0u; p < count; p++)
            {
                const auto* image = images[p];
                if (!image || !image->texture.loadDef || image->texture.loadDef->format != 21 || image->texture.loadDef->resourceSize == 0)
                    continue;
                const auto comparison = porting::iw3_iw4::CompareProbeDecoding(
                    role,
                    std::span(reinterpret_cast<const std::uint8_t*>(image->texture.loadDef->data), image->texture.loadDef->resourceSize),
                    image->width,
                    image->texture.loadDef->levelCount == 0);
                measured++;
                passing += comparison.m_interpolated <= porting::iw3_iw4::PROBE_TOLERANCE ? 1u : 0u;
                worst = std::max(worst, comparison.m_interpolated);
                best = std::min(best, comparison.m_interpolated);
                worstTexel = std::max(worstTexel, comparison.m_texel);
            }
            Line(game,
                 map,
                 role == ProbeRole::WATER ? "probeEquivalenceWater" : "probeEquivalence",
                 std::format("passing={} of {} interpolated={:.5f}..{:.5f} texel={:.5f}", passing, measured, best, worst, worstTexel));
        }
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(*images[0])>, IW3::GfxImage>)
        {
            auto bothRoles = 0u, iw4x = 0u, unsupported = 0u;
            for (auto p = 0u; p < count; p++)
            {
                const auto* image = images[p];
                if (!image || porting::iw3_iw4::CheckReflectionProbe(*image))
                {
                    unsupported++;
                    continue;
                }
                iw4x++;
                if (!image->texture.loadDef || image->texture.loadDef->resourceSize == 0)
                    continue;
                const std::span data(reinterpret_cast<const std::uint8_t*>(image->texture.loadDef->data), image->texture.loadDef->resourceSize);
                const auto mips = image->texture.loadDef->levelCount == 0;
                bothRoles +=
                    porting::iw3_iw4::CompareProbeDecoding(ProbeRole::LIT, data, image->width, mips).m_interpolated <= porting::iw3_iw4::PROBE_TOLERANCE
                            && porting::iw3_iw4::CompareProbeDecoding(ProbeRole::WATER, data, image->width, mips).m_interpolated
                                   <= porting::iw3_iw4::PROBE_TOLERANCE
                        ? 1u
                        : 0u;
            }
            Line(game, map, "probeSupport", std::format("probes={} iw4BothRoles={} iw4x={} unsupported={}", count, bothRoles, iw4x, unsupported));
        }
        Line(game,
             map,
             "probeValues",
             std::format("texels={} alpha={}..{} alpha255={} maxRgbTimesAlpha={:.6f} waterSaturatedChannels={}",
                         texels,
                         minAlpha,
                         maxAlpha,
                         alpha255,
                         maxValue,
                         waterSaturated));
        Line(game, map, "probeQuantization", quantization.Text());
        Line(game, map, "probeQuantizationWater", quantizationWater.Text());
        Line(game, map, "probeBilinearPair", pairError.Text());
        Line(game, map, "probeBilinearQuad", quadError.Text());
        Line(game, map, "probeBilinearPairConverted", convertedPairError.Text());
        Line(game, map, "probeTrilinear", trilinearError.Text());
        Line(game, map, "probeMipBoxRgb", mipRgb.Text());
        Line(game, map, "probeMipBoxAlpha", mipAlpha.Text());
        Line(game, map, "probeMipBoxDecoded", mipDecoded.Text());
        Line(game, map, "probeRgbm", std::format("maxChannel255={} maxChannelAbove240={} of {}", maxChannel255, maxChannelAbove240, texels));
    }

    template<typename World_t>
    void SurveyLightmapPixels(const std::string& game, const std::string& map, const World_t& world, const int lightmapCount, const auto* lightmaps)
    {
        unsigned directionAlpha[2][2]{
            {255u, 0u},
            {255u, 0u}
        };
        Stat topRgb, bottomRgb, primary;
        for (auto i = 0; i < lightmapCount; i++)
        {
            const auto* secondary = lightmaps[i].secondary;
            if (secondary && secondary->texture.loadDef && secondary->texture.loadDef->format == 21 && secondary->texture.loadDef->resourceSize)
            {
                const auto* data = reinterpret_cast<const std::uint8_t*>(secondary->texture.loadDef->data);
                const auto half = static_cast<std::size_t>(secondary->width) * secondary->height / 2u;
                for (auto t = 0uz; t < half * 2u; t++)
                {
                    const auto* v = data + t * 4u;
                    const auto bottom = t >= half ? 1 : 0;
                    directionAlpha[bottom][0] = std::min<unsigned>(directionAlpha[bottom][0], v[3]);
                    directionAlpha[bottom][1] = std::max<unsigned>(directionAlpha[bottom][1], v[3]);
                    (bottom ? bottomRgb : topRgb).Add(std::max({v[0], v[1], v[2]}) / 255.0);
                }
            }
            const auto* primaryImage = lightmaps[i].primary;
            if (primaryImage && primaryImage->texture.loadDef && primaryImage->texture.loadDef->resourceSize)
            {
                const auto* data = reinterpret_cast<const std::uint8_t*>(primaryImage->texture.loadDef->data);
                for (auto t = 0uz; t < static_cast<std::size_t>(primaryImage->width) * primaryImage->height; t += 7u)
                    primary.Add(data[t] / 255.0);
            }
        }
        Line(game,
             map,
             "lightmapPixels",
             std::format("topAlpha={}..{} bottomAlpha={}..{} topRgb({}) bottomRgb({}) primarySampled({})",
                         directionAlpha[0][0],
                         directionAlpha[0][1],
                         directionAlpha[1][0],
                         directionAlpha[1][1],
                         topRgb.Text(),
                         bottomRgb.Text(),
                         primary.Text()));
    }

    std::optional<std::vector<std::uint8_t>> LoadFalloff(ISearchPath& resources, const std::string& name, unsigned& width)
    {
        auto file = resources.Open(std::format("images/{}.iwi", name));
        if (!file.IsOpen())
            return std::nullopt;
        const auto loaded = image::LoadIwi(*file.m_stream);
        if (!loaded)
            return std::nullopt;
        const auto& texture = *loaded->m_texture;
        width = texture.GetWidth();
        const auto* pixels = texture.GetBufferForMipLevel(0);
        std::vector<std::uint8_t> values(width);
        auto stride = 1u, offset = 0u;
        switch (texture.GetFormat()->GetId())
        {
        case image::ImageFormatId::B8_G8_R8_X8:
        case image::ImageFormatId::B8_G8_R8_A8:
            stride = 4u;
            offset = 2u;
            break;
        case image::ImageFormatId::R8_G8_B8_A8:
            stride = 4u;
            break;
        case image::ImageFormatId::R8_A8:
            stride = 2u;
            break;
        case image::ImageFormatId::R8:
        case image::ImageFormatId::A8:
            break;
        default:
            return std::nullopt;
        }
        for (auto i = 0u; i < width; i++)
            values[i] = pixels[i * stride + offset];
        return values;
    }

    void SurveyAttenuationRows(const std::string& game,
                               const std::string& map,
                               const int lightmapCount,
                               const auto* lightmaps,
                               const std::string& defName,
                               const int lmapLookupStart,
                               const std::string& imageName,
                               ISearchPath& resources)
    {
        unsigned width = 0;
        const auto falloff = LoadFalloff(resources, imageName, width);
        if (!falloff)
        {
            Line(game, map, "attenuationRow", std::format("{} start={} image={} unreadable", defName, lmapLookupStart, imageName));
            return;
        }
        for (auto i = 0; i < lightmapCount; i++)
        {
            const auto* secondary = lightmaps[i].secondary;
            if (!secondary || !secondary->texture.loadDef || secondary->texture.loadDef->format != 21 || !secondary->texture.loadDef->resourceSize)
                continue;
            const auto* row = reinterpret_cast<const std::uint8_t*>(secondary->texture.loadDef->data);
            const auto pageWidth = static_cast<double>(secondary->width);
            double maxError = 0.0, borderError = 0.0;
            for (auto t = 0u; t < width; t++)
            {
                const auto u = porting::iw3_iw4::LightmapLookupCoordinate(lmapLookupStart, width, (t + 0.5) / width);
                const auto x = u * pageWidth - 0.5;
                const auto x0 = static_cast<int>(std::floor(x));
                const auto f = x - x0;
                for (auto c = 0u; c < 3u; c++)
                {
                    const auto a = row[std::clamp(x0, 0, static_cast<int>(pageWidth) - 1) * 4 + c];
                    const auto b = row[std::clamp(x0 + 1, 0, static_cast<int>(pageWidth) - 1) * 4 + c];
                    maxError = std::max(maxError, std::fabs(a + (b - a) * f - (*falloff)[t]));
                }
            }
            for (const auto [d, t] : {
                     std::pair{0.0, 0u        },
                     std::pair{1.0, width - 1u}
            })
            {
                const auto u = porting::iw3_iw4::LightmapLookupCoordinate(lmapLookupStart, width, d);
                const auto x = std::clamp(static_cast<int>(std::floor(u * pageWidth - 0.5)), 0, static_cast<int>(pageWidth) - 2);
                for (auto c = 0u; c < 3u; c++)
                {
                    const auto f = u * pageWidth - 0.5 - x;
                    const auto value = row[x * 4 + c] + (row[(x + 1) * 4 + c] - row[x * 4 + c]) * f;
                    borderError = std::max(borderError, std::fabs(value - (*falloff)[t]));
                }
            }
            Line(game,
                 map,
                 "attenuationRow",
                 std::format("{} page={} pageWidth={} start={} image={} width={} maxError={:.3f} edgeError={:.3f}",
                             defName,
                             i,
                             secondary->width,
                             lmapLookupStart,
                             imageName,
                             width,
                             maxError,
                             borderError));
        }
    }

    template<typename Grid_t> void SurveyGridRows(const std::string& game, const std::string& map, const Grid_t& grid, const char* check)
    {
        unsigned long long samples = 0, columns = 0, maxEnd = 0;
        const auto error = porting::iw3_iw4::WalkLightGridRows(grid.rowAxis,
                                                               grid.colAxis,
                                                               grid.mins,
                                                               grid.maxs,
                                                               grid.rowDataStart,
                                                               std::span(reinterpret_cast<const std::uint8_t*>(grid.rawRowData), grid.rawRowDataSize),
                                                               [&](const porting::iw3_iw4::LightGridColumn& column)
                                                               {
                                                                   columns++;
                                                                   samples += column.m_height;
                                                                   maxEnd = std::max<unsigned long long>(maxEnd, column.m_first_entry + column.m_height);
                                                               });
        std::set<unsigned> needsTrace;
        unsigned maxColorByte = 0;
        for (auto i = 0u; i < grid.entryCount; i++)
            needsTrace.emplace(static_cast<unsigned char>(grid.entries[i].needsTrace));
        for (auto i = 0u; i < grid.colorCount; i++)
        {
            for (const auto& rgb : grid.colors[i].rgb)
                maxColorByte = std::max({maxColorByte,
                                         static_cast<unsigned>(static_cast<unsigned char>(rgb[0])),
                                         static_cast<unsigned>(static_cast<unsigned char>(rgb[1])),
                                         static_cast<unsigned>(static_cast<unsigned char>(rgb[2]))});
        }
        std::string traces;
        for (const auto value : needsTrace)
            traces += std::format("{:x} ", value);
        Line(game,
             map,
             "gridRows",
             std::format("walk={} columns={} samples={} entries={} maxEntryEnd={} needsTraceValues=({}) maxColorByte={} check={}",
                         error ? *error : "ok",
                         columns,
                         samples,
                         grid.entryCount,
                         maxEnd,
                         traces,
                         maxColorByte,
                         check));
    }
} // namespace

namespace
{
    template<typename World_t> void SurveyStaticModelLighting(const std::string& game, const std::string& map, const World_t& world)
    {
        std::set<unsigned> handles, flags;
        unsigned long long groundNonZero = 0, groundAlphaNot255 = 0, originInside = 0, count = world.dpvs.smodelCount;
        double maxOriginOffset = 0.0;
        for (auto i = 0u; i < world.dpvs.smodelCount; i++)
        {
            const auto& draw = world.dpvs.smodelDrawInsts[i];
            const auto& inst = world.dpvs.smodelInsts[i];
            handles.emplace(draw.lightingHandle);
            flags.emplace(static_cast<unsigned char>(draw.flags));
            if constexpr (requires { inst.groundLighting; })
            {
                groundNonZero += inst.groundLighting.packed != 0 ? 1u : 0u;
                groundAlphaNot255 += (inst.groundLighting.packed >> 24u) != 0xFFu ? 1u : 0u;
                for (auto axis = 0; axis < 3; axis++)
                    maxOriginOffset = std::max(maxOriginOffset, std::fabs(draw.placement.origin[axis] - (inst.mins[axis] + inst.maxs[axis]) / 2.0));
            }
            else
            {
                groundNonZero += draw.groundLighting.packed != 0 ? 1u : 0u;
                groundAlphaNot255 += (draw.groundLighting.packed >> 24u) != 0xFFu ? 1u : 0u;
                auto inside = true;
                for (auto axis = 0; axis < 3; axis++)
                {
                    inside = inside && inst.lightingOrigin[axis] >= inst.bounds.midPoint.v[axis] - inst.bounds.halfSize.v[axis] - 0.01f
                             && inst.lightingOrigin[axis] <= inst.bounds.midPoint.v[axis] + inst.bounds.halfSize.v[axis] + 0.01f;
                    maxOriginOffset = std::max(maxOriginOffset, static_cast<double>(std::fabs(inst.lightingOrigin[axis] - inst.bounds.midPoint.v[axis])));
                }
                originInside += inside ? 1u : 0u;
            }
        }
        std::string flagText;
        for (const auto value : flags)
            flagText += std::format("{:x} ", value);
        Line(game,
             map,
             "smodelLighting",
             std::format("smodels={} lightingHandles={}..{} distinct={} flags=({}) groundLightingNonZero={} groundAlphaNot255={} lightingOriginInsideBounds={} "
                         "maxOriginOffset={:.2f}",
                         count,
                         handles.empty() ? 0u : *handles.begin(),
                         handles.empty() ? 0u : *handles.rbegin(),
                         handles.size(),
                         flagText,
                         groundNonZero,
                         groundAlphaNot255,
                         originInside,
                         maxOriginOffset));
    }

    void SurveyVertexColors(const std::string& game, const std::string& map, const unsigned vertexCount, const auto* vertices)
    {
        unsigned long long white = 0, opaque = 0;
        unsigned minChannel = 255u;
        for (auto i = 0u; i < vertexCount; i++)
        {
            const auto packed = vertices[i].color.packed;
            white += packed == 0xFFFFFFFFu ? 1u : 0u;
            opaque += (packed >> 24u) == 0xFFu ? 1u : 0u;
            minChannel = std::min({minChannel, packed & 0xFFu, (packed >> 8u) & 0xFFu, (packed >> 16u) & 0xFFu});
        }
        Line(game, map, "vertexColor", std::format("vertices={} white={} opaque={} minRgb={}", vertexCount, white, opaque, minChannel));
    }

    template<typename ComWorldAsset_t, typename LightDefAsset_t, typename ImageAsset_t>
    void SurveyDefinitions(const std::string& game,
                           const std::string& map,
                           const Zone& zone,
                           const std::vector<const Zone*>& dependencies,
                           const int lightmapCount,
                           const auto* lightmaps,
                           ISearchPath& resources)
    {
        std::set<std::string> names;
        for (const auto* asset : zone.m_pools.PoolAssets<ComWorldAsset_t>())
        {
            if (asset->IsReference())
                continue;
            for (auto i = 0u; i < asset->Asset()->primaryLightCount; i++)
            {
                if (asset->Asset()->primaryLights[i].defName)
                    names.emplace(asset->Asset()->primaryLights[i].defName);
            }
        }
        for (const auto& name : names)
        {
            const typename LightDefAsset_t::Type* def = nullptr;
            for (const auto* candidateZone : {&zone})
            {
                const auto* asset = candidateZone->m_pools.template GetAsset<LightDefAsset_t>(name);
                if (asset && !asset->IsReference())
                    def = asset->Asset();
            }
            for (const auto* candidateZone : dependencies)
            {
                const auto* asset = candidateZone->m_pools.template GetAsset<LightDefAsset_t>(name);
                if (!def && asset && !asset->IsReference())
                    def = asset->Asset();
            }
            if (!def || !def->attenuation.image)
            {
                Line(game, map, "attenuationRow", std::format("{} unresolved", name));
                continue;
            }
            std::string imageName = def->attenuation.image->name;
            if (!imageName.empty() && imageName[0] == ',')
                imageName = imageName.substr(1);
            SurveyAttenuationRows(game, map, lightmapCount, lightmaps, name, def->lmapLookupStart, imageName, resources);
        }
    }
} // namespace

TEST_CASE("Stock world lighting", "[.stock][survey][world][lighting]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    const auto resources3 = LoadResources(fs::path(root3) / "main");
    std::vector<std::unique_ptr<Zone>> common3;
    std::vector<const Zone*> dependencies3;
    for (const auto* name : {"code_post_gfx_mp", "common_mp"})
        dependencies3.emplace_back(common3.emplace_back(LoadStockZone(directory3, name)).get());
    for (const auto& map : MapNames(directory3))
    {
        const auto zone = LoadStockZone(directory3, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetGfxWorld>())
        {
            if (asset->IsReference())
                continue;
            const auto& world = *asset->Asset();
            std::vector<const IW3::GfxImage*> probes;
            for (auto i = 0u; i < world.reflectionProbeCount; i++)
                probes.emplace_back(world.reflectionProbes[i].reflectionImage);
            SurveyWorld("iw3", map, world, probes.data(), world.reflectionProbeCount, world.lightmapCount, world.lightmaps);
            SurveyProbes("iw3", map, probes.data(), world.reflectionProbeCount);
            SurveyStaticModelLighting("iw3", map, world);
            SurveyVertexColors("iw3", map, world.vertexCount, world.vd.vertices);
            SurveyLightmapPixels("iw3", map, world, world.lightmapCount, world.lightmaps);
            const auto check = porting::iw3_iw4::CheckLightGrid(world.lightGrid, world.primaryLightCount);
            SurveyGridRows("iw3", map, world.lightGrid, check ? check->c_str() : "ok");
            SurveyDefinitions<IW3::AssetComWorld, IW3::AssetLightDef, IW3::AssetImage>(
                "iw3", map, *zone, dependencies3, world.lightmapCount, world.lightmaps, *resources3);
        }
    }

    const auto directory4 = fs::path(root4) / "zone" / "english";
    const auto resources4 = LoadResources(fs::path(root4) / "main");
    std::vector<std::unique_ptr<Zone>> common4;
    std::vector<const Zone*> dependencies4;
    for (const auto* name : {"code_post_gfx_mp", "common_mp"})
        dependencies4.emplace_back(common4.emplace_back(LoadStockZone(directory4, name)).get());
    for (const auto& map : MapNames(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGfxWorld>())
        {
            if (asset->IsReference())
                continue;
            const auto& world = *asset->Asset();
            SurveyWorld("iw4", map, world, world.draw.reflectionProbes, world.draw.reflectionProbeCount, world.draw.lightmapCount, world.draw.lightmaps);
            SurveyProbes("iw4", map, world.draw.reflectionProbes, world.draw.reflectionProbeCount);
            SurveyStaticModelLighting("iw4", map, world);
            SurveyVertexColors("iw4", map, world.draw.vertexCount, world.draw.vd.vertices);
            SurveyLightmapPixels("iw4", map, world, world.draw.lightmapCount, world.draw.lightmaps);
            SurveyGridRows("iw4", map, world.lightGrid, "-");
            SurveyDefinitions<IW4::AssetComWorld, IW4::AssetLightDef, IW4::AssetImage>(
                "iw4", map, *zone, dependencies4, world.draw.lightmapCount, world.draw.lightmaps, *resources4);
        }
    }
}

namespace
{
    bool SamplesProbe(const unsigned* program, const unsigned size)
    {
        const std::string_view bytes(reinterpret_cast<const char*>(program), static_cast<std::size_t>(size) * 4u);
        return bytes.find("reflectionProbeSampler") != std::string_view::npos;
    }

    void DumpShader(const fs::path& directory, const std::string& name, const unsigned* program, const unsigned size)
    {
        std::ofstream out(directory / (name + ".bin"), std::ios::binary);
        out.write(reinterpret_cast<const char*>(program), static_cast<std::streamsize>(size) * 4);
    }

    std::vector<fs::path> ZoneFiles(const fs::path& directory)
    {
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            if (entry.path().extension() == ".ff" && !entry.path().stem().string().ends_with("_load"))
                files.emplace_back(entry.path());
        }
        std::ranges::sort(files);
        return files;
    }
} // namespace

TEST_CASE("Stock probe shaders", "[.stock][survey][world][lighting][probe]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const auto* directory = std::getenv("OAT_SURVEY_SHADER_DIR");
    if (!directory)
        SKIP("OAT_SURVEY_SHADER_DIR must be set");
    fs::create_directories(fs::path(directory) / "iw3");
    fs::create_directories(fs::path(directory) / "iw4");

    std::set<std::string> seen4;
    std::set<std::string> techsets4;
    unsigned customPasses = 0, codePasses = 0;
    std::string codeNames;
    for (const auto& file : ZoneFiles(fs::path(root4) / "zone" / "english"))
    {
        const auto zone = LoadStockZone(file.parent_path(), file.stem().string());
        if (!zone)
            continue;
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetTechniqueSet>())
        {
            if (asset->IsReference() || !techsets4.emplace(asset->m_name).second)
                continue;
            for (const auto* technique : asset->Asset()->techniques)
            {
                if (!technique)
                    continue;
                for (auto p = 0u; p < technique->passCount; p++)
                {
                    const auto& pass = technique->passArray[p];
                    if (pass.customSamplerFlags & 1)
                        customPasses++;
                    const auto count = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
                    for (auto a = 0u; a < count; a++)
                    {
                        if (pass.args && pass.args[a].type == 4 && pass.args[a].u.codeSampler == 25)
                        {
                            codePasses++;
                            if (codeNames.size() < 400)
                                codeNames += std::format("{}/{} ", asset->m_name, technique->name ? technique->name : "");
                        }
                    }
                }
            }
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetPixelShader>())
        {
            const auto* shader = asset->Asset();
            if (asset->IsReference() || !shader->name || !shader->prog.loadDef.program || seen4.contains(shader->name))
                continue;
            if (!SamplesProbe(shader->prog.loadDef.program, shader->prog.loadDef.programSize))
                continue;
            seen4.emplace(shader->name);
            DumpShader(fs::path(directory) / "iw4", shader->name, shader->prog.loadDef.program, shader->prog.loadDef.programSize);
            std::cout << std::format("PROBESHADER\tiw4\t{}\t{}\t{}\n", file.stem().string(), shader->name, shader->prog.loadDef.programSize);
        }
    }

    std::cout << std::format("PROBEBINDING\tiw4\tcustom {}\tcode {}\tcode names {}\n", customPasses, codePasses, codeNames);

    std::set<std::string> seen3;
    for (const auto& file : ZoneFiles(fs::path(root3) / "zone" / "english"))
    {
        const auto zone = LoadStockZone(file.parent_path(), file.stem().string());
        if (!zone)
            continue;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetTechniqueSet>())
        {
            if (asset->IsReference())
                continue;
            for (const auto* technique : asset->Asset()->techniques)
            {
                if (!technique)
                    continue;
                for (auto p = 0u; p < technique->passCount; p++)
                {
                    const auto* shader = technique->passArray[p].pixelShader;
                    if (!shader || !shader->name || !shader->prog.loadDef.program || seen3.contains(shader->name))
                        continue;
                    if (!SamplesProbe(shader->prog.loadDef.program, shader->prog.loadDef.programSize))
                        continue;
                    seen3.emplace(shader->name);
                    DumpShader(fs::path(directory) / "iw3", shader->name, shader->prog.loadDef.program, shader->prog.loadDef.programSize);
                    std::cout << std::format("PROBESHADER\tiw3\t{}\t{}\t{}\n", file.stem().string(), shader->name, shader->prog.loadDef.programSize);
                }
            }
        }
    }
    std::cout << std::format("PROBESHADERS\tiw3 {}\tiw4 {}\n", seen3.size(), seen4.size());
}
