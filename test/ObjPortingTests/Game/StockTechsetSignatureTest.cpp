#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/Material/TechsetDigest.h"
#include "Game/IW4/IW4.h"
#include "StockTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using namespace stock_test;

namespace
{
    const std::vector<std::string> IW3_SIGNATURE_FAMILIES{"2d",
                                                          "mc_l_sm_r0c0n0s0",
                                                          "mc_l_sm_r0c0s0",
                                                          "mc_l_sm_r0c0n0",
                                                          "mc_l_sm_r0c0",
                                                          "mc_l_sm_r0c0d0n0s0",
                                                          "mc_l_sm_r0c0d0s0",
                                                          "mc_l_sm_r0c0d0n0",
                                                          "mc_l_sm_r0c0d0",
                                                          "mc_l_sm_t0c0n0s0",
                                                          "mc_l_sm_t0c0s0",
                                                          "mc_l_sm_t0c0n0",
                                                          "mc_l_sm_t0c0",
                                                          "mc_l_sm_b0c0n0s0",
                                                          "mc_l_sm_b0c0s0",
                                                          "mc_l_sm_b0c0n0",
                                                          "mc_l_sm_b0c0",
                                                          "mc_ambient_t0c0",
                                                          "mc_unlit",
                                                          "mc_reflexsight",
                                                          "wc_l_sm_r0c0n0s0",
                                                          "wc_l_sm_r0c0s0",
                                                          "wc_l_sm_r0c0n0",
                                                          "wc_l_sm_r0c0",
                                                          "wc_l_sm_r0c0d0n0s0",
                                                          "wc_l_sm_r0c0d0s0",
                                                          "wc_l_sm_r0c0d0n0",
                                                          "wc_l_sm_r0c0d0",
                                                          "wc_l_sm_t0c0n0s0",
                                                          "wc_l_sm_t0c0s0",
                                                          "wc_l_sm_t0c0n0",
                                                          "wc_l_sm_t0c0",
                                                          "wc_l_sm_b0c0n0s0",
                                                          "wc_l_sm_b0c0s0",
                                                          "wc_l_sm_b0c0n0",
                                                          "wc_l_sm_b0c0",
                                                          "wc_l_sm_b0c0d0n0s0",
                                                          "wc_l_sm_b0c0d0s0",
                                                          "wc_l_sm_b0c0d0n0",
                                                          "wc_l_sm_b0c0d0",
                                                          "wc_unlit_multiply",
                                                          "wc_unlit_add",
                                                          "wc_unlit",
                                                          "wc_unlit_distfalloff",
                                                          "wc_sky",
                                                          "wc_water",
                                                          "mc_unlit_add",
                                                          "effect",
                                                          "effect_nofog",
                                                          "effect_add",
                                                          "effect_add_nofog",
                                                          "effect_zfeather",
                                                          "effect_zfeather_nofog",
                                                          "effect_zfeather_add",
                                                          "effect_zfeather_add_nofog",
                                                          "mc_effect",
                                                          "mc_effect_nofog",
                                                          "mc_effect_add",
                                                          "mc_effect_add_nofog"};
    const std::vector<std::string> IW4_SIGNATURE_FAMILIES{"2d",
                                                          "mc_l_sm_r0c0n0s0",
                                                          "mc_l_sm_r0c0s0",
                                                          "mc_l_sm_r0c0n0",
                                                          "mc_l_sm_r0c0",
                                                          "mc_l_sm_r0c0d0n0s0",
                                                          "mc_l_sm_r0c0d0s0",
                                                          "mc_l_sm_r0c0d0n0",
                                                          "mc_l_sm_r0c0d0",
                                                          "mc_l_sm_t0c0n0s0",
                                                          "mc_l_sm_t0c0s0",
                                                          "mc_l_sm_t0c0n0",
                                                          "mc_l_sm_t0c0",
                                                          "mc_l_sm_b0c0n0s0",
                                                          "mc_l_sm_b0c0s0",
                                                          "mc_l_sm_b0c0n0",
                                                          "mc_l_sm_b0c0",
                                                          "mc_l_sm_r0c0n0s0_nocast",
                                                          "mc_l_sm_r0c0_nocast",
                                                          "mc_l_sm_t0c0n0s0_nocast",
                                                          "mc_l_sm_t0c0_nocast",
                                                          "mc_ambient_t0c0",
                                                          "mc_ambient_t0c0_nocast",
                                                          "mc_unlit_replace_lin_nocast",
                                                          "mc_unlit_blend_lin",
                                                          "mc_reflexsight",
                                                          "wc_l_sm_r0c0n0s0",
                                                          "wc_l_sm_r0c0s0",
                                                          "wc_l_sm_r0c0n0",
                                                          "wc_l_sm_r0c0",
                                                          "wc_l_sm_r0c0d0n0s0",
                                                          "wc_l_sm_r0c0d0s0",
                                                          "wc_l_sm_r0c0d0n0",
                                                          "wc_l_sm_r0c0d0",
                                                          "wc_l_sm_t0c0n0s0",
                                                          "wc_l_sm_t0c0s0",
                                                          "wc_l_sm_t0c0n0",
                                                          "wc_l_sm_t0c0",
                                                          "wc_l_sm_b0c0n0s0",
                                                          "wc_l_sm_b0c0s0",
                                                          "wc_l_sm_b0c0n0",
                                                          "wc_l_sm_b0c0",
                                                          "wc_l_sm_b0c0d0n0s0",
                                                          "wc_l_sm_b0c0d0s0",
                                                          "wc_l_sm_b0c0d0n0",
                                                          "wc_l_sm_b0c0d0",
                                                          "wc_l_sm_r0c0n0s0_nocast",
                                                          "wc_l_sm_r0c0s0_nocast",
                                                          "wc_l_sm_r0c0n0_nocast",
                                                          "wc_l_sm_r0c0_nocast",
                                                          "wc_unlit_multiply_lin",
                                                          "wc_unlit_add_lin",
                                                          "wc_unlit_replace_lin_nocast",
                                                          "wc_unlit_blend_lin",
                                                          "wc_unlit_distfalloff_replace",
                                                          "wc_sky",
                                                          "wc_water",
                                                          "mc_unlit_add_lin",
                                                          "effect_blend",
                                                          "effect_blend_nofog",
                                                          "effect_replace_lin",
                                                          "effect_add",
                                                          "effect_add_nofog",
                                                          "effect_screen",
                                                          "effect_screen_nofog",
                                                          "effect_zfeather_blend",
                                                          "effect_zfeather_blend_nofog",
                                                          "effect_zfeather_add",
                                                          "effect_zfeather_add_nofog",
                                                          "effect_zfeather_screen",
                                                          "effect_zfeather_screen_nofog",
                                                          "mc_effect_blend",
                                                          "mc_effect_blend_nofog",
                                                          "mc_effect_replace_lin",
                                                          "mc_effect_replace",
                                                          "mc_effect_add",
                                                          "mc_effect_add_nofog",
                                                          "mc_effect_screen",
                                                          "mc_effect_screen_nofog"};

