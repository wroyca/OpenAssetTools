#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/LightingTransfer.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW3ToIW4/World/ReflectionProbeConverterIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "Porting/AssetConverter.h"
#include "Porting/AssetPorter.h"
#include "Porting/AssetRole.h"
#include "PortingTestUtils.h"
#include "SearchPath/MockSearchPath.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace porting_test;
using namespace image_test;
using porting::iw3_iw4::ProbeRole;
using porting::iw3_to_iw4::ReflectionProbeRole;

namespace
{
    constexpr auto PROBE_SIZE = 8u;
    constexpr auto QUANTIZATION = 0.5 / 255.0;
    constexpr auto EPSILON = 1e-9;

    using TexelFunction = std::function<std::array<std::uint8_t, 4>(unsigned face, unsigned level, unsigned x, unsigned y)>;

    unsigned LevelCount(const unsigned size, const bool mipMaps)
    {
        auto count = 1u;
        for (auto level = size; mipMaps && level > 1u; level /= 2u)
            count++;
        return count;
    }

    std::vector<std::uint8_t> FaceMajorPixels(const unsigned size, const bool mipMaps, const TexelFunction& texel)
    {
        std::vector<std::uint8_t> pixels;
        for (auto face = 0u; face < 6u; face++)
        {
            for (auto level = 0u; level < LevelCount(size, mipMaps); level++)
            {
                const auto levelSize = std::max(1u, size >> level);
                for (auto y = 0u; y < levelSize; y++)
                {
                    for (auto x = 0u; x < levelSize; x++)
                    {
                        const auto value = texel(face, level, x, y);
                        pixels.insert(pixels.end(), value.begin(), value.end());
                    }
                }
            }
        }
        return pixels;
    }

    TexelFunction UniformAlpha(const std::uint8_t alpha)
    {
        return [alpha](const unsigned face, const unsigned level, const unsigned x, const unsigned y) -> std::array<std::uint8_t, 4>
        {
            const auto base = static_cast<unsigned>((face * 43u + level * 17u + x * 29u + y * 61u) % 256u);
            return {static_cast<std::uint8_t>(base), static_cast<std::uint8_t>(255u - base), static_cast<std::uint8_t>((x + y) % 2u ? 255u : 0u), alpha};
        };
    }

    TexelFunction CorrelatedAlpha()
    {
        return [](const unsigned face, const unsigned, const unsigned x, const unsigned) -> std::array<std::uint8_t, 4>
        {
            const auto bright = (x + face) % 2u == 0u;
            return {static_cast<std::uint8_t>(bright ? 255u : 10u),
                    static_cast<std::uint8_t>(bright ? 255u : 10u),
                    128u,
                    static_cast<std::uint8_t>(bright ? 255u : 10u)};
        };
    }

    XAssetInfoGeneric* AddProbe(Zone& zone, const std::string& name, const std::vector<std::uint8_t>& pixels, const bool mipMaps, const int category = 1)
    {
        ImageSpec spec;
        spec.m_map_type = MAP_CUBE;
        spec.m_width = PROBE_SIZE;
        spec.m_height = PROBE_SIZE;
        spec.m_mip_maps = mipMaps;
        spec.m_semantic = 1;
        spec.m_category = category;
        spec.m_unit = pixels;
        return AddIW3Image(zone, name, spec);
    }

    double Iw3Decode(const ProbeRole role, const double r, const double a)
    {
        const auto value = r / 255.0 * (a / 255.0);
        return role == ProbeRole::WATER ? std::min(1.0, 4.0 * value) : value;
    }

    double Iw4Decode(const double r)
    {
        return r / 255.0;
    }

    struct ProbeErrors
    {
        double m_texel = 0.0;
        double m_filtered = 0.0;
        unsigned m_exact = 0u;
        unsigned m_total = 0u;
    };

    ProbeErrors CompareProbes(const ProbeRole role, const std::vector<std::uint8_t>& source, const std::uint8_t* destination, const bool mipMaps)
    {
        ProbeErrors errors;
        auto offset = 0uz;
        for (auto face = 0u; face < 6u; face++)
        {
            for (auto level = 0u; level < LevelCount(PROBE_SIZE, mipMaps); level++)
            {
                const auto size = std::max(1u, PROBE_SIZE >> level);
                const auto at = [&](const unsigned x, const unsigned y)
                {
                    return offset + (static_cast<std::size_t>(y) * size + x) * 4u;
                };
                for (auto y = 0u; y < size; y++)
                {
                    for (auto x = 0u; x < size; x++)
                    {
                        const auto i = at(x, y);
                        CHECK(destination[i + 3] == 255u);
                        for (auto c = 0u; c < 3u; c++)
                        {
                            const auto difference = std::fabs(Iw3Decode(role, source[i + c], source[i + 3]) - Iw4Decode(destination[i + c]));
                            errors.m_texel = std::max(errors.m_texel, difference);
                            errors.m_exact += difference < EPSILON ? 1u : 0u;
                            errors.m_total++;
                            if (x + 1u < size)
                            {
                                const auto j = at(x + 1u, y);
                                const auto iw3 = Iw3Decode(role, (source[i + c] + source[j + c]) / 2.0, (source[i + 3] + source[j + 3]) / 2.0);
                                const auto iw4 = (Iw4Decode(destination[i + c]) + Iw4Decode(destination[j + c])) / 2.0;
                                errors.m_filtered = std::max(errors.m_filtered, std::fabs(iw3 - iw4));
                            }
                        }
                    }
                }
                offset += static_cast<std::size_t>(size) * size * 4u;
            }
        }
        return errors;
    }

    const IW4::GfxImage& LoadedImage(const Zone& zone, const std::string& name)
    {
        const auto* asset = zone.m_pools.GetAsset<IW4::AssetImage>(name);
        REQUIRE(asset);
        return *asset->Asset();
    }

    TEST_CASE("IW3 reflection probes port to IW4 with their decoded values in each role", "[porting][iw3][iw4][lighting][probe]")
    {
        const auto [role, alpha, mipMaps] = GENERATE(table<ProbeRole, std::uint8_t, bool>({
            {ProbeRole::LIT,   255u, true },
            {ProbeRole::LIT,   128u, true },
            {ProbeRole::LIT,   37u,  false},
            {ProbeRole::WATER, 63u,  true },
            {ProbeRole::WATER, 20u,  false},
        }));
        CAPTURE(static_cast<int>(role), alpha, mipMaps);
        const auto pixels = FaceMajorPixels(PROBE_SIZE, mipMaps, UniformAlpha(alpha));

        Destination destination(GameId::IW4, "ProbeIW4");
        std::string name;
        {
            auto source = CreateSourceZone(GameId::IW3, "ProbeIW3");
            AddProbe(*source, "*reflection_probe1", pixels, mipMaps);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto ported = porter.PortRole("*reflection_probe1", ReflectionProbeRole(role));
            if (!ported)
                FAIL(ported.error());
            name = (*ported)->m_name;
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& image = LoadedImage(*loaded, name);
        CHECK(name.starts_with("porting_iw3_"));
        CHECK(image.mapType == MAP_CUBE);
        CHECK(image.width == PROBE_SIZE);
        CHECK(image.height == PROBE_SIZE);
        CHECK(image.semantic == 1);
        CHECK(!image.useSrgbReads);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->format == oat::D3DFMT_A8R8G8B8);
        CHECK(image.texture.loadDef->flags == (0x10000 | (mipMaps ? 0 : 2)));
        REQUIRE(image.texture.loadDef->resourceSize == static_cast<int>(pixels.size()));

        const auto errors = CompareProbes(role, pixels, reinterpret_cast<const std::uint8_t*>(image.texture.loadDef->data), mipMaps);
        INFO(std::format(
            "exact {} of {} channels, texel error {:.6f}, filtered error {:.6f}", errors.m_exact, errors.m_total, errors.m_texel, errors.m_filtered));
        CHECK(errors.m_texel <= QUANTIZATION + EPSILON);
        CHECK(errors.m_filtered <= QUANTIZATION + EPSILON);
        if (alpha == 255u && role == ProbeRole::LIT)
            CHECK(errors.m_exact == errors.m_total);
    }

