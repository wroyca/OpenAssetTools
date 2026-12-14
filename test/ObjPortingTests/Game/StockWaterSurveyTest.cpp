#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace stock_test;

namespace
{
    std::uint64_t Fnv(const void* data, const std::size_t size)
    {
        auto hash = 0xcbf29ce484222325ull;
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (auto i = 0uz; i < size; i++)
        {
            hash ^= bytes[i];
            hash *= 0x100000001b3ull;
        }
        return hash;
    }

    std::string Stats(const float* values, const std::size_t count)
    {
        if (!values || count == 0)
            return "none";
        auto minimum = values[0];
        auto maximum = values[0];
        auto sum = 0.0;
        auto zeros = 0uz;
        for (auto i = 0uz; i < count; i++)
        {
            minimum = std::min(minimum, values[i]);
            maximum = std::max(maximum, values[i]);
            sum += std::abs(values[i]);
            zeros += values[i] == 0.0f ? 1u : 0u;
        }
        return std::format("min={:.6g},max={:.6g},meanabs={:.6g},zeros={},hash={:016x}",
                           minimum,
                           maximum,
                           sum / static_cast<double>(count),
                           zeros,
                           Fnv(values, count * sizeof(float)));
    }

    template<typename Image_t> std::string DescribeImage(const Image_t* image)
    {
        if (!image)
            return "none";
        std::string loadDef = "none";
        if (image->texture.loadDef)
        {
            const auto& def = *image->texture.loadDef;
            loadDef = std::format("levels={},flags={:#x},format={:#x},resource={}",
                                  static_cast<int>(def.levelCount),
                                  static_cast<unsigned>(def.flags),
                                  static_cast<std::uint32_t>(def.format),
                                  static_cast<unsigned>(def.resourceSize));
        }
        std::string extra;
        if constexpr (requires { image->useSrgbReads; })
            extra = std::format(",srgb={}", image->useSrgbReads ? 1 : 0);
        return std::format("{}:map={},sem={},cat={},{}x{}x{},card={},{}{}",
                           image->name ? image->name : "",
                           static_cast<unsigned>(image->mapType),
                           static_cast<unsigned>(image->semantic),
                           static_cast<unsigned>(image->category),
                           image->width,
                           image->height,
                           image->depth,
                           image->cardMemory.platform[0],
                           loadDef,
                           extra);
    }

    template<typename Material_t> auto WaterOf(const Material_t& material) -> decltype(material.textureTable[0].u.water)
    {
        for (auto i = 0u; i < material.textureCount; i++)
        {
            if (material.textureTable[i].semantic == 11)
                return material.textureTable[i].u.water;
        }
        return nullptr;
    }

    template<typename MaterialAsset_t, typename ImageAsset_t> void SurveyWater(const char* variable, const std::string& game)
    {
        const auto* root = std::getenv(variable);
        if (!root)
            SKIP(std::format("{} must be set", variable));
        const auto directory = fs::path(root) / "zone" / "english";
        const auto* dumpDirectory = std::getenv("OAT_SURVEY_WATER_DIR");

        std::vector<std::string> zoneNames;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            if (entry.path().extension() == ".ff")
                zoneNames.emplace_back(entry.path().stem().string());
        }
        std::ranges::sort(zoneNames);