    std::vector<std::string> ZonesOf(const fs::path& zoneDirectory)
    {
        std::vector<std::string> zones;
        for (const auto& entry : fs::directory_iterator(zoneDirectory))
        {
            if (entry.path().extension() == ".ff")
                zones.emplace_back(entry.path().stem().string());
        }
        std::ranges::sort(zones);
        if (const auto* only = std::getenv("OAT_SURVEY_ZONES"))
        {
            std::vector<std::string> names;
            for (const auto& part : std::views::split(std::string_view(only), ','))
                names.emplace_back(std::string_view(part));
            std::erase_if(zones,
                          [&names](const std::string& zone)
                          {
                              return std::ranges::find(names, zone) == names.end();
                          });
        }
        return zones;
    }

    std::optional<std::string> CheckFamily(const std::string& family, const IW3::MaterialTechniqueSet& techset, const porting::AssetLookup&)
    {
        if (family == "2d")
            return porting::iw3_iw4::Check2dTechset(techset);
        for (const auto* candidate : porting::iw3_iw4::FindIw3LitFamilies(family.c_str()))
        {
            if (auto error = porting::iw3_iw4::CheckLitTechset(techset, *candidate))
                return std::format("as the source of {}: {}", candidate->m_iw4_techset, *error);
        }
        return std::nullopt;
    }