    TEST_CASE("IW3 water probes saturate where IW3 saturates them", "[porting][iw3][iw4][lighting][probe]")
    {
        const auto pixels = FaceMajorPixels(PROBE_SIZE,
                                            true,
                                            [](const unsigned face, const unsigned level, const unsigned x, const unsigned y) -> std::array<std::uint8_t, 4>
                                            {
                                                return {static_cast<std::uint8_t>(64u + (face * 31u + level + x + y) % 192u), 255u, 64u, 255u};
                                            });
        Destination destination(GameId::IW4, "WaterProbeIW4");
        std::string name;
        {
            auto source = CreateSourceZone(GameId::IW3, "WaterProbeIW3");
            AddProbe(*source, "*reflection_probe2", pixels, true);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto ported = porter.PortRole("*reflection_probe2", ReflectionProbeRole(ProbeRole::WATER));
            if (!ported)
                FAIL(ported.error());
            name = (*ported)->m_name;
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& image = LoadedImage(*loaded, name);
        REQUIRE(image.texture.loadDef);
        const auto* data = reinterpret_cast<const std::uint8_t*>(image.texture.loadDef->data);
        for (auto i = 0uz; i < pixels.size(); i += 4u)
        {
            CHECK(data[i] == 255u);
            CHECK(data[i + 1] == 255u);
            CHECK(data[i + 2] == 255u);
        }
        const auto errors = CompareProbes(ProbeRole::WATER, pixels, data, true);
        CHECK(errors.m_exact == errors.m_total);
        CHECK(errors.m_filtered < EPSILON);
    }

    TEST_CASE("IW3 reflection probes keep their faces and mip levels apart", "[porting][iw3][iw4][lighting][probe]")
    {
        const auto pixels = FaceMajorPixels(
            PROBE_SIZE,
            true,
            [](const unsigned face, const unsigned level, const unsigned, const unsigned) -> std::array<std::uint8_t, 4>
            {
                return {static_cast<std::uint8_t>(face * 40u), static_cast<std::uint8_t>(level * 60u), static_cast<std::uint8_t>(face * 40u + level), 255u};
            });
        Destination destination(GameId::IW4, "ProbeFacesIW4");
        std::string name;
        {
            auto source = CreateSourceZone(GameId::IW3, "ProbeFacesIW3");
            AddProbe(*source, "*reflection_probe3", pixels, true);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto ported = porter.PortRole("*reflection_probe3", ReflectionProbeRole(ProbeRole::LIT));
            if (!ported)
                FAIL(ported.error());
            name = (*ported)->m_name;
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& image = LoadedImage(*loaded, name);
        REQUIRE(image.texture.loadDef);
        const auto* data = reinterpret_cast<const std::uint8_t*>(image.texture.loadDef->data);
        auto offset = 0uz;
        for (auto face = 0u; face < 6u; face++)
        {
            for (auto level = 0u; level < LevelCount(PROBE_SIZE, true); level++)
            {
                CAPTURE(face, level);
                CHECK(data[offset] == face * 40u);
                CHECK(data[offset + 1] == level * 60u);
                CHECK(data[offset + 2] == face * 40u + level);
                const auto size = std::max(1u, PROBE_SIZE >> level);
                offset += static_cast<std::size_t>(size) * size * 4u;
            }
        }
    }

    TEST_CASE("Reflection probe roles share images within a role and stay apart across roles", "[porting][iw3][iw4][lighting][probe]")
    {
        const auto pixels = FaceMajorPixels(PROBE_SIZE, true, UniformAlpha(40u));
        Destination destination(GameId::IW4, "ProbeRolesIW4");
        std::string lit, water, plain;
        {
            auto source = CreateSourceZone(GameId::IW3, "ProbeRolesIW3");
            AddProbe(*source, "*reflection_probe4", pixels, true);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto first = porter.PortRole("*reflection_probe4", ReflectionProbeRole(ProbeRole::LIT));
            const auto second = porter.PortRole("*reflection_probe4", ReflectionProbeRole(ProbeRole::LIT));
            const auto third = porter.PortRole("*reflection_probe4", ReflectionProbeRole(ProbeRole::WATER));
            const auto image = porter.Port<IW3::AssetImage>("*reflection_probe4");
            REQUIRE(first);
            REQUIRE(second);
            REQUIRE(third);
            REQUIRE(image);
            CHECK(*first == *second);
            CHECK(*first != *third);
            lit = (*first)->m_name;
            water = (*third)->m_name;
            plain = (*image)->m_name;
            porter.Complete();
        }

        CHECK(lit != water);
        CHECK(lit != plain);
        CHECK(water != plain);
        CHECK(plain == "*reflection_probe4");

        const auto loaded = WriteAndLoad(destination);
        const auto& litImage = LoadedImage(*loaded, lit);
        const auto& waterImage = LoadedImage(*loaded, water);
        const auto& plainImage = LoadedImage(*loaded, plain);
        REQUIRE(plainImage.texture.loadDef);
        CHECK(std::memcmp(plainImage.texture.loadDef->data, pixels.data(), pixels.size()) == 0);
        REQUIRE(litImage.texture.loadDef);
        REQUIRE(waterImage.texture.loadDef);
        CHECK(std::memcmp(litImage.texture.loadDef->data, waterImage.texture.loadDef->data, pixels.size()) != 0);
        CHECK(CompareProbes(ProbeRole::LIT, pixels, reinterpret_cast<const std::uint8_t*>(litImage.texture.loadDef->data), true).m_texel
              <= QUANTIZATION + EPSILON);
        CHECK(CompareProbes(ProbeRole::WATER, pixels, reinterpret_cast<const std::uint8_t*>(waterImage.texture.loadDef->data), true).m_texel
              <= QUANTIZATION + EPSILON);
    }

    std::vector<std::uint8_t> ProbeIwi(const bool mipMaps, const TexelFunction& texel)
    {
        auto texture = image::Texture::CreateForType(image::TextureType::T_CUBE, IwiTextureFormat(oat::D3DFMT_A8R8G8B8), PROBE_SIZE, PROBE_SIZE, 1, mipMaps);
        texture->Allocate();
        for (auto level = 0u; level < LevelCount(PROBE_SIZE, mipMaps); level++)
        {
            const auto size = std::max(1u, PROBE_SIZE >> level);
            for (auto face = 0u; face < 6u; face++)
            {
                auto* buffer = texture->GetBufferForMipLevel(static_cast<int>(level), static_cast<int>(face));
                for (auto y = 0u; y < size; y++)
                {
                    for (auto x = 0u; x < size; x++)
                    {
                        const auto value = texel(face, level, x, y);
                        std::memcpy(buffer + (static_cast<std::size_t>(y) * size + x) * 4u, value.data(), 4u);
                    }
                }
            }
        }
        std::ostringstream stream;
        image::iwi6::IwiWriter().DumpImage(stream, texture.get(), image::CommonIwiMetaData{});
        const auto data = stream.str();
        return {data.begin(), data.end()};
    }

    TEST_CASE("IW3 reflection probes with pixels in an IWI port to IW4 with converted pixels in the destination iwd",
              "[porting][iw3][iw4][lighting][probe][iwi]")
    {
        const auto role = GENERATE(ProbeRole::LIT, ProbeRole::WATER);
        const auto texel = UniformAlpha(50u);
        const auto pixels = FaceMajorPixels(PROBE_SIZE, true, texel);
        Destination destination(GameId::IW4, "ProbeIwdIW4", true);
        std::string name;
        {
            auto source = CreateSourceZone(GameId::IW3, "ProbeIwdIW3");
            auto spec = ExternalSpec(MAP_CUBE, oat::D3DFMT_A8R8G8B8, PROBE_SIZE, PROBE_SIZE, 1, true);
            spec.m_semantic = 1;
            spec.m_category = 1;
            AddIW3Image(*source, "*reflection_probe5", spec);
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/_reflection_probe5.iwi", AsString(ProbeIwi(true, texel)));
            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources.get()), destination.m_context);
            const auto ported = porter.PortRole("*reflection_probe5", ReflectionProbeRole(role));
            if (!ported)
                FAIL(ported.error());
            name = (*ported)->m_name;
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& image = LoadedImage(*loaded, name);
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->resourceSize == 0);
        CHECK(image.cardMemory.platform[0] == static_cast<int>(pixels.size()));

        const auto iwd = LoadWrittenIwd(destination);
        const auto data = ReadAll(*iwd, std::format("images/{}.iwi", name));
        std::istringstream stream(AsString(data));
        const auto iwi = image::LoadIwi(stream);
        REQUIRE(iwi);
        const auto& texture = *iwi->m_texture;
        CHECK(texture.GetFaceCount() == 6);
        std::vector<std::uint8_t> converted;
        for (auto face = 0; face < 6; face++)
        {
            for (auto level = 0u; level < LevelCount(PROBE_SIZE, true); level++)
            {
                const auto* buffer = texture.GetBufferForMipLevel(static_cast<int>(level), face);
                converted.insert(converted.end(), buffer, buffer + texture.GetSizeOfMipLevel(static_cast<int>(level)));
            }
        }
        REQUIRE(converted.size() == pixels.size());
        const auto errors = CompareProbes(role, pixels, converted.data(), true);
        CHECK(errors.m_texel <= QUANTIZATION + EPSILON);
        CHECK(errors.m_filtered <= QUANTIZATION + EPSILON);
    }