        for (const auto& zoneName : zoneNames)
        {
            const auto zone = LoadStockZone(directory, zoneName);
            std::map<const void*, std::vector<std::string>> waterUsers;
            std::map<const void*, std::vector<std::string>> imageUsers;
            for (const auto* asset : zone->m_pools.template PoolAssets<MaterialAsset_t>())
            {
                if (asset->IsReference())
                    continue;
                const auto& material = *asset->Asset();
                for (auto t = 0u; t < material.textureCount; t++)
                {
                    const auto& texture = material.textureTable[t];
                    if (texture.semantic != 11 || !texture.u.water)
                        continue;
                    const auto& water = *texture.u.water;
                    waterUsers[&water].emplace_back(material.info.name);
                    imageUsers[water.image].emplace_back(material.info.name);

                    std::string constants;
                    for (auto c = 0u; c < material.constantCount; c++)
                    {
                        const auto& constant = material.constantTable[c];
                        constants += std::format("{}{:#010x}=({:.6g},{:.6g},{:.6g},{:.6g})",
                                                 constants.empty() ? "" : ";",
                                                 constant.nameHash,
                                                 constant.literal.x,
                                                 constant.literal.y,
                                                 constant.literal.z,
                                                 constant.literal.w);
                    }
                    std::string textures;
                    for (auto u = 0u; u < material.textureCount; u++)
                    {
                        const auto& other = material.textureTable[u];
                        unsigned char state;
                        std::memcpy(&state, &other.samplerState, 1);
                        textures += std::format("{}{:#010x}/{}/{}/{:#x}/{}",
                                                textures.empty() ? "" : ";",
                                                other.nameHash,
                                                static_cast<int>(other.nameStart),
                                                static_cast<unsigned>(other.semantic),
                                                state,
                                                other.semantic == 11 ? "water" : (other.u.image && other.u.image->name ? other.u.image->name : ""));
                    }

                    const auto count = static_cast<std::size_t>(water.M) * static_cast<std::size_t>(water.N);
                    std::string h0;
                    std::vector<float> real(count);
                    std::vector<float> imag(count);
                    if constexpr (requires { water.H0; })
                    {
                        for (auto i = 0uz; i < count && water.H0; i++)
                        {
                            real[i] = water.H0[i].real;
                            imag[i] = water.H0[i].imag;
                        }
                        h0 = std::format("H0 real {} imag {}", Stats(real.data(), count), Stats(imag.data(), count));
                    }
                    else
                    {
                        if (water.H0Part0)
                            std::memcpy(real.data(), water.H0Part0, count * sizeof(float));
                        if (water.H0Part1)
                            std::memcpy(imag.data(), water.H0Part1, count * sizeof(float));
                        h0 = std::format("H0 part0 {} part1 {}", Stats(water.H0Part0, count), Stats(water.H0Part1, count));
                    }

                    std::cout << std::format("WATER\t{}\t{}\t{}\t{}\tsort={}\tflags={:#x}\tregion={}\tstateFlags={:#x}\ttextures={}\tconstants={}\ttime={:.6g}"
                                             "\tM={}\tN={}\tLx={:.6g}"
                                             "\tLz={:.6g}\tgravity={:.6g}\twindvel={:.6g}\twinddir=({:.6g},{:.6g})\tamplitude={:.6g}\tcode=({:.6g},{:.6g},{:."
                                             "6g},{:.6g})\timage={}\t{}"
                                             "\twTerm {}\tpointer={}\n",
                                             game,
                                             zoneName,
                                             material.info.name,
                                             material.techniqueSet && material.techniqueSet->name ? material.techniqueSet->name : "",
                                             static_cast<unsigned>(static_cast<unsigned char>(material.info.sortKey)),
                                             static_cast<unsigned>(static_cast<unsigned char>(material.info.gameFlags)),
                                             static_cast<unsigned>(material.cameraRegion),
                                             static_cast<unsigned>(material.stateFlags),
                                             textures,
                                             constants,
                                             water.writable.floatTime,
                                             water.M,
                                             water.N,
                                             water.Lx,
                                             water.Lz,
                                             water.gravity,
                                             water.windvel,
                                             water.winddir[0],
                                             water.winddir[1],
                                             water.amplitude,
                                             water.codeConstant[0],
                                             water.codeConstant[1],
                                             water.codeConstant[2],
                                             water.codeConstant[3],
                                             DescribeImage(water.image),
                                             h0,
                                             Stats(water.wTerm, count),
                                             static_cast<const void*>(&water));

                    if (dumpDirectory)
                    {
                        auto name = std::format("{}-{}-{}.water", game, zoneName, material.info.name);
                        std::ranges::replace(name, '/', '_');
                        std::ofstream file(fs::path(dumpDirectory) / name, std::ios::binary);
                        const std::int32_t header[2]{water.M, water.N};
                        file.write(reinterpret_cast<const char*>(header), sizeof(header));
                        const float parameters[11]{water.Lx,
                                                   water.Lz,
                                                   water.gravity,
                                                   water.windvel,
                                                   water.winddir[0],
                                                   water.winddir[1],
                                                   water.amplitude,
                                                   water.codeConstant[0],
                                                   water.codeConstant[1],
                                                   water.codeConstant[2],
                                                   water.codeConstant[3]};
                        file.write(reinterpret_cast<const char*>(parameters), sizeof(parameters));
                        file.write(reinterpret_cast<const char*>(real.data()), static_cast<std::streamsize>(count * sizeof(float)));
                        file.write(reinterpret_cast<const char*>(imag.data()), static_cast<std::streamsize>(count * sizeof(float)));
                        if (water.wTerm)
                            file.write(reinterpret_cast<const char*>(water.wTerm), static_cast<std::streamsize>(count * sizeof(float)));
                    }
                }
            }
            std::map<const void*, std::string> techsets;
            for (const auto* asset : zone->m_pools.template PoolAssets<MaterialAsset_t>())
            {
                const auto* techset = asset->IsReference() ? nullptr : asset->Asset()->techniqueSet;
                if (!techset || !WaterOf(*asset->Asset()) || techsets.contains(techset))
                    continue;
                std::string slots;
                for (auto t = 0u; t < std::size(techset->techniques); t++)
                {
                    const auto* technique = techset->techniques[t];
                    if (!technique)
                        continue;
                    slots += std::format("\t{}:{}", t, technique->name ? technique->name : "");
                    for (auto p = 0u; p < technique->passCount; p++)
                    {
                        const auto& pass = technique->passArray[p];
                        std::string routing;
                        if (pass.vertexDecl)
                        {
                            if constexpr (requires { pass.vertexDecl->routing.data[0].source; })
                            {
                                for (auto r = 0u; r < pass.vertexDecl->streamCount; r++)
                                    routing += std::format(
                                        "{}{}>{}", routing.empty() ? "" : ",", pass.vertexDecl->routing.data[r].source, pass.vertexDecl->routing.data[r].dest);
                            }
                        }
                        slots += std::format("[{}|vs={}|ps={}|cs={}]",
                                             routing,
                                             pass.vertexShader && pass.vertexShader->name ? pass.vertexShader->name : "",
                                             pass.pixelShader && pass.pixelShader->name ? pass.pixelShader->name : "",
                                             static_cast<unsigned>(static_cast<unsigned char>(pass.customSamplerFlags)));
                    }
                }
                techsets.emplace(techset, techset->name ? techset->name : "");
                std::cout << std::format("WATERTECH\t{}\t{}\t{}{}\n", game, zoneName, techset->name ? techset->name : "", slots);
            }
            for (const auto& [water, users] : waterUsers)
            {
                if (users.size() > 1)
                    std::cout << std::format("WATERSHARED\t{}\t{}\t{}\n", game, zoneName, users.size());
            }
            for (const auto& [image, users] : imageUsers)
            {
                if (users.size() > 1)
                    std::cout << std::format("WATERIMAGESHARED\t{}\t{}\t{}\t{}\n", game, zoneName, users.size(), users.front());
            }
            for (const auto* image : zone->m_pools.template PoolAssets<ImageAsset_t>())
            {
                if (!image->IsReference() && image->Asset()->category == 5)
                    std::cout << std::format("WATERIMAGE\t{}\t{}\t{}\n", game, zoneName, DescribeImage(image->Asset()));
            }
        }
    }

    TEST_CASE("Stock IW3 water materials", "[.stock][porting][iw3][material][water][survey]")
    {
        SurveyWater<IW3::AssetMaterial, IW3::AssetImage>("OAT_IW3_PATH", "iw3");
    }

    TEST_CASE("Stock IW4 water materials", "[.stock][porting][iw4][material][water][survey]")
    {
        SurveyWater<IW4::AssetMaterial, IW4::AssetImage>("OAT_IW4_PATH", "iw4");
    }
} // namespace