    std::optional<std::string> CheckFamily(const std::string& family, const IW4::MaterialTechniqueSet& techset, const porting::AssetLookup& lookup)
    {
        if (family == "2d")
            return porting::iw3_iw4::Check2dTechset(techset, lookup);
        return porting::iw3_iw4::CheckLitTechset(techset, *porting::iw3_iw4::FindIw4LitFamily(family.c_str()), lookup);
    }

    template<typename TechsetAsset_t> void CheckStockSignatures(const char* environmentVariable, const std::vector<std::string>& families)
    {
        const auto* root = std::getenv(environmentVariable);
        if (!root)
            SKIP(std::format("{} is not set", environmentVariable));

        const fs::path zoneDirectory = fs::path(root) / "zone" / "english";
        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;
        std::map<std::string, unsigned> checked;
        std::map<std::string, unsigned> fogForms;

        auto shardIndex = 0u;
        auto shardCount = 1u;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            shardIndex = static_cast<unsigned>(std::stoul(text.substr(0, text.find('/'))));
            shardCount = static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)));
        }

        auto zoneIndex = 0u;
        for (const auto& zoneName : ZonesOf(zoneDirectory))
        {
            if (zoneIndex++ % shardCount != shardIndex)
                continue;
            CAPTURE(zoneName);
            const auto zone = LoadStockZone(zoneDirectory, zoneName);
            std::vector<const Zone*> lookupZones{zone.get()};
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency && fs::exists(zoneDirectory / (dependencyName + ".ff")))
                    dependency = LoadStockZone(zoneDirectory, dependencyName);
                if (dependency)
                    lookupZones.emplace_back(dependency.get());
            }

            const porting::AssetLookup lookup = [&lookupZones](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
            {
                for (const auto* lookupZone : lookupZones)
                {
                    const auto* asset = lookupZone->m_pools.GetAsset(type, name);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                return nullptr;
            };

            for (const auto& family : families)
            {
                const auto* techset = zone->m_pools.template GetAsset<TechsetAsset_t>(family);
                if (!techset || techset->IsReference())
                    continue;

                CAPTURE(family);
                const auto error = CheckFamily(family, *techset->Asset(), lookup);
                if (error)
                    std::cout << std::format("{} {}: {}\n", zoneName, family, *error);
                CHECK(!error);
                checked[family]++;

                if constexpr (std::is_same_v<TechsetAsset_t, IW4::AssetTechniqueSet>)
                {
                    const auto* litFamily = porting::iw3_iw4::FindIw4LitFamily(family.c_str());
                    if (!litFamily)
                        continue;
                    const auto fogTypes = porting::iw3_iw4::Iw4FogTypes(*techset->Asset(), lookup);
                    REQUIRE(fogTypes);
                    std::optional<unsigned> worldFogTypes;
                    for (const auto* world : zone->m_pools.template PoolAssets<IW4::AssetGfxWorld>())
                    {
                        if (!world->IsReference())
                            worldFogTypes = static_cast<unsigned char>(world->Asset()->fogTypesAllowed);
                    }
                    const auto shared = zoneName.starts_with("common") || zoneName.starts_with("code_");
                    if (!litFamily->m_sun_fog)
                        CHECK(*fogTypes == 1);
                    else if (worldFogTypes)
                        CHECK(*fogTypes == *worldFogTypes);
                    else if (shared)
                        CHECK(porting::iw3_iw4::AcceptedWorldFogTypes(*litFamily, *fogTypes) == porting::iw3_iw4::ALL_WORLD_FOG_TYPES);
                    fogForms[std::format("{} fog types {} in {}", family, *fogTypes, worldFogTypes ? "maps" : shared ? "shared zones" : "other zones")]++;
                }
            }
        }

        for (const auto& [family, count] : checked)
            std::cout << std::format("{}: {} stock technique sets checked\n", family, count);
        for (const auto& [form, count] : fogForms)
            std::cout << std::format("FOGFORM {}: {}\n", form, count);
    }

    TEST_CASE("Stock IW3 technique sets match their recorded signatures", "[.stock][porting][iw3][material][techset][zoneshard]")
    {
        CheckStockSignatures<IW3::AssetTechniqueSet>("OAT_IW3_PATH", IW3_SIGNATURE_FAMILIES);
    }

    TEST_CASE("Stock IW4 technique sets match their recorded signatures", "[.stock][porting][iw4][material][techset][zoneshard]")
    {
        CheckStockSignatures<IW4::AssetTechniqueSet>("OAT_IW4_PATH", IW4_SIGNATURE_FAMILIES);
    }

    template<typename TechsetAsset_t> void PrintTechsetDigests(const char* environmentVariable, const std::string& game)
    {
        const auto* root = std::getenv(environmentVariable);
        if (!root)
            SKIP(std::format("{} is not set", environmentVariable));

        const auto* only = std::getenv("OAT_SURVEY_TECHSETS");
        if (!only)
            SKIP("OAT_SURVEY_TECHSETS is not set");
        std::vector<std::string> names;
        for (const auto& part : std::views::split(std::string_view(only), ','))
            names.emplace_back(std::string_view(part));

        const fs::path zoneDirectory = fs::path(root) / "zone" / "english";
        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;
        for (const auto& zoneName : ZonesOf(zoneDirectory))
        {
            const auto zone = LoadStockZone(zoneDirectory, zoneName);
            std::vector<const Zone*> lookupZones{zone.get()};
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency && fs::exists(zoneDirectory / (dependencyName + ".ff")))
                    dependency = LoadStockZone(zoneDirectory, dependencyName);
                if (dependency)
                    lookupZones.emplace_back(dependency.get());
            }
            const porting::AssetLookup lookup = [&lookupZones](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
            {
                for (const auto* lookupZone : lookupZones)
                {
                    const auto* asset = lookupZone->m_pools.GetAsset(type, name);
                    if (asset && !asset->IsReference())
                        return asset;
                }
                return nullptr;
            };

            std::vector<std::string> zoneNames = names;
            if (std::string_view(only).starts_with('~'))
            {
                const std::regex pattern(only + 1);
                zoneNames.clear();
                for (const auto* asset : zone->m_pools.template PoolAssets<TechsetAsset_t>())
                {
                    if (!asset->IsReference() && std::regex_search(asset->m_name, pattern))
                        zoneNames.emplace_back(asset->m_name);
                }
            }
            for (const auto& name : zoneNames)
            {
                const auto* techset = zone->m_pools.template GetAsset<TechsetAsset_t>(name);
                if (!techset || techset->IsReference())
                    continue;
                std::expected<std::string, std::string> digest;
                if constexpr (std::is_same_v<TechsetAsset_t, IW3::AssetTechniqueSet>)
                    digest = porting::iw3_iw4::TechsetDigest(*techset->Asset());
                else
                    digest = porting::iw3_iw4::TechsetDigest(*techset->Asset(), lookup);
                std::cout << std::format("TECHSETDIGEST\t{}\t{}\t{}\t{}\n", game, zoneName, name, digest ? *digest : "error: " + digest.error());
                for (auto t = 0u; t < std::size(techset->Asset()->techniques); t++)
                {
                    const auto* technique = techset->Asset()->techniques[t];
                    if (!technique)
                        continue;
                    std::string passes;
                    for (auto p = 0u; p < technique->passCount; p++)
                    {
                        const auto& pass = technique->passArray[p];
                        const auto shaderName = [](const auto* shader) -> std::string
                        {
                            return shader && shader->name ? std::string(shader->name[0] == ',' ? shader->name + 1 : shader->name) : "-";
                        };
                        std::string routing;
                        if (pass.vertexDecl)
                        {
                            for (auto r = 0u; r < static_cast<unsigned>(pass.vertexDecl->streamCount); r++)
                                routing += std::format("{}>{},", pass.vertexDecl->routing.data[r].source, pass.vertexDecl->routing.data[r].dest);
                        }
                        std::string args;
                        const auto argCount = static_cast<unsigned>(static_cast<unsigned char>(pass.perPrimArgCount))
                                              + static_cast<unsigned char>(pass.perObjArgCount) + static_cast<unsigned char>(pass.stableArgCount);
                        for (auto a = 0u; a < argCount; a++)
                        {
                            const auto& arg = pass.args[a];
                            if (arg.type == 3 || arg.type == 5)
                                args += std::format("t{}d{}c{},", arg.type, arg.dest, arg.u.codeConst.index);
                            else if (arg.type == 1 || arg.type == 7)
                                args += std::format("t{}d{}lit({},{},{},{}),",
                                                    arg.type,
                                                    arg.dest,
                                                    (*arg.u.literalConst)[0],
                                                    (*arg.u.literalConst)[1],
                                                    (*arg.u.literalConst)[2],
                                                    (*arg.u.literalConst)[3]);
                            else
                                args += std::format("t{}d{}h{:08x},", arg.type, arg.dest, arg.u.nameHash);
                        }
                        passes += std::format(" [vs={} ps={} cs={} route={} args={}]",
                                              shaderName(pass.vertexShader),
                                              shaderName(pass.pixelShader),
                                              static_cast<unsigned>(static_cast<unsigned char>(pass.customSamplerFlags)),
                                              routing,
                                              args);
                    }
                    std::cout << std::format(
                        "TECHSETDESC\t{}\t{}\t{}\t{}\t{}{}\n", game, name, t, technique->name ? technique->name : "-", technique->flags, passes);
                }

                const auto* directory = std::getenv("OAT_SURVEY_SHADER_DIR");
                if (!directory)
                    continue;
                for (const auto* technique : techset->Asset()->techniques)
                {
                    if (!technique || !technique->name)
                        continue;
                    for (auto p = 0u; p < technique->passCount; p++)
                    {
                        const auto& pass = technique->passArray[p];
                        const auto write = [directory, &game, technique, p](const char* kind, const auto* shader)
                        {
                            if (!shader || !shader->prog.loadDef.program || shader->prog.loadDef.programSize == 0)
                                return;
                            std::ofstream out(fs::path(directory) / std::format("{}.{}.{}.{}.bin", game, technique->name, p, kind), std::ios::binary);
                            out.write(reinterpret_cast<const char*>(shader->prog.loadDef.program),
                                      static_cast<std::streamsize>(shader->prog.loadDef.programSize * 4u));
                        };
                        if constexpr (std::is_same_v<TechsetAsset_t, IW3::AssetTechniqueSet>)
                        {
                            write("ps", pass.pixelShader);
                            write("vs", pass.vertexShader);
                        }
                        else
                        {
                            const auto resolve = [&lookup](const auto* shader, const asset_type_t type) -> decltype(shader)
                            {
                                if (!shader || !shader->name || shader->name[0] != ',')
                                    return shader;
                                const auto* asset = lookup(type, shader->name + 1);
                                return asset ? static_cast<decltype(shader)>(asset->m_ptr) : nullptr;
                            };
                            write("ps", resolve(pass.pixelShader, IW4::ASSET_TYPE_PIXELSHADER));
                            write("vs", resolve(pass.vertexShader, IW4::ASSET_TYPE_VERTEXSHADER));
                        }
                    }
                }
            }
        }
    }

    template<typename MaterialAsset_t> void PrintMaterialStates(const char* environmentVariable, const std::string& game)
    {
        const auto* root = std::getenv(environmentVariable);
        const auto* only = std::getenv("OAT_SURVEY_MATERIALS");
        if (!root || !only)
            return;
        const std::regex pattern(only);
        const fs::path zoneDirectory = fs::path(root) / "zone" / "english";
        std::set<std::string> seen;
        for (const auto& zoneName : ZonesOf(zoneDirectory))
        {
            const auto zone = LoadStockZone(zoneDirectory, zoneName);
            for (const auto* asset : zone->m_pools.template PoolAssets<MaterialAsset_t>())
            {
                if (asset->IsReference() || !std::regex_search(asset->m_name, pattern) || !seen.emplace(asset->m_name).second)
                    continue;
                const auto& material = *asset->Asset();
                std::string entries;
                for (auto i = 0u; i < std::size(material.stateBitsEntry); i++)
                {
                    const auto entry = static_cast<unsigned char>(material.stateBitsEntry[i]);
                    if (entry != 0xff)
                        entries +=
                            std::format("{}:{:08x}/{:08x} ", i, material.stateBitsTable[entry].loadBits.raw[0], material.stateBitsTable[entry].loadBits.raw[1]);
                }
                std::string textures;
                for (auto i = 0u; i < material.textureCount; i++)
                {
                    const auto& texture = material.textureTable[i];
                    textures += std::format("{:08x}/{}/{:02x}/{} ",
                                            texture.nameHash,
                                            static_cast<unsigned>(texture.semantic),
                                            static_cast<unsigned>(*reinterpret_cast<const unsigned char*>(&texture.samplerState)),
                                            texture.semantic != 11 && texture.u.image && texture.u.image->name ? texture.u.image->name : "-");
                }
                std::string constants;
                for (auto i = 0u; i < material.constantCount; i++)
                {
                    const auto& constant = material.constantTable[i];
                    constants += std::format("{}=({},{},{},{}) ",
                                             std::string(constant.name, strnlen(constant.name, sizeof(constant.name))),
                                             constant.literal.x,
                                             constant.literal.y,
                                             constant.literal.z,
                                             constant.literal.w);
                }
                std::cout << std::format("MATSTATE\t{}\t{}\t{}\t{}\tsort={} flags={:#x} stateFlags={:#x} region={} surf={:#x}\t{}\t{}\t{}\n",
                                         game,
                                         zoneName,
                                         asset->m_name,
                                         material.techniqueSet && material.techniqueSet->name ? material.techniqueSet->name : "-",
                                         static_cast<unsigned>(material.info.sortKey),
                                         static_cast<unsigned>(material.info.gameFlags),
                                         static_cast<unsigned>(material.stateFlags),
                                         static_cast<unsigned>(material.cameraRegion),
                                         static_cast<unsigned>(material.info.surfaceTypeBits),
                                         entries,
                                         textures,
                                         constants);
            }
        }
    }

    TEST_CASE("Stock material states", "[.stock][porting][iw3][iw4][material][survey]")
    {
        PrintMaterialStates<IW3::AssetMaterial>("OAT_IW3_PATH", "iw3");
        PrintMaterialStates<IW4::AssetMaterial>("OAT_IW4_PATH", "iw4");
    }

    TEST_CASE("Stock technique set digests", "[.stock][porting][iw3][iw4][material][techset][survey]")
    {
        PrintTechsetDigests<IW3::AssetTechniqueSet>("OAT_IW3_PATH", "iw3");
        PrintTechsetDigests<IW4::AssetTechniqueSet>("OAT_IW4_PATH", "iw4");
    }
} // namespace