    std::string ProbeRefusal(const std::function<void(Zone&)>& add, const ProbeRole role = ProbeRole::LIT)
    {
        Destination destination(GameId::IW4, "ProbeRefusedIW4");
        auto source = CreateSourceZone(GameId::IW3, "ProbeRefusedIW3");
        add(*source);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto result = porter.PortRole("probe", ReflectionProbeRole(role));
        REQUIRE(!result);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
        return result.error();
    }

    TEST_CASE("IW3 reflection probes that IW4 can't reproduce are refused", "[porting][iw3][iw4][lighting][probe]")
    {
        SECTION("filtering between texels of different multipliers")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    AddProbe(zone, "probe", FaceMajorPixels(PROBE_SIZE, true, CorrelatedAlpha()), true);
                });
            CHECK(error.find("decodes IW3 probes after filtering") != std::string::npos);
        }

        SECTION("water saturation that filtering would undo")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    AddProbe(zone,
                             "probe",
                             FaceMajorPixels(PROBE_SIZE,
                                             false,
                                             [](const unsigned, const unsigned, const unsigned x, const unsigned) -> std::array<std::uint8_t, 4>
                                             {
                                                 return {static_cast<std::uint8_t>(x % 2u ? 255u : 0u), 0u, 0u, 255u};
                                             }),
                             false);
                },
                ProbeRole::WATER);
            CHECK(error.find("decodes IW3 probes after filtering") != std::string::npos);
        }

        SECTION("a compressed format")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    ImageSpec spec;
                    spec.m_map_type = MAP_CUBE;
                    spec.m_format = oat::D3DFMT_DXT1;
                    spec.m_width = PROBE_SIZE;
                    spec.m_height = PROBE_SIZE;
                    AddIW3Image(zone, "probe", spec);
                });
            CHECK(error.find("is not A8R8G8B8") != std::string::npos);
        }

        SECTION("a 2D image")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    AddIW3Image(zone, "probe", ImageSpec{});
                });
            CHECK(error.find("is not a cube") != std::string::npos);
        }

        SECTION("pixel data of the wrong size")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    auto* asset = AddProbe(zone, "probe", FaceMajorPixels(PROBE_SIZE, true, UniformAlpha(255u)), true);
                    static_cast<IW3::GfxImage*>(asset->m_ptr)->texture.loadDef->resourceSize -= 4u;
                });
            CHECK(error.find("bytes its description needs") != std::string::npos);
        }

        SECTION("non-square faces")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    auto* asset = AddProbe(zone, "probe", FaceMajorPixels(PROBE_SIZE, true, UniformAlpha(255u)), true);
                    auto& image = *static_cast<IW3::GfxImage*>(asset->m_ptr);
                    image.height = PROBE_SIZE / 2u;
                    image.texture.loadDef->dimensions[1] = PROBE_SIZE / 2u;
                });
            CHECK(error.find("square cube faces") != std::string::npos);
        }

        SECTION("pixels the engine makes")
        {
            const auto error = ProbeRefusal(
                [](Zone& zone)
                {
                    auto spec = ExternalSpec(MAP_CUBE, oat::D3DFMT_A8R8G8B8, PROBE_SIZE, PROBE_SIZE, 1, true);
                    spec.m_category = 5;
                    AddIW3Image(zone, "probe", spec);
                });
            CHECK(error.find("made by the engine") != std::string::npos);
        }
    }

    TEST_CASE("Probe channel conversion rounds to the nearest IW4 step", "[porting][iw3][iw4][lighting][probe]")
    {
        auto maxError = 0.0;
        auto maxWaterError = 0.0;
        auto exact = 0u;
        for (auto c = 0u; c < 256u; c++)
        {
            for (auto a = 0u; a < 256u; a++)
            {
                const auto lit = porting::iw3_iw4::ProbeChannel(ProbeRole::LIT, static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(a));
                const auto water = porting::iw3_iw4::ProbeChannel(ProbeRole::WATER, static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(a));
                const auto litError = std::fabs(Iw3Decode(ProbeRole::LIT, c, a) - Iw4Decode(lit));
                maxError = std::max(maxError, litError);
                maxWaterError = std::max(maxWaterError, std::fabs(Iw3Decode(ProbeRole::WATER, c, a) - Iw4Decode(water)));
                exact += litError < EPSILON ? 1u : 0u;
            }
        }
        INFO(std::format("lit {:.6f} water {:.6f} exact {}", maxError, maxWaterError, exact));
        CHECK(maxError <= QUANTIZATION + EPSILON);
        CHECK(maxWaterError <= QUANTIZATION + EPSILON);
        CHECK(porting::iw3_iw4::ProbeChannel(ProbeRole::LIT, 255u, 255u) == 255u);
        CHECK(porting::iw3_iw4::ProbeChannel(ProbeRole::LIT, 0u, 255u) == 0u);
        CHECK(porting::iw3_iw4::ProbeChannel(ProbeRole::WATER, 255u, 64u) == 255u);
        CHECK(porting::iw3_iw4::ProbeChannel(ProbeRole::WATER, 255u, 63u) == 252u);
    }

    ImageSpec LightmapSpec(const int format, const unsigned width, const unsigned height, const unsigned seed)
    {
        ImageSpec spec;
        spec.m_format = format;
        spec.m_width = width;
        spec.m_height = height;
        spec.m_mip_maps = false;
        spec.m_semantic = 1;
        spec.m_category = 2;
        spec.m_seed = seed;
        return spec;
    }

    TEST_CASE("IW3 lightmap pages port to IW4 unchanged and shared", "[porting][iw3][iw4][lighting][lightmap]")
    {
        const auto primarySpec = LightmapSpec(oat::D3DFMT_L8, 64, 64, 3);
        const auto secondarySpec = LightmapSpec(oat::D3DFMT_A8R8G8B8, 32, 64, 5);
        Destination destination(GameId::IW4, "LightmapIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "LightmapIW3");
            AddIW3Image(*source, "*lightmap0_primary", primarySpec);
            AddIW3Image(*source, "*lightmap0_secondary", secondarySpec);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto primary = porter.Port<IW3::AssetImage>("*lightmap0_primary");
            const auto secondary = porter.Port<IW3::AssetImage>("*lightmap0_secondary");
            const auto again = porter.Port<IW3::AssetImage>("*lightmap0_secondary");
            REQUIRE(primary);
            REQUIRE(secondary);
            REQUIRE(again);
            CHECK(*secondary == *again);
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        for (const auto& [name, spec] : {
                 std::pair{"*lightmap0_primary",   primarySpec  },
                 std::pair{"*lightmap0_secondary", secondarySpec}
        })
        {
            CAPTURE(name);
            const auto& image = LoadedImage(*loaded, name);
            CheckIW4Image(image, spec);
            const auto expected = MakePixels(spec);
            REQUIRE(image.texture.loadDef->resourceSize == static_cast<int>(expected.size()));
            CHECK(std::memcmp(image.texture.loadDef->data, expected.data(), expected.size()) == 0);
        }
    }

    struct Falloff
    {
        int m_start;
        std::vector<std::uint8_t> m_values;
    };

    std::vector<std::uint8_t> AttenuationPage(const unsigned width, const std::vector<Falloff>& falloffs)
    {
        std::vector<std::uint8_t> page(static_cast<std::size_t>(width) * 4u * 4u, 77u);
        const auto set = [&page](const int x, const std::uint8_t value)
        {
            for (auto c = 0u; c < 3u; c++)
                page[static_cast<std::size_t>(x) * 4u + c] = value;
        };
        for (const auto& falloff : falloffs)
        {
            set(falloff.m_start - 1, falloff.m_values.front());
            for (auto i = 0uz; i < falloff.m_values.size(); i++)
                set(falloff.m_start + static_cast<int>(i), falloff.m_values[i]);
            set(falloff.m_start + static_cast<int>(falloff.m_values.size()), falloff.m_values.back());
        }
        return page;
    }

    double SampleRow(const std::uint8_t* page, const unsigned width, const double u, const unsigned channel)
    {
        const auto x = u * width - 0.5;
        const auto x0 = static_cast<int>(std::floor(x));
        const auto f = x - x0;
        const auto at = [&](const int i)
        {
            return static_cast<double>(page[static_cast<std::size_t>(std::clamp(i, 0, static_cast<int>(width) - 1)) * 4u + channel]);
        };
        return at(x0) + (at(x0 + 1) - at(x0)) * f;
    }

    double SampleFalloff(const std::vector<std::uint8_t>& values, const double d)
    {
        const auto x = d * static_cast<double>(values.size()) - 0.5;
        const auto x0 = static_cast<int>(std::floor(x));
        const auto f = x - x0;
        const auto at = [&](const int i)
        {
            return static_cast<double>(values[static_cast<std::size_t>(std::clamp(i, 0, static_cast<int>(values.size()) - 1))]);
        };
        return at(x0) + (at(x0 + 1) - at(x0)) * f;
    }

    TEST_CASE("Attenuation regions stay addressable after IW3 lightmaps port to IW4", "[porting][iw3][iw4][lighting][lightmap][attenuation]")
    {
        const std::vector<Falloff> falloffs{
            {1,  {255, 224, 192, 160, 128, 96, 64, 32, 16, 8, 4, 2, 1, 0, 0, 0}         },
            {19, {0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255}       },
            {37, {10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160}},
        };
        constexpr auto width = 64u;
        auto spec = LightmapSpec(oat::D3DFMT_A8R8G8B8, width, 4, 1);
        spec.m_unit = AttenuationPage(width, falloffs);
        Destination destination(GameId::IW4, "AttenuationIW4");
        {
            auto source = CreateSourceZone(GameId::IW3, "AttenuationIW3");
            AddIW3Image(*source, "*lightmap0_secondary", spec);
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            REQUIRE(porter.Port<IW3::AssetImage>("*lightmap0_secondary"));
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& image = LoadedImage(*loaded, "*lightmap0_secondary");
        REQUIRE(image.texture.loadDef);
        const auto* converted = reinterpret_cast<const std::uint8_t*>(image.texture.loadDef->data);
        CHECK(std::memcmp(converted, spec.m_unit.data(), spec.m_unit.size()) == 0);

        for (const auto& falloff : falloffs)
        {
            const auto falloffWidth = static_cast<unsigned>(falloff.m_values.size());
            for (auto step = 0u; step <= 4u * falloffWidth; step++)
            {
                const auto d = step / (4.0 * falloffWidth);
                CAPTURE(falloff.m_start, d);
                const auto u =
                    porting::iw3_iw4::LightmapLookupCoordinate(falloff.m_start, falloffWidth, d) * porting::iw3_iw4::LIGHTMAP_LOOKUP_ROW_WIDTH / width;
                for (auto c = 0u; c < 3u; c++)
                {
                    const auto iw3 = SampleRow(spec.m_unit.data(), width, u, c);
                    const auto iw4 = SampleRow(converted, width, u, c);
                    CHECK(iw3 == iw4);
                    CHECK(std::fabs(iw4 - SampleFalloff(falloff.m_values, d)) < EPSILON);
                }
            }
        }
    }

    TEST_CASE("Lightmap lookup coordinates place falloff texels on the attenuation row", "[porting][iw3][iw4][lighting][attenuation]")
    {
        for (const auto start : {1, 35, 69, 477})
        {
            for (auto i = 0u; i < 32u; i++)
            {
                const auto u = porting::iw3_iw4::LightmapLookupCoordinate(start, 32u, (i + 0.5) / 32.0);
                CHECK(std::fabs(u * 512.0 - 0.5 - (start + i)) < EPSILON);
                CHECK(std::fabs(u * 1024.0 - 0.5 - (2.0 * (start + i) + 0.5)) < EPSILON);
            }
            CHECK(std::fabs(porting::iw3_iw4::LightmapLookupCoordinate(start, 32u, 0.0) * 512.0 - start) < EPSILON);
            CHECK(std::fabs(porting::iw3_iw4::LightmapLookupCoordinate(start, 32u, 1.0) * 512.0 - (start + 32)) < EPSILON);
        }
    }

    struct GridRow
    {
        unsigned m_col_start;
        unsigned m_col_count;
        unsigned m_z_start;
        unsigned m_z_count;
        std::vector<std::array<unsigned, 3>> m_runs;
    };

    struct GridFixture
    {
        std::array<std::uint16_t, 3> m_mins{10, 20, 5};
        std::array<std::uint16_t, 3> m_maxs{13, 24, 400};
        unsigned m_row_axis = 0u;
        unsigned m_col_axis = 1u;
        std::vector<std::optional<GridRow>> m_rows;
        std::vector<std::uint16_t> m_row_starts;
        std::vector<std::uint8_t> m_raw;
        std::vector<IW3::GfxLightGridEntry> m_entries;
        std::vector<IW3::GfxLightGridColors> m_colors;
        bool m_regions = false;
        unsigned m_sun = 1u;
    };

    void Put16(std::vector<std::uint8_t>& data, const unsigned value)
    {
        data.emplace_back(static_cast<std::uint8_t>(value));
        data.emplace_back(static_cast<std::uint8_t>(value >> 8u));
    }

    GridFixture MakeGrid()
    {
        GridFixture fixture;
        fixture.m_rows = {
            GridRow{20, 5, 5, 3,   {{5, 3, 0}}                          },
            std::nullopt,
            GridRow{21, 3, 6, 4,   {{1, 2, 1}, {1, 0, 0}, {1, 4, 0}}    },
            GridRow{20, 4, 5, 396, {{1, 3, 300}, {1, 0, 0}, {2, 2, 394}}},
        };
        auto entry = 0u;
        for (const auto& row : fixture.m_rows)
        {
            if (!row)
            {
                fixture.m_row_starts.emplace_back(0xFFFFu);
                continue;
            }
            fixture.m_row_starts.emplace_back(static_cast<std::uint16_t>(fixture.m_raw.size() / 4u));
            Put16(fixture.m_raw, row->m_col_start);
            Put16(fixture.m_raw, row->m_col_count);
            Put16(fixture.m_raw, row->m_z_start);
            Put16(fixture.m_raw, row->m_z_count);
            Put16(fixture.m_raw, entry);
            Put16(fixture.m_raw, entry >> 16u);
            for (const auto& [count, height, zRun] : row->m_runs)
            {
                fixture.m_raw.emplace_back(static_cast<std::uint8_t>(count));
                fixture.m_raw.emplace_back(static_cast<std::uint8_t>(height));
                if (height > 0u)
                {
                    fixture.m_raw.emplace_back(static_cast<std::uint8_t>(zRun));
                    if (row->m_z_count > 0xFFu)
                        fixture.m_raw.emplace_back(static_cast<std::uint8_t>(zRun >> 8u));
                }
                entry += count * height;
            }
            while (fixture.m_raw.size() % 4u != 0u)
                fixture.m_raw.emplace_back(0u);
        }

        constexpr std::array<unsigned char, 5> lights{255u, 0u, 2u, 3u, 1u};
        for (auto i = 0u; i < entry; i++)
        {
            IW3::GfxLightGridEntry value{};
            value.colorsIndex = static_cast<std::uint16_t>((i * 5u) % 7u);
            value.primaryLightIndex = static_cast<char>(lights[i % lights.size()]);
            value.needsTrace = static_cast<char>((i * 37u) & 0xFFu);
            fixture.m_entries.emplace_back(value);
        }
        for (auto i = 0u; i < 7u; i++)
        {
            IW3::GfxLightGridColors colors{};
            for (auto j = 0u; j < 56u; j++)
            {
                for (auto c = 0u; c < 3u; c++)
                    colors.rgb[j][c] = static_cast<char>((i * 71u + j * 13u + c * 101u) & 0xFFu);
            }
            fixture.m_colors.emplace_back(colors);
        }
        return fixture;
    }

    IW3::GfxLightGrid GridOf(GridFixture& fixture)
    {
        IW3::GfxLightGrid grid{};
        grid.hasLightRegions = fixture.m_regions;
        grid.sunPrimaryLightIndex = fixture.m_sun;
        std::ranges::copy(fixture.m_mins, grid.mins);
        std::ranges::copy(fixture.m_maxs, grid.maxs);
        grid.rowAxis = fixture.m_row_axis;
        grid.colAxis = fixture.m_col_axis;
        grid.rowDataStart = fixture.m_row_starts.data();
        grid.rawRowDataSize = static_cast<unsigned>(fixture.m_raw.size());
        grid.rawRowData = reinterpret_cast<char*>(fixture.m_raw.data());
        grid.entryCount = static_cast<unsigned>(fixture.m_entries.size());
        grid.entries = fixture.m_entries.data();
        grid.colorCount = static_cast<unsigned>(fixture.m_colors.size());
        grid.colors = fixture.m_colors.data();
        return grid;
    }

    constexpr auto GRID_PRIMARY_LIGHTS = 4u;

    template<typename Grid_t> std::optional<unsigned> LookupEntry(const Grid_t& grid, const std::array<unsigned, 3>& position)
    {
        const auto rowIndex = static_cast<int>(position[grid.rowAxis]) - grid.mins[grid.rowAxis];
        if (rowIndex < 0 || rowIndex > grid.maxs[grid.rowAxis] - grid.mins[grid.rowAxis])
            return std::nullopt;
        const auto start = grid.rowDataStart[rowIndex];
        if (start == 0xFFFFu)
            return std::nullopt;
        const auto* row = reinterpret_cast<const std::uint8_t*>(grid.rawRowData) + start * 4u;
        const auto read16 = [](const std::uint8_t* p)
        {
            return static_cast<unsigned>(p[0] | (p[1] << 8u));
        };
        const auto colStart = read16(row);
        const auto colCount = read16(row + 2);
        const auto zStart = read16(row + 4);
        const auto zCount = read16(row + 6);
        auto base = read16(row + 8) | (read16(row + 10) << 16u);
        const auto column = position[grid.colAxis];
        if (column < colStart || column >= colStart + colCount)
            return std::nullopt;
        auto offset = column - colStart;
        const auto* run = row + 12;
        for (;;)
        {
            const auto count = static_cast<unsigned>(run[0]);
            const auto height = static_cast<unsigned>(run[1]);
            if (offset < count)
            {
                if (height == 0u)
                    return std::nullopt;
                const auto zRun = zCount > 0xFFu ? read16(run + 2) : static_cast<unsigned>(run[2]);
                const auto z = position[2] - zStart - zRun;
                if (position[2] < zStart + zRun || z >= height)
                    return std::nullopt;
                return base + height * offset + z;
            }
            offset -= count;
            base += height * count;
            run += height == 0u ? 2 : zCount > 0xFFu ? 4 : 3;
        }
    }

    unsigned Iw3PrimaryLight(const IW3::GfxLightGrid& grid, const unsigned char stored, const unsigned regionLight)
    {
        const auto light = stored == 255u ? grid.sunPrimaryLightIndex : stored;
        if (grid.hasLightRegions && light != grid.sunPrimaryLightIndex)
            return regionLight;
        return light;
    }

    unsigned Iw4PrimaryLight(const IW4::GfxLightGrid& grid, const unsigned char stored, const unsigned regionLight)
    {
        const auto light = stored >= 256u - grid.lastSunPrimaryLightIndex ? stored - 255u + grid.lastSunPrimaryLightIndex : static_cast<unsigned>(stored);
        if (grid.hasLightRegions && (light < 1u || light > grid.lastSunPrimaryLightIndex))
            return regionLight;
        return light;
    }

    struct GridSample
    {
        std::array<std::uint8_t, 168> m_colors{};
        std::array<std::optional<unsigned>, 8> m_lights;
        std::array<std::optional<unsigned>, 8> m_traces;
    };

    template<typename Grid_t, typename Light_t> GridSample SampleGrid(const Grid_t& grid, const std::array<int, 3>& point, const Light_t& primaryLight)
    {
        std::array<unsigned, 3> base{};
        std::array<unsigned, 3> fraction{};
        for (auto axis = 0u; axis < 3u; axis++)
        {
            const auto shift = axis == 2u ? porting::iw3_iw4::LIGHT_GRID_Z_SHIFT : porting::iw3_iw4::LIGHT_GRID_XY_SHIFT;
            const auto shifted = static_cast<unsigned>(point[axis] + porting::iw3_iw4::LIGHT_GRID_ORIGIN);
            base[axis] = shifted >> shift;
            fraction[axis] = (shifted & ((1u << shift) - 1u)) << (8u - shift);
        }

        GridSample sample;
        std::array<unsigned, 8> weights{};
        std::array<unsigned, 8> colors{};
        auto total = 0u;
        for (auto corner = 0u; corner < 8u; corner++)
        {
            const std::array<unsigned, 3> offset{(corner >> 2u) & 1u, (corner >> 1u) & 1u, corner & 1u};
            auto weight = 1u;
            std::array<unsigned, 3> position{};
            for (auto axis = 0u; axis < 3u; axis++)
            {
                position[axis] = base[axis] + offset[axis];
                weight *= offset[axis] ? fraction[axis] : 256u - fraction[axis];
            }
            weight >>= 16u;
            const auto entry = LookupEntry(grid, position);
            if (!entry || weight == 0u)
                continue;
            const auto& value = grid.entries[*entry];
            weights[corner] = weight;
            colors[corner] = value.colorsIndex;
            total += weight;
            sample.m_lights[corner] = primaryLight(static_cast<unsigned char>(value.primaryLightIndex));
            sample.m_traces[corner] = (static_cast<unsigned char>(value.needsTrace) >> corner) & 1u;
        }

        if (total == 0u)
        {
            std::memcpy(sample.m_colors.data(), grid.colors[grid.colorCount - 1u].rgb, sample.m_colors.size());
            return sample;
        }
        for (auto i = 0u; i < sample.m_colors.size(); i++)
        {
            auto sum = 0u;
            for (auto corner = 0u; corner < 8u; corner++)
            {
                if (weights[corner])
                    sum += weights[corner] * 256u / total * static_cast<unsigned char>(reinterpret_cast<const char*>(grid.colors[colors[corner]].rgb)[i]);
            }
            sample.m_colors[i] = static_cast<std::uint8_t>(std::min(255u, (sum + 127u) >> 8u));
        }
        return sample;
    }

    int WorldCoordinate(const unsigned cell, const unsigned shift, const unsigned fraction)
    {
        return static_cast<int>((cell << shift) + fraction) - porting::iw3_iw4::LIGHT_GRID_ORIGIN;
    }

    TEST_CASE("IW3 light grids convert to IW4 grids that answer every lookup the same way", "[porting][iw3][iw4][lighting][lightgrid]")
    {
        const auto regions = GENERATE(false, true);
        CAPTURE(regions);
        auto fixture = MakeGrid();
        fixture.m_regions = regions;
        const auto source = GridOf(fixture);
        REQUIRE(!porting::iw3_iw4::CheckLightGrid(source, GRID_PRIMARY_LIGHTS));

        std::optional<IW4::GfxLightGrid> converted;
        auto memory = std::make_unique<MemoryManager>();
        {
            auto copy = MakeGrid();
            copy.m_regions = regions;
            const auto transient = GridOf(copy);
            auto result = porting::iw3_iw4::ConvertLightGrid(transient, GRID_PRIMARY_LIGHTS, *memory);
            if (!result)
                FAIL(result.error());
            converted = *result;
            std::ranges::fill(copy.m_raw, 0xCDu);
            std::ranges::fill(copy.m_row_starts, 0xCDCDu);
            std::memset(copy.m_entries.data(), 0xCD, copy.m_entries.size() * sizeof(IW3::GfxLightGridEntry));
            std::memset(copy.m_colors.data(), 0xCD, copy.m_colors.size() * sizeof(IW3::GfxLightGridColors));
        }

        const auto& grid = *converted;
        CHECK(grid.hasLightRegions == regions);
        CHECK(grid.lastSunPrimaryLightIndex == 1u);
        CHECK(grid.entryCount == source.entryCount);
        CHECK(grid.colorCount == source.colorCount);
        CHECK(grid.rawRowDataSize == source.rawRowDataSize);

        auto samples = 0u;
        auto exactCorners = 0u;
        auto fallbacks = 0u;
        for (auto x = 9u; x <= 14u; x++)
        {
            for (auto y = 19u; y <= 25u; y++)
            {
                for (const auto z : {4u, 5u, 6u, 8u, 9u, 304u, 305u, 307u, 399u, 400u})
                {
                    for (const auto fraction : {0u, 1u, 16u, 31u})
                    {
                        const std::array<int, 3> point{
                            WorldCoordinate(x, 5u, fraction), WorldCoordinate(y, 5u, (fraction * 7u) % 32u), WorldCoordinate(z, 6u, fraction * 2u)};
                        CAPTURE(x, y, z, fraction);
                        const auto iw3 = SampleGrid(source,
                                                    point,
                                                    [&source](const unsigned char stored)
                                                    {
                                                        return Iw3PrimaryLight(source, stored, 3u);
                                                    });
                        const auto iw4 = SampleGrid(grid,
                                                    point,
                                                    [&grid](const unsigned char stored)
                                                    {
                                                        return Iw4PrimaryLight(grid, stored, 3u);
                                                    });
                        CHECK(iw3.m_colors == iw4.m_colors);
                        CHECK(iw3.m_lights == iw4.m_lights);
                        CHECK(iw3.m_traces == iw4.m_traces);
                        samples++;
                        if (fraction == 0u && iw3.m_lights[0])
                        {
                            const auto entry = LookupEntry(source, {x, y, z});
                            REQUIRE(entry);
                            CHECK(std::memcmp(iw4.m_colors.data(), source.colors[source.entries[*entry].colorsIndex].rgb, iw4.m_colors.size()) == 0);
                            exactCorners++;
                        }
                        if (std::ranges::none_of(iw3.m_lights,
                                                 [](const auto& light)
                                                 {
                                                     return light.has_value();
                                                 }))
                            fallbacks++;
                    }
                }
            }
        }
        INFO(std::format("{} samples, {} on populated cell corners, {} outside every cell", samples, exactCorners, fallbacks));
        CHECK(exactCorners > 0u);
        CHECK(fallbacks > 0u);
    }

    TEST_CASE("Light grid row walks visit every populated column once", "[porting][iw3][iw4][lighting][lightgrid]")
    {
        auto fixture = MakeGrid();
        const auto grid = GridOf(fixture);
        std::vector<porting::iw3_iw4::LightGridColumn> columns;
        const auto error = porting::iw3_iw4::WalkLightGridRows(grid.rowAxis,
                                                               grid.colAxis,
                                                               grid.mins,
                                                               grid.maxs,
                                                               grid.rowDataStart,
                                                               std::span(fixture.m_raw),
                                                               [&columns](const porting::iw3_iw4::LightGridColumn& column)
                                                               {
                                                                   columns.emplace_back(column);
                                                               });
        REQUIRE(!error);
        auto samples = 0u;
        for (const auto& column : columns)
        {
            samples += column.m_height;
            for (auto z = 0u; z < column.m_height; z++)
            {
                std::array<unsigned, 3> position{};
                position[grid.rowAxis] = column.m_row;
                position[grid.colAxis] = column.m_column;
                position[2] = column.m_z_start + z;
                CHECK(LookupEntry(grid, position) == column.m_first_entry + z);
            }
        }
        CHECK(columns.size() == 5u + 2u + 3u);
        CHECK(samples == grid.entryCount);
    }

    std::string GridRefusal(const std::function<void(GridFixture&)>& change, const std::function<void(IW3::GfxLightGrid&)>& changeGrid = {})
    {
        auto fixture = MakeGrid();
        change(fixture);
        auto grid = GridOf(fixture);
        if (changeGrid)
            changeGrid(grid);
        MemoryManager memory;
        const auto result = porting::iw3_iw4::ConvertLightGrid(grid, GRID_PRIMARY_LIGHTS, memory);
        REQUIRE(!result);
        return result.error();
    }

    TEST_CASE("Malformed and unsupported IW3 light grids are refused", "[porting][iw3][iw4][lighting][lightgrid]")
    {
        const auto none = [](GridFixture&) {};
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_sun = 2u;
                  })
                  .find("its sun is primary light 2")
              != std::string::npos);
        CHECK(GridRefusal(none,
                          [](IW3::GfxLightGrid& grid)
                          {
                              grid.colAxis = grid.rowAxis;
                          })
                  .find("are not the two horizontal axes")
              != std::string::npos);
        CHECK(GridRefusal(none,
                          [](IW3::GfxLightGrid& grid)
                          {
                              grid.mins[2] = grid.maxs[2] + 1u;
                          })
                  .find("are empty")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_row_starts[0] = static_cast<std::uint16_t>(fixture.m_raw.size() / 4u);
                  })
                  .find("starts outside")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_raw[2] = 6u;
                  })
                  .find("covers columns")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_raw[14] = 1u;
                  })
                  .find("above its 3 heights")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_entries.pop_back();
                  })
                  .find("beyond its")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_entries[4].colorsIndex = 7u;
                  })
                  .find("names colour 7 of 7")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_entries[4].primaryLightIndex = static_cast<char>(4u);
                  })
                  .find("names primary light 4 of 4")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_colors.clear();
                  })
                  .find("has no colours")
              != std::string::npos);
        CHECK(GridRefusal(
                  [](GridFixture& fixture)
                  {
                      fixture.m_raw.resize(fixture.m_raw.size() - 4u);
                  })
                  .find("past the end")
              != std::string::npos);
    }

    class ProbeHolderConverter final : public porting::AssetConverter<IW3::AssetLightDef, IW4::AssetLightDef>
    {
    public:
        ProbeHolderConverter(const ProbeRole role, const bool record)
            : m_role(role),
              m_record(record)
        {
        }

    protected:
        std::expected<XAssetInfo<IW4::GfxLightDef>*, std::string> ConvertAsset(const XAssetInfo<IW3::GfxLightDef>& sourceAsset,
                                                                               porting::ConversionContext& conversion) const override
        {
            const auto& source = *sourceAsset.Asset();
            AssetRegistration<IW4::AssetLightDef> registration(conversion.GetDestinationName());
            const auto image = porting::iw3_to_iw4::PortReflectionProbe(conversion, source.attenuation.image, m_role, registration);
            if (!image)
                return std::unexpected(image.error());
            if (m_record && conversion.HasCapability(porting::RuntimeCapability::IW4X_IW3_REFLECTION_PROBES))
            {
                if (auto error = porting::iw3_to_iw4::AddWorldCompatibility(conversion, porting::iw3_iw4::WorldCompatibility{.m_iw3_reflection_probes = true}))
                    return std::unexpected(std::move(*error));
            }

            auto& memory = conversion.GetMemory();
            auto* lightDef = memory.Alloc<IW4::GfxLightDef>();
            lightDef->name = memory.Dup(conversion.GetDestinationName().c_str());
            lightDef->attenuation.image = *image;
            lightDef->attenuation.samplerState = source.attenuation.samplerState;
            lightDef->lmapLookupStart = source.lmapLookupStart;
            registration.SetAsset(lightDef);
            return conversion.GetCreationContext().AddAsset(std::move(registration));
        }

    private:
        ProbeRole m_role;
        bool m_record;
    };

    const ProbeHolderConverter LIT_HOLDER(ProbeRole::LIT, false);
    const ProbeHolderConverter WATER_HOLDER(ProbeRole::WATER, true);
    const porting::AssetRole LIT_HOLDER_ROLE{.m_name = "lit probe holder", .m_source_type = IW3::ASSET_TYPE_LIGHT_DEF, .m_converter = &LIT_HOLDER};
    const porting::AssetRole WATER_HOLDER_ROLE{.m_name = "water probe holder", .m_source_type = IW3::ASSET_TYPE_LIGHT_DEF, .m_converter = &WATER_HOLDER};

    porting::DestinationStock ProbeStock(const bool iw4x)
    {
        const porting::DestinationStock stock(std::vector<const Zone*>{});
        return iw4x ? stock.WithCapabilities({porting::RuntimeCapability::IW4X_IW3_REFLECTION_PROBES}) : stock;
    }

    void AddHolders(Zone& zone, XAssetInfoGeneric* probe)
    {
        AddIW3LightDef(zone, "lit_holder", probe, 1);
        AddIW3LightDef(zone, "water_holder", probe, 1);
    }

    TEST_CASE("IW3 reflection probes keep their IW3 pixels for IW4x and serve every role with one image", "[porting][iw3][iw4][iw4x][lighting][probe]")
    {
        const auto pixels = FaceMajorPixels(PROBE_SIZE, true, CorrelatedAlpha());
        Destination destination(GameId::IW4, "ProbeIw4xIW4");
        std::vector<porting::RuntimeRequirement> requirements;
        {
            auto source = CreateSourceZone(GameId::IW3, "ProbeIw4xIW3");
            AddHolders(*source, AddProbe(*source, "*reflection_probe1", pixels, true));
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ProbeStock(true));
            const auto lit = porter.PortRole("lit_holder", LIT_HOLDER_ROLE);
            const auto water = porter.PortRole("water_holder", WATER_HOLDER_ROLE);
            if (!lit)
                FAIL(lit.error());
            if (!water)
                FAIL(water.error());
            requirements = porter.RuntimeRequirements();
            porter.Complete();
        }

        REQUIRE(requirements.size() == 2u);
        for (const auto& requirement : requirements)
        {
            CHECK(requirement.m_capability == porting::RuntimeCapability::IW4X_IW3_REFLECTION_PROBES);
            CHECK(requirement.m_asset_type == IW4::ASSET_TYPE_GFXWORLD);
        }

        const auto loaded = WriteAndLoad(destination);
        std::vector<const IW4::GfxImage*> images;
        for (const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetLightDef>())
            images.emplace_back(asset->Asset()->attenuation.image);
        REQUIRE(images.size() == 2u);
        CHECK(images[0] == images[1]);
        const auto& image = LoadedImage(*loaded, "*reflection_probe1");
        CHECK(images[0] == &image);
        REQUIRE(image.texture.loadDef);
        REQUIRE(image.texture.loadDef->resourceSize == static_cast<int>(pixels.size()));
        CHECK(std::memcmp(image.texture.loadDef->data, pixels.data(), pixels.size()) == 0);
        CHECK(image.mapType == MAP_CUBE);
        CHECK(image.texture.loadDef->format == oat::D3DFMT_A8R8G8B8);

        auto records = 0u;
        for (const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetRawFile>())
        {
            records++;
            CHECK(asset->m_name.starts_with(porting::iw3_iw4::IW4X_WORLD_COMPATIBILITY_PREFIX));
            const std::string text(asset->Asset()->data.buffer, static_cast<std::size_t>(asset->Asset()->len));
            const auto record = porting::iw3_iw4::ReadWorldCompatibility(text);
            REQUIRE(record);
            CHECK(record->m_iw3_reflection_probes);
        }
        CHECK(records == 1u);
    }

    TEST_CASE("IW3 reflection probes in an IWI keep their pixels in the destination iwd for IW4x", "[porting][iw3][iw4][iw4x][lighting][probe][iwi]")
    {
        const auto texel = CorrelatedAlpha();
        const auto iwi = ProbeIwi(true, texel);
        Destination destination(GameId::IW4, "ProbeIw4xIwdIW4", true);
        {
            auto source = CreateSourceZone(GameId::IW3, "ProbeIw4xIwdIW3");
            auto spec = ExternalSpec(MAP_CUBE, oat::D3DFMT_A8R8G8B8, PROBE_SIZE, PROBE_SIZE, 1, true);
            spec.m_semantic = 1;
            spec.m_category = 1;
            AddHolders(*source, AddIW3Image(*source, "*reflection_probe2", spec));
            auto resources = std::make_unique<MockSearchPath>();
            resources->AddFileData("images/_reflection_probe2.iwi", AsString(iwi));
            porting::AssetPorter porter(porting::SourceScope(*source, {}, resources.get()), destination.m_context, ProbeStock(true));
            const auto lit = porter.PortRole("lit_holder", LIT_HOLDER_ROLE);
            if (!lit)
                FAIL(lit.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& image = LoadedImage(*loaded, "*reflection_probe2");
        REQUIRE(image.texture.loadDef);
        CHECK(image.texture.loadDef->resourceSize == 0);
        const auto written = ReadAll(*LoadWrittenIwd(destination), "images/_reflection_probe2.iwi");
        CHECK(std::vector<std::uint8_t>(written.begin() + 32, written.end()) == std::vector<std::uint8_t>(iwi.begin() + 28, iwi.end()));
    }

    TEST_CASE("Original IW4 converts IW3 reflection probes per role and refuses what it can't reproduce", "[porting][iw3][iw4][lighting][probe]")
    {
        SECTION("probes IW4 can reproduce get one image per role")
        {
            const auto pixels = FaceMajorPixels(PROBE_SIZE, true, UniformAlpha(60u));
            Destination destination(GameId::IW4, "ProbeRoleDependencyIW4");
            {
                auto source = CreateSourceZone(GameId::IW3, "ProbeRoleDependencyIW3");
                AddHolders(*source, AddProbe(*source, "*reflection_probe3", pixels, true));
                porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ProbeStock(false));
                const auto lit = porter.PortRole("lit_holder", LIT_HOLDER_ROLE);
                if (!lit)
                    FAIL(lit.error());
                const auto again = porter.PortRole("lit_holder", LIT_HOLDER_ROLE);
                REQUIRE(again);
                CHECK(*lit == *again);
                const auto water = porter.PortRole("water_holder", WATER_HOLDER_ROLE);
                if (!water)
                    FAIL(water.error());
                CHECK(porter.RuntimeRequirements().empty());
                porter.Complete();
            }

            const auto loaded = WriteAndLoad(destination);
            std::vector<const IW4::GfxImage*> images;
            for (const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetLightDef>())
                images.emplace_back(asset->Asset()->attenuation.image);
            REQUIRE(images.size() == 2u);
            CHECK(images[0] != images[1]);
            for (const auto* image : images)
            {
                REQUIRE(image->texture.loadDef);
                CHECK(std::string(image->name).starts_with("porting_iw3_"));
            }
            auto records = 0u;
            for ([[maybe_unused]] const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetRawFile>())
                records++;
            CHECK(records == 0u);
        }

        SECTION("probes IW4 can't reproduce are refused")
        {
            Destination destination(GameId::IW4, "ProbeRoleRefusedIW4");
            auto source = CreateSourceZone(GameId::IW3, "ProbeRoleRefusedIW3");
            AddHolders(*source, AddProbe(*source, "*reflection_probe4", FaceMajorPixels(PROBE_SIZE, true, CorrelatedAlpha()), true));
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ProbeStock(false));
            const auto lit = porter.PortRole("lit_holder", LIT_HOLDER_ROLE);
            REQUIRE(!lit);
            CHECK(lit.error().find("decodes IW3 probes after filtering") != std::string::npos);
        }
    }

    TEST_CASE("IW4x keeps refusing IW3 reflection probes it has no decoder for", "[porting][iw3][iw4][iw4x][lighting][probe]")
    {
        Destination destination(GameId::IW4, "ProbeIw4xRefusedIW4");
        auto source = CreateSourceZone(GameId::IW3, "ProbeIw4xRefusedIW3");
        ImageSpec spec;
        spec.m_map_type = MAP_CUBE;
        spec.m_format = oat::D3DFMT_DXT1;
        spec.m_width = PROBE_SIZE;
        spec.m_height = PROBE_SIZE;
        AddHolders(*source, AddIW3Image(*source, "*reflection_probe5", spec));
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context, ProbeStock(true));
        const auto lit = porter.PortRole("lit_holder", LIT_HOLDER_ROLE);
        REQUIRE(!lit);
        CHECK(lit.error().find("is not A8R8G8B8") != std::string::npos);
        CHECK(porter.RuntimeRequirements().empty());
    }

    TEST_CASE("IW4x world compatibility records keep their capabilities and refuse what the format doesn't define", "[porting][iw4x][lighting]")
    {
        using porting::iw3_iw4::ReadWorldCompatibility;
        using porting::iw3_iw4::WorldCompatibility;
        using porting::iw3_iw4::WriteWorldCompatibility;
        CHECK(porting::iw3_iw4::WorldCompatibilityRecordName("maps/mp/mp_citystreets.d3dbsp") == "iw4x/compatibility/iw3/world/maps/mp/mp_citystreets.d3dbsp");
        const auto text = WriteWorldCompatibility(WorldCompatibility{.m_iw3_reflection_probes = true});
        CHECK(text == "iw4x world compatibility 1\nrenderer iw3_reflection_probes\n");
        CHECK(ReadWorldCompatibility(text) == WorldCompatibility{.m_iw3_reflection_probes = true});
        CHECK(ReadWorldCompatibility("iw4x world compatibility 1\n") == WorldCompatibility{});
        const auto both = WriteWorldCompatibility(WorldCompatibility{.m_iw3_reflection_probes = true, .m_iw3_fog_blend = true});
        CHECK(both == "iw4x world compatibility 1\nrenderer iw3_reflection_probes\nrenderer iw3_fog_blend\n");
        CHECK(ReadWorldCompatibility(both) == WorldCompatibility{.m_iw3_reflection_probes = true, .m_iw3_fog_blend = true});
        CHECK(ReadWorldCompatibility("iw4x world compatibility 1\nrenderer iw3_fog_blend\n") == WorldCompatibility{.m_iw3_fog_blend = true});
        const WorldCompatibility blended{.m_iw3_fog_blend = true, .m_iw3_glow = true, .m_iw3_gamma_blend_materials = {"porting_iw3_a", "gfx_b"}};
        const auto blendedText = WriteWorldCompatibility(blended);
        CHECK(blendedText
              == "iw4x world compatibility 1\nrenderer iw3_fog_blend\nrenderer iw3_glow\nrenderer iw3_gamma_blend porting_iw3_a\nrenderer iw3_gamma_blend gfx_b\n");
        CHECK(ReadWorldCompatibility("iw4x world compatibility 1\nrenderer iw3_glow\n") == WorldCompatibility{.m_iw3_glow = true});
        CHECK(ReadWorldCompatibility(blendedText) == blended);
        for (const auto* refused : {"",
                                    "iw4x world compatibility 2\nrenderer iw3_reflection_probes\n",
                                    "iw4x world compatibility 1\niw3_reflection_probes\n",
                                    "iw4x world compatibility 1\nrenderer iw3_reflection_probes\nrenderer iw3_reflection_probes\n",
                                    "iw4x world compatibility 1\nrenderer iw3_fog\n",
                                    "iw4x world compatibility 1\nrenderer iw3_fog_blend\nrenderer iw3_fog_blend\n",
                                    "iw4x world compatibility 1\nrenderer iw3_glow\nrenderer iw3_glow\n",
                                    "iw4x world compatibility 1\nrenderer iw3_glow x\n",
                                    "iw4x world compatibility 1\nrenderer iw3_gamma_blend\n",
                                    "iw4x world compatibility 1\nrenderer iw3_gamma_blend a b\n",
                                    "iw4x world compatibility 1\nrenderer iw3_gamma_blend a\nrenderer iw3_gamma_blend a\n"})
        {
            CAPTURE(refused);
            CHECK(!ReadWorldCompatibility(refused));
        }
    }
} // namespace
