#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/TechsetDigest.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    template<typename Material_t> std::string TechsetOf(const Material_t& material)
    {
        if (!material.techniqueSet || !material.techniqueSet->name)
            return "";
        const std::string name = material.techniqueSet->name;
        return name.starts_with(',') ? name.substr(1) : name;
    }

    template<typename Techset_t> void PrintDigest(const std::string& zoneLabel, const Techset_t& techset, const std::vector<const Zone*>& zones)
    {
        std::string digest;
        if constexpr (std::is_same_v<Techset_t, IW4::MaterialTechniqueSet>)
        {
            const porting::AssetLookup lookup = [&zones](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
            {
                for (const auto* zone : zones)
                {
                    const auto* asset = zone->m_pools.GetAsset(type, name);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                return nullptr;
            };
            const auto value = porting::iw3_iw4::TechsetDigest(techset, lookup);
            digest = value ? *value : value.error();
        }
        else
        {
            const auto value = porting::iw3_iw4::TechsetDigest(techset);
            digest = value ? *value : value.error();
        }
        std::cout << std::format("DIGEST\t{}\t{}\t{}\n", zoneLabel, techset.name, digest);
    }

    template<typename Techset_t>
    void PrintTechset(const std::string& zoneLabel, const Techset_t& techset, std::set<std::string>& printed, const std::vector<const Zone*>& zones)
    {
        if (!techset.name || techset.name[0] == ',' || !printed.emplace(techset.name).second)
            return;
        std::string line = std::format("TECHSET\t{}\t{}\t{}", zoneLabel, techset.name, static_cast<unsigned>(techset.worldVertFormat));
        for (auto slot = 0u; slot < std::extent_v<decltype(techset.techniques)>; slot++)
        {
            const auto* technique = techset.techniques[slot];
            if (!technique)
                continue;
            std::string passes;
            for (auto p = 0u; p < technique->passCount; p++)
            {
                const auto& pass = technique->passArray[p];
                std::string routing;
                const auto* decl = pass.vertexDecl;
                if constexpr (std::is_same_v<Techset_t, IW4::MaterialTechniqueSet>)
                {
                    if (decl && decl->name && decl->name[0] == ',')
                    {
                        for (const auto* zone : zones)
                        {
                            const auto* asset = zone->m_pools.template GetAsset<IW4::AssetVertexDecl>(decl->name + 1);
                            if (asset && !asset->IsReference())
                            {
                                decl = asset->Asset();
                                break;
                            }
                        }
                    }
                }
                if (decl)
                {
                    for (auto i = 0u; i < decl->streamCount; i++)
                        routing += std::format("{}{}>{}", routing.empty() ? "" : ",", decl->routing.data[i].source, decl->routing.data[i].dest);
                }
                routing += std::format("|cs{}", static_cast<unsigned>(static_cast<unsigned char>(pass.customSamplerFlags)));
                std::string samplers;
                const auto argCount = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
                for (auto a = 0u; a < argCount; a++)
                {
                    const auto& arg = pass.args[a];
                    if (arg.type == 4)
                        samplers += std::format("{}c{}@{}", samplers.empty() ? "" : ",", static_cast<unsigned>(arg.u.codeSampler), arg.dest);
                    else if (arg.type == 2)
                        samplers += std::format("{}m{:08x}@{}", samplers.empty() ? "" : ",", arg.u.nameHash, arg.dest);
                }
                passes += std::format("{}[{}|{}]", p == 0 ? "" : "+", routing, samplers);
                if (const auto* directory = std::getenv("OAT_SURVEY_SHADER_DIR"); directory && technique->name)
                {
                    const auto write = [directory, &technique, p](const char* kind, const auto* shader)
                    {
                        if (!shader || !shader->prog.loadDef.program || shader->prog.loadDef.programSize == 0)
                            return;
                        std::ofstream out(fs::path(directory) / std::format("{}.{}.{}.bin", technique->name, p, kind), std::ios::binary);
                        out.write(reinterpret_cast<const char*>(shader->prog.loadDef.program),
                                  static_cast<std::streamsize>(shader->prog.loadDef.programSize * 4u));
                    };
                    if constexpr (std::is_same_v<Techset_t, IW4::MaterialTechniqueSet>)
                    {
                        const auto resolve = [&zones](const auto* shader, auto tag) -> decltype(shader)
                        {
                            using Asset_t = decltype(tag);
                            if (!shader || !shader->name || shader->name[0] != ',')
                                return shader;
                            for (const auto* zone : zones)
                            {
                                const auto* asset = zone->m_pools.template GetAsset<Asset_t>(shader->name + 1);
                                if (asset && !asset->IsReference())
                                    return asset->Asset();
                            }
                            return nullptr;
                        };
                        write("ps", resolve(pass.pixelShader, IW4::AssetPixelShader{}));
                        write("vs", resolve(pass.vertexShader, IW4::AssetVertexShader{}));
                    }
                    else
                    {
                        write("ps", pass.pixelShader);
                        write("vs", pass.vertexShader);
                    }
                }
            }
            line += std::format("\t{}:{}={}", slot, technique->name ? technique->name : "", passes);
        }
        std::cout << line << "\n";
    }

    template<typename SourceWorldAsset_t, typename SourceMaterialAsset_t>
    void SurveyWorldMaterials(const GameId destinationGame,
                              const char* sourceVariable,
                              const char* destinationVariable,
                              const std::vector<std::string>& sourceZones,
                              const std::vector<std::string>& extraStockZones)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");

        std::vector<std::unique_ptr<Zone>> stock;
        std::vector<const Zone*> stockZones;
        for (const auto& name : std::vector<std::string>{"code_post_gfx", "code_post_gfx_mp", "common_mp"})
        {
            stock.emplace_back(LoadStockZone(destinationZoneDirectory, name));
            stockZones.emplace_back(stock.back().get());
        }
        auto extraNames = extraStockZones;
        if (const auto* extra = std::getenv("OAT_SURVEY_EXTRA_STOCK"))
        {
            std::string text(extra);
            for (auto start = 0uz; start <= text.size();)
            {
                const auto end = std::min(text.find(',', start), text.size());
                if (end > start)
                    extraNames.emplace_back(text.substr(start, end - start));
                start = end + 1u;
            }
        }
        for (const auto& name : extraNames)
        {
            stock.emplace_back(LoadStockZone(destinationZoneDirectory, name));
            stockZones.emplace_back(stock.back().get());
        }
        const porting::DestinationStock destinationStock(
            stockZones, nullptr, std::getenv("OAT_SURVEY_NO_NAMESPACE") ? std::optional<std::vector<const Zone*>>(std::vector<const Zone*>{}) : std::nullopt);

        auto shardIndex = 0u;
        auto shardCount = 1u;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            shardIndex = static_cast<unsigned>(std::stoul(text.substr(0, text.find('/'))));
            shardCount = static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)));
        }

        if (shardIndex == 0)
        {
            using StockTechsetAsset_t =
                std::conditional_t<std::is_same_v<SourceMaterialAsset_t, IW3::AssetMaterial>, IW4::AssetTechniqueSet, IW3::AssetTechniqueSet>;
            std::set<std::string> printedStock;
            for (const auto* zone : stockZones)
            {
                printedStock.clear();
                std::vector<const Zone*> lookupZones{zone};
                lookupZones.insert(lookupZones.end(), stockZones.begin(), stockZones.end());
                for (const auto* asset : zone->m_pools.template PoolAssets<StockTechsetAsset_t>())
                {
                    if (!asset->IsReference() && (asset->m_name.starts_with("mc_") || asset->m_name.starts_with("wc_")))
                    {
                        PrintDigest("stock:" + zone->m_name, *asset->Asset(), lookupZones);
                        PrintTechset("stock:" + zone->m_name, *asset->Asset(), printedStock, lookupZones);
                    }
                }
            }
        }

        if (std::getenv("OAT_SURVEY_STOCK_ONLY"))
            return;

        auto zoneNames = sourceZones;
        if (const auto* only = std::getenv("OAT_SURVEY_ZONES"); zoneNames.empty() && only)
            zoneNames.emplace_back(only);
        if (zoneNames.empty())
        {
            for (const auto& entry : fs::directory_iterator(sourceZoneDirectory))
            {
                if (entry.path().extension() == ".ff")
                    zoneNames.emplace_back(entry.path().stem().string());
            }
            std::ranges::sort(zoneNames);
        }

        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;
        std::set<std::string> printedTechsets;
        for (auto zoneIndex = 0u; zoneIndex < zoneNames.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto& zoneName = zoneNames[zoneIndex];
            printedTechsets.clear();
            CAPTURE(zoneName);

            std::vector<const Zone*> dependencies;
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency)
                    dependency = LoadStockZone(sourceZoneDirectory, dependencyName);
                dependencies.emplace_back(dependency.get());
            }

            const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
            const typename SourceWorldAsset_t::Type* found = nullptr;
            for (const auto* asset : source->m_pools.template PoolAssets<SourceWorldAsset_t>())
            {
                if (!asset->IsReference())
                    found = asset->Asset();
            }
            if (!found)
                continue;

            const auto& world = *found;
            {
                std::vector<const Zone*> zones{source.get()};
                zones.insert(zones.end(), dependencies.begin(), dependencies.end());
                using Techset_t = std::remove_cvref_t<decltype(*std::declval<typename SourceMaterialAsset_t::Type>().techniqueSet)>;
                using TechsetAsset_t = std::conditional_t<std::is_same_v<Techset_t, IW4::MaterialTechniqueSet>, IW4::AssetTechniqueSet, IW3::AssetTechniqueSet>;
                for (const auto* asset : source->m_pools.template PoolAssets<TechsetAsset_t>())
                {
                    if (!asset->IsReference() && (asset->m_name.starts_with("mc_") || asset->m_name.starts_with("wc_")))
                        PrintDigest(zoneName, *asset->Asset(), zones);
                }
            }
            {
                const auto describe = [](const auto* image) -> std::string
                {
                    if (!image)
                        return "none";
                    auto format = -1;
                    if (image->texture.loadDef)
                        format = image->texture.loadDef->format;
                    auto srgb = -1;
                    if constexpr (requires { image->useSrgbReads; })
                        srgb = image->useSrgbReads ? 1 : 0;
                    return std::format("{}:{}x{}:fmt{}:sem{}:cat{}:srgb{}",
                                       image->name ? image->name : "",
                                       image->width,
                                       image->height,
                                       format,
                                       static_cast<int>(image->semantic),
                                       static_cast<int>(image->category),
                                       srgb);
                };
                const auto lightmapCount = [&world]
                {
                    if constexpr (requires { world.draw; })
                        return world.draw.lightmapCount;
                    else
                        return world.lightmapCount;
                }();
                const auto* lightmaps = [&world]
                {
                    if constexpr (requires { world.draw; })
                        return world.draw.lightmaps;
                    else
                        return world.lightmaps;
                }();
                auto fogTypes = -1;
                if constexpr (requires { world.fogTypesAllowed; })
                    fogTypes = static_cast<unsigned char>(world.fogTypesAllowed);
                std::cout << std::format("FOGTYPES\t{}\t{}\n", zoneName, fogTypes);
                std::cout << std::format("LIGHTMAP\t{}\t{}\t{}\t{}\n",
                                         zoneName,
                                         lightmapCount,
                                         lightmapCount > 0 ? describe(lightmaps[0].primary) : "",
                                         lightmapCount > 0 ? describe(lightmaps[0].secondary) : "");
            }
            {
                std::vector<std::tuple<const char*, unsigned, unsigned>> ranges;
                if constexpr (requires { world.dpvs.litOpaqueSurfsBegin; })
                {
                    ranges = {
                        {"litOpaque",    world.dpvs.litOpaqueSurfsBegin,    world.dpvs.litOpaqueSurfsEnd   },
                        {"litTrans",     world.dpvs.litTransSurfsBegin,     world.dpvs.litTransSurfsEnd    },
                        {"shadowCaster", world.dpvs.shadowCasterSurfsBegin, world.dpvs.shadowCasterSurfsEnd},
                        {"emissive",     world.dpvs.emissiveSurfsBegin,     world.dpvs.emissiveSurfsEnd    },
                    };
                }
                else
                {
                    ranges = {
                        {"lit",      world.dpvs.litSurfsBegin,      world.dpvs.litSurfsEnd     },
                        {"decal",    world.dpvs.decalSurfsBegin,    world.dpvs.decalSurfsEnd   },
                        {"emissive", world.dpvs.emissiveSurfsBegin, world.dpvs.emissiveSurfsEnd},
                    };
                }
                for (const auto& [rangeName, begin, end] : ranges)
                {
                    std::set<unsigned> regions;
                    std::set<unsigned> sorts;
                    std::set<unsigned> flags;
                    auto sorted = true;
                    auto previous = -1;
                    for (auto i = begin; i < end && i < static_cast<unsigned>(world.surfaceCount); i++)
                    {
                        const auto* material = world.dpvs.surfaces[i].material;
                        if (!material)
                            continue;
                        regions.emplace(static_cast<unsigned char>(material->cameraRegion));
                        sorts.emplace(static_cast<unsigned char>(material->info.sortKey));
                        flags.emplace(static_cast<unsigned char>(material->info.gameFlags));
                        if (static_cast<int>(static_cast<unsigned char>(material->info.sortKey)) < previous)
                            sorted = false;
                        previous = static_cast<unsigned char>(material->info.sortKey);
                    }
                    const auto join = [](const std::set<unsigned>& values, const bool hex)
                    {
                        std::string text;
                        for (const auto value : values)
                            text += hex ? std::format("{}{:#x}", text.empty() ? "" : ",", value) : std::format("{}{}", text.empty() ? "" : ",", value);
                        return text;
                    };
                    std::cout << std::format("RANGE\t{}\t{}\t{}\t{}\t{}\tregions={}\tsorts={}\tflags={}\tsorted={}\n",
                                             zoneName,
                                             rangeName,
                                             begin,
                                             end,
                                             world.surfaceCount,
                                             join(regions, false),
                                             join(sorts, false),
                                             join(flags, true),
                                             sorted ? 1 : 0);
                }

                const auto decalSort = [](const unsigned sortKey)
                {
                    if constexpr (requires { world.dpvs.litOpaqueSurfsBegin; })
                        return sortKey >= 6u && sortKey <= 16u;
                    else
                        return sortKey >= 9u && sortKey <= 31u;
                };
                std::vector<std::pair<unsigned, unsigned>> others;
                for (auto i = 0u; i < static_cast<unsigned>(world.surfaceCount); i++)
                {
                    const auto& surface = world.dpvs.surfaces[i];
                    if (surface.material && !decalSort(static_cast<unsigned char>(surface.material->info.sortKey)))
                        others.emplace_back(surface.tris.firstVertex, surface.tris.firstVertex + surface.tris.vertexCount);
                }
                std::ranges::sort(others);
                auto decals = 0u;
                auto sharing = 0u;
                for (auto i = 0u; i < static_cast<unsigned>(world.surfaceCount); i++)
                {
                    const auto& surface = world.dpvs.surfaces[i];
                    if (!surface.material || !decalSort(static_cast<unsigned char>(surface.material->info.sortKey)))
                        continue;
                    decals++;
                    const auto first = static_cast<unsigned>(surface.tris.firstVertex);
                    const auto last = first + surface.tris.vertexCount;
                    const auto overlap = std::ranges::any_of(others,
                                                             [first, last](const std::pair<unsigned, unsigned>& other)
                                                             {
                                                                 return other.first < last && first < other.second;
                                                             });
                    if (overlap)
                        sharing++;
                }
                std::cout << std::format("DECALVERTS\t{}\t{}\t{}\n", zoneName, decals, sharing);

                std::vector<std::tuple<int, const int*, const void*, unsigned>> skies;
                if constexpr (requires { world.skies; })
                {
                    for (auto s = 0; s < world.skyCount; s++)
                    {
                        unsigned char state;
                        std::memcpy(&state, &world.skies[s].skySamplerState, 1);
                        skies.emplace_back(world.skies[s].skySurfCount, world.skies[s].skyStartSurfs, world.skies[s].skyImage, state);
                    }
                }
                else
                {
                    unsigned char state;
                    std::memcpy(&state, &world.skySamplerState, 1);
                    skies.emplace_back(world.skySurfCount, world.skyStartSurfs, world.skyImage, state);
                }
                const auto surfaceCount = static_cast<unsigned>(world.surfaceCount);
                std::vector<unsigned> inverse(surfaceCount, surfaceCount);
                for (auto k = 0u; k < surfaceCount; k++)
                {
                    if (world.dpvs.sortedSurfIndex[k] < surfaceCount)
                        inverse[world.dpvs.sortedSurfIndex[k]] = k;
                }
                const auto resolve = [&world, &inverse, surfaceCount](const unsigned mode, const unsigned index) -> unsigned
                {
                    if (index >= surfaceCount)
                        return surfaceCount;
                    if (mode == 0)
                        return index;
                    if (mode == 1)
                        return world.dpvs.sortedSurfIndex[index];
                    if (mode == 2)
                        return inverse[index];
                    return index < world.dpvs.staticSurfaceCount ? world.dpvs.sortedSurfIndex[index] : index;
                };
                std::set<unsigned> listed;
                for (auto s = 0u; s < skies.size(); s++)
                {
                    std::array<unsigned, 3> skyHits{};
                    for (auto mode = 0u; mode < 3u; mode++)
                    {
                        for (auto i = 0; i < std::get<0>(skies[s]); i++)
                        {
                            const auto resolved = resolve(mode, static_cast<unsigned>(std::get<1>(skies[s])[i]));
                            if (resolved < surfaceCount && world.dpvs.surfaces[resolved].material
                                && (world.dpvs.surfaces[resolved].material->info.gameFlags & 8))
                                skyHits[mode]++;
                        }
                    }
                    const auto mode = 3u;
                    if (skyHits[1] != static_cast<unsigned>(std::get<0>(skies[s])))
                    {
                        for (auto i = 0; i < std::get<0>(skies[s]); i++)
                        {
                            const auto index = static_cast<unsigned>(std::get<1>(skies[s])[i]);
                            const auto sorted = resolve(1, index);
                            std::cout << std::format(
                                "SKYENTRY\t{}\t{}\t{}\tstatic={}\tnodecal={}\tsurfaces={}\tdirect={}\tsorted={}:{}\n",
                                zoneName,
                                s,
                                index,
                                world.dpvs.staticSurfaceCount,
                                world.dpvs.staticSurfaceCountNoDecal,
                                surfaceCount,
                                index < surfaceCount && world.dpvs.surfaces[index].material ? world.dpvs.surfaces[index].material->info.name : "",
                                sorted,
                                sorted < surfaceCount && world.dpvs.surfaces[sorted].material ? world.dpvs.surfaces[sorted].material->info.name : "");
                        }
                    }
                    std::cout << std::format("SKYINDEX\t{}\t{}\tdirect={}\tsorted={}\tinverse={}\tcount={}\n",
                                             zoneName,
                                             s,
                                             skyHits[0],
                                             skyHits[1],
                                             skyHits[2],
                                             std::get<0>(skies[s]));
                    const auto& [count, starts, image, state] = skies[s];
                    using Image = std::remove_pointer_t<decltype(world.dpvs.surfaces[0].material->textureTable[0].u.image)>;
                    const auto* skyImage = static_cast<const Image*>(image);
                    std::set<std::string> materials;
                    std::set<std::string> bindings;
                    std::set<unsigned> lightmaps;
                    std::set<unsigned> primaryLights;
                    std::set<unsigned> surfaceFlags;
                    std::set<unsigned> sorts;
                    auto contiguous = true;
                    auto outOfRange = 0u;
                    for (auto i = 0; i < count; i++)
                    {
                        const auto index = static_cast<unsigned>(starts[i]);
                        if (i > 0 && resolve(mode, index) != resolve(mode, static_cast<unsigned>(starts[i - 1])) + 1u)
                            contiguous = false;
                        if (index >= static_cast<unsigned>(world.surfaceCount))
                        {
                            outOfRange++;
                            continue;
                        }
                        const auto resolved = resolve(mode, index);
                        if (resolved >= surfaceCount)
                        {
                            outOfRange++;
                            continue;
                        }
                        listed.emplace(resolved);
                        const auto& surface = world.dpvs.surfaces[resolved];
                        if constexpr (requires { surface.laf; })
                        {
                            lightmaps.emplace(static_cast<unsigned char>(surface.laf.fields.lightmapIndex));
                            primaryLights.emplace(static_cast<unsigned char>(surface.laf.fields.primaryLightIndex));
                            surfaceFlags.emplace(static_cast<unsigned char>(surface.laf.fields.flags));
                        }
                        else
                        {
                            lightmaps.emplace(static_cast<unsigned char>(surface.lightmapIndex));
                            primaryLights.emplace(static_cast<unsigned char>(surface.primaryLightIndex));
                            surfaceFlags.emplace(static_cast<unsigned char>(surface.flags));
                        }
                        const auto* material = surface.material;
                        if (!material)
                            continue;
                        materials.emplace(std::format("{}:{:#x}:{}",
                                                      material->info.name,
                                                      static_cast<unsigned char>(material->info.gameFlags),
                                                      material->techniqueSet ? material->techniqueSet->name : ""));
                        sorts.emplace(static_cast<unsigned char>(material->info.sortKey));
                        for (auto t = 0u; t < material->textureCount; t++)
                        {
                            const auto& texture = material->textureTable[t];
                            unsigned char textureState;
                            std::memcpy(&textureState, &texture.samplerState, 1);
                            bindings.emplace(std::format("{}/{}/{}/{}",
                                                         texture.u.image ? texture.u.image->name : "",
                                                         texture.u.image == skyImage ? "same" : "other",
                                                         textureState == state ? "samestate" : std::format("state{:#x}", textureState),
                                                         texture.u.image ? static_cast<unsigned>(texture.u.image->mapType) : 0u));
                        }
                    }
                    const auto join = [](const std::set<unsigned>& values)
                    {
                        std::string text;
                        for (const auto value : values)
                            text += std::format("{}{}", text.empty() ? "" : ",", value);
                        return text;
                    };
                    const auto joinText = [](const std::set<std::string>& values)
                    {
                        std::string text;
                        for (const auto& value : values)
                            text += std::format("{}{}", text.empty() ? "" : ",", value);
                        return text;
                    };
                    std::cout << std::format("SKY\t{}\t{}\t{}\t{}\timage={}\tmapType={}\tstate={:#x}\tcontiguous={}\tfirst={}\toutOfRange={}\tsorts={}"
                                             "\tlightmaps={}\tprimaryLights={}\tsurfFlags={}\tmaterials={}\tbindings={}\n",
                                             zoneName,
                                             skies.size(),
                                             s,
                                             count,
                                             skyImage ? skyImage->name : "",
                                             skyImage ? static_cast<unsigned>(skyImage->mapType) : 0u,
                                             state,
                                             contiguous ? 1 : 0,
                                             count > 0 ? starts[0] : -1,
                                             outOfRange,
                                             join(sorts),
                                             join(lightmaps),
                                             join(primaryLights),
                                             join(surfaceFlags),
                                             joinText(materials),
                                             joinText(bindings));
                }
                auto unlisted = 0u;
                std::set<std::string> unlistedMaterials;
                for (auto i = 0u; i < static_cast<unsigned>(world.surfaceCount); i++)
                {
                    const auto* material = world.dpvs.surfaces[i].material;
                    if (material && (material->info.gameFlags & 8) && !listed.contains(i))
                    {
                        unlisted++;
                        unlistedMaterials.emplace(material->info.name);
                    }
                }
                std::cout << std::format("SKYUNLISTED\t{}\t{}\t{}\n", zoneName, unlisted, unlistedMaterials.size());

                const auto* vertices = [&world]()
                {
                    if constexpr (requires { world.draw.vd.vertices; })
                        return world.draw.vd.vertices;
                    else
                        return world.vd.vertices;
                }();

                struct ColorStats
                {
                    unsigned m_vertices = 0;
                    unsigned m_white = 0;
                    unsigned m_opaque = 0;
                    unsigned m_gray = 0;
                    double m_rgb = 0.0;
                    double m_alpha = 0.0;
                };

                std::map<std::string, ColorStats> colors;
                std::map<std::string, std::vector<bool>> counted;
                const auto vertexCount = [&world]()
                {
                    if constexpr (requires { world.draw.vertexCount; })
                        return world.draw.vertexCount;
                    else
                        return world.vertexCount;
                }();
                for (auto i = 0u; vertices && i < static_cast<unsigned>(world.surfaceCount); i++)
                {
                    const auto& surface = world.dpvs.surfaces[i];
                    if (!surface.material || !surface.material->techniqueSet || !surface.material->techniqueSet->name)
                        continue;
                    const auto techset = TechsetOf(*surface.material);
                    auto& stats = colors[techset];
                    auto& seen = counted[techset];
                    if (seen.empty())
                        seen.resize(vertexCount);
                    for (auto v = 0u; v < surface.tris.vertexCount; v++)
                    {
                        const auto index = surface.tris.firstVertex + v;
                        if (index >= vertexCount || seen[index])
                            continue;
                        seen[index] = true;
                        const auto packed = vertices[index].color.packed;
                        const auto b = packed & 0xffu;
                        const auto g = (packed >> 8) & 0xffu;
                        const auto r = (packed >> 16) & 0xffu;
                        const auto a = packed >> 24;
                        stats.m_vertices++;
                        stats.m_white += r == 255 && g == 255 && b == 255;
                        stats.m_opaque += a == 255;
                        stats.m_gray += r == g && g == b;
                        stats.m_rgb += (r + g + b) / 3.0;
                        stats.m_alpha += a;
                    }
                }
                for (const auto& [techset, stats] : colors)
                    std::cout << std::format("VERTEXCOLOR\t{}\t{}\t{}\t{}\t{}\t{}\t{:.1f}\t{:.1f}\n",
                                             zoneName,
                                             techset,
                                             stats.m_vertices,
                                             stats.m_white,
                                             stats.m_opaque,
                                             stats.m_gray,
                                             stats.m_vertices ? stats.m_rgb / stats.m_vertices : 0.0,
                                             stats.m_vertices ? stats.m_alpha / stats.m_vertices : 0.0);
            }

            std::map<std::string, std::pair<unsigned, const typename SourceMaterialAsset_t::Type*>> surfaces;
            for (auto i = 0u; i < static_cast<unsigned>(world.surfaceCount); i++)
            {
                const auto* material = world.dpvs.surfaces[i].material;
                if (!material || !material->info.name)
                    continue;
                auto& entry = surfaces[material->info.name];
                entry.first++;
                entry.second = material;
            }

            const porting::SourceScope scope(*source, dependencies, resources.get());
            std::vector<std::string> convertible;
            for (const auto& [name, entry] : surfaces)
            {
                const auto& material = *entry.second;
                if (material.techniqueSet)
                {
                    std::vector<const Zone*> zones{source.get()};
                    zones.insert(zones.end(), dependencies.begin(), dependencies.end());
                    PrintTechset(zoneName, *material.techniqueSet, printedTechsets, zones);
                }
                Destination alone(destinationGame, zoneName + "_material");
                porting::AssetPorter porter(scope, alone.m_context, destinationStock);
                const auto result = porter.template Port<SourceMaterialAsset_t>(name);
                const auto reason = result ? std::string() : Generalize(result.error().substr(result.error().find("\": ") + 3u));
                if (result)
                    convertible.emplace_back(name);
                std::cout << std::format("WORLD\t{}\t{}\t{}\t{}\t{}\t{:#x}\t{}\t{}\t{}\n",
                                         zoneIndex,
                                         zoneName,
                                         name,
                                         TechsetOf(material),
                                         entry.first,
                                         material.info.gameFlags,
                                         material.info.sortKey,
                                         result ? "OK" : "FAIL",
                                         reason);
            }

            {
                Destination together(destinationGame, zoneName + "_world");
                porting::AssetPorter porter(scope, together.m_context, destinationStock);
                auto ported = 0u;
                auto fogRefused = 0u;
                std::string firstFogReason;
                for (const auto& name : convertible)
                {
                    const auto result = porter.template Port<SourceMaterialAsset_t>(name);
                    if (result)
                        ported++;
                    else if (result.error().contains("fog types"))
                    {
                        fogRefused++;
                        if (firstFogReason.empty())
                            firstFogReason = result.error();
                    }
                }
                std::cout << std::format("WORLDZONE\t{}\t{}\t{}\t{}\t{}\n", zoneName, convertible.size(), ported, fogRefused, firstFogReason);
            }
        }
    }

    TEST_CASE("Stock IW3 world materials port to IW4", "[.stock][porting][iw3][iw4][material][world][zoneshard]")
    {
        SurveyWorldMaterials<IW3::AssetGfxWorld, IW3::AssetMaterial>(GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", {}, {"mp_brecourt"});
    }

    TEST_CASE("Stock IW4 world materials port to IW3", "[.stock][porting][iw4][iw3][material][world][zoneshard]")
    {
        SurveyWorldMaterials<IW4::AssetGfxWorld, IW4::AssetMaterial>(GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", {}, {"mp_overgrown", "mp_showdown"});
    }
} // namespace
