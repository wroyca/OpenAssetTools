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
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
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
                                                          "wc_water"};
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
                                                          "wc_water"};

    std::vector<std::string> ZonesOf(const fs::path& zoneDirectory)
    {
        std::vector<std::string> zones;
        for (const auto& entry : fs::directory_iterator(zoneDirectory))
        {
            if (entry.path().extension() == ".ff")
                zones.emplace_back(entry.path().stem().string());
        }
        std::ranges::sort(zones);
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

        for (const auto& zoneName : ZonesOf(zoneDirectory))
        {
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

    TEST_CASE("Stock IW3 technique sets match their recorded signatures", "[.stock][porting][iw3][material][techset]")
    {
        CheckStockSignatures<IW3::AssetTechniqueSet>("OAT_IW3_PATH", IW3_SIGNATURE_FAMILIES);
    }

    TEST_CASE("Stock IW4 technique sets match their recorded signatures", "[.stock][porting][iw4][material][techset]")
    {
        CheckStockSignatures<IW4::AssetTechniqueSet>("OAT_IW4_PATH", IW4_SIGNATURE_FAMILIES);
    }
} // namespace
