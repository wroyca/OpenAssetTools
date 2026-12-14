#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/Material/TechsetDigest.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    std::string_view WithoutReference(const char* name)
    {
        const std::string_view text(name ? name : "");
        return text.starts_with(',') ? text.substr(1) : text;
    }

    struct Iw4Stock
    {
        std::vector<std::unique_ptr<Zone>> m_zones;
        std::unique_ptr<Zone> m_iw4x;

        porting::DestinationStock Stock(const bool iw4x, const bool isolated = true) const
        {
            std::vector<const Zone*> zones;
            for (const auto& zone : m_zones)
                zones.emplace_back(zone.get());
            if (iw4x)
                zones.emplace_back(m_iw4x.get());
            auto stock = isolated ? porting::DestinationStock(zones) : ComparisonStock(zones);
            return iw4x ? stock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities()) : stock;
        }
    };

    Iw4Stock LoadIw4Stock(const fs::path& zoneDirectory)
    {
        Iw4Stock stock;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            stock.m_zones.emplace_back(LoadStockZone(zoneDirectory, name));
        auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(stock.Stock(false));
        if (!iw4x)
            FAIL(iw4x.error());
        stock.m_iw4x = std::move(*iw4x);
        return stock;
    }

    porting::AssetLookup StockLookup(const porting::DestinationStock& stock)
    {
        return [&stock](const asset_type_t type, const std::string& name)
        {
            return stock.Find(type, name);
        };
    }

    const IW4::MaterialPixelShader* ResolvePixelShader(const IW4::MaterialPixelShader* shader, const porting::DestinationStock& stock)
    {
        if (shader && shader->name && shader->name[0] == ',')
        {
            const auto* resolved = stock.Find(IW4::ASSET_TYPE_PIXELSHADER, shader->name + 1);
            return resolved ? static_cast<const IW4::MaterialPixelShader*>(resolved->m_ptr) : nullptr;
        }
        return shader;
    }

    template<typename Material_t> const Material_t* SurfaceMaterial(const auto& model, const std::string_view name)
    {
        for (auto i = 0u; i < model.numsurfs; i++)
        {
            const auto* material = model.materialHandles[i];
            if (material && WithoutReference(material->info.name) == name)
                return material;
        }
        return nullptr;
    }

    TEST_CASE("The IW4x skin technique set scales the reflection probe of every lit pass by envMapParms w", "[porting][iw4][material][iw4x][stockzones]")
    {
        const auto* root = std::getenv("OAT_IW4_PATH");
        if (!root)
            SKIP("OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(root) / "zone" / "english");
        const auto destinationStock = stock.Stock(true);
        const auto* skinAsset = destinationStock.Find(IW4::ASSET_TYPE_TECHNIQUE_SET, porting::iw3_iw4::IW4X_SKIN_TECHSET);
        const auto* baseAsset = destinationStock.Find(IW4::ASSET_TYPE_TECHNIQUE_SET, porting::iw3_iw4::IW4X_SKIN_BASE_TECHSET);
        REQUIRE(skinAsset);
        REQUIRE(baseAsset);
        const auto& skin = *static_cast<const IW4::MaterialTechniqueSet*>(skinAsset->m_ptr);
        const auto& base = *static_cast<const IW4::MaterialTechniqueSet*>(baseAsset->m_ptr);
        CHECK(std::string_view(skin.name) == "mc_l_sm_skin_r0c0n0s0");
        CHECK(!porting::iw3_iw4::FindIw3LitFamily("mc_l_sm_r0c0n0s0p0"));

        const auto lookup = StockLookup(destinationStock);
        const auto digest = porting::iw3_iw4::TechsetDigest(skin, lookup);
        REQUIRE(digest);
        UNSCOPED_INFO(std::format("IW4x skin digest {}", *digest));
        const auto* family = porting::iw3_iw4::FindIw4LitFamily(skin.name);
        REQUIRE(family);
        CHECK(family->m_skin);
        CHECK(!porting::iw3_iw4::CheckLitTechset(skin, *family, lookup));

        auto patched = 0u;
        auto kept = 0u;
        for (auto t = 0u; t < std::extent_v<decltype(skin.techniques)>; t++)
        {
            CAPTURE(t);
            REQUIRE((skin.techniques[t] == nullptr) == (base.techniques[t] == nullptr));
            if (!skin.techniques[t])
                continue;
            const auto& skinTechnique = *skin.techniques[t];
            const auto& baseTechnique = *base.techniques[t];
            REQUIRE(skinTechnique.passCount == baseTechnique.passCount);
            auto changed = false;
            for (auto p = 0u; p < skinTechnique.passCount; p++)
            {
                const auto& skinPass = skinTechnique.passArray[p];
                const auto& basePass = baseTechnique.passArray[p];
                CHECK(skinPass.vertexShader == basePass.vertexShader);
                CHECK(skinPass.vertexDecl == basePass.vertexDecl);
                CHECK(skinPass.args == basePass.args);
                const auto* skinShader = ResolvePixelShader(skinPass.pixelShader, destinationStock);
                const auto* baseShader = ResolvePixelShader(basePass.pixelShader, destinationStock);
                REQUIRE(skinShader);
                REQUIRE(baseShader);
                if (skinShader == baseShader)
                {
                    kept++;
                    continue;
                }

                patched++;
                changed = true;
                const std::span skinProgram(skinShader->prog.loadDef.program, skinShader->prog.loadDef.programSize);
                const std::span baseProgram(baseShader->prog.loadDef.program, baseShader->prog.loadDef.programSize);
                REQUIRE(skinProgram.size() == baseProgram.size() + 4u);
                auto first = 0u;
                while (skinProgram[first] == baseProgram[first])
                    first++;
                auto inserted = false;
                for (auto at = 0u; at <= first && !inserted; at++)
                {
                    inserted = skinProgram[at] == 0x03000005u && (skinProgram[at + 3] & 0xFFFFF800u) == 0xA0FF0000u
                               && std::ranges::equal(skinProgram.subspan(at + 4u), baseProgram.subspan(at));
                }
                CHECK(inserted);
                CHECK(std::string_view(skinShader->name) == *porting::iw3_iw4::Iw4xSkinName(baseShader->name));
            }
            CHECK(std::string_view(skinTechnique.name) == (changed ? *porting::iw3_iw4::Iw4xSkinName(baseTechnique.name) : std::string(baseTechnique.name)));
        }
        CHECK(patched == 28u);
        CHECK(kept > 0u);
    }

    TEST_CASE("A stock IW3 skin material needs the IW4x stock to port to IW4", "[porting][iw3][iw4][material][iw4x][stockzones]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        if (!sourceRoot || !destinationRoot)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const auto stock = LoadIw4Stock(fs::path(destinationRoot) / "zone" / "english");
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");
        std::vector<std::unique_ptr<Zone>> dependencies;
        std::vector<const Zone*> dependencyPointers;
        for (const auto& name : DependencyZones("common_mp"))
            dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(sourceZoneDirectory, name)).get());
        const auto source = LoadStockZone(sourceZoneDirectory, "common_mp");
        const porting::SourceScope scope(*source, dependencyPointers, resources.get());

        {
            const auto plainStock = stock.Stock(false);
            Destination destination(GameId::IW4, "mod");
            porting::AssetPorter porter(scope, destination.m_context, plainStock);
            const auto material = porter.Port<IW3::AssetMaterial>("mc/mtl_marine_glove");
            REQUIRE(!material);
            CHECK(material.error().find("mc_l_sm_skin_r0c0n0s0") != std::string::npos);
            CHECK(material.error().find("IW4x skin technique set capability") != std::string::npos);
        }

        {
            std::vector<const Zone*> zones;
            for (const auto& zone : stock.m_zones)
                zones.emplace_back(zone.get());
            zones.emplace_back(stock.m_iw4x.get());
            const porting::DestinationStock undeclared(zones);
            Destination destination(GameId::IW4, "mod");
            porting::AssetPorter porter(scope, destination.m_context, undeclared);
            const auto material = porter.Port<IW3::AssetMaterial>("mc/mtl_marine_glove");
            REQUIRE(!material);
            CHECK(material.error().find("IW4x skin technique set capability") != std::string::npos);
        }

        const auto iw4xStock = stock.Stock(true);
        Destination destination(GameId::IW4, "mod", true);
        {
            porting::AssetPorter porter(scope, destination.m_context, iw4xStock);
            const auto material = porter.Port<IW3::AssetMaterial>("mc/mtl_marine_glove");
            if (!material)
                FAIL(material.error());
            REQUIRE(porter.RuntimeRequirements().size() == 1u);
            CHECK(porter.RuntimeRequirements()[0].m_capability == porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE);
            CHECK(porter.RuntimeRequirements()[0].m_asset_name == "mc/mtl_marine_glove");
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* material = loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/mtl_marine_glove");
        REQUIRE(material);
        REQUIRE(material->Asset()->techniqueSet);
        CHECK(WithoutReference(material->Asset()->techniqueSet->name) == "mc_l_sm_skin_r0c0n0s0");
        REQUIRE(material->Asset()->constantCount == 2);
        const auto& env = material->Asset()->constantTable[0].literal;
        CHECK(std::array{env.x, env.y, env.z, env.w} == std::array{0.05f, 1.0f, 0.05f, 0.3f});
    }

    TEST_CASE("The IW3 view hands port to IW4x and back to IW3 after the source zones are gone", "[porting][iw3][iw4][xmodel][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path iw3Zones = fs::path(iw3Root) / "zone" / "english";
        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto iw4xStock = stock.Stock(true, false);

        Destination iw4Destination(GameId::IW4, "mod", true);
        {
            const auto resources = LoadResources(fs::path(iw3Root) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones("common_mp"))
                dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw3Zones, name)).get());
            const auto source = LoadStockZone(iw3Zones, "common_mp");
            const porting::SourceScope scope(*source, dependencyPointers, resources.get());
            porting::AssetPorter porter(scope, iw4Destination.m_context, iw4xStock);
            const auto model = porter.Port<IW3::AssetXModel>("viewmodel_base_viewhands");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto iw4Zone = WriteAndLoad(iw4Destination);
        const auto* iw4Model = iw4Zone->m_pools.GetAsset<IW4::AssetXModel>("viewmodel_base_viewhands");
        REQUIRE(iw4Model);
        const auto* glove = SurfaceMaterial<IW4::Material>(*iw4Model->Asset(), "mc/mtl_marine_glove");
        REQUIRE(glove);
        CHECK(WithoutReference(glove->techniqueSet->name) == "mc_l_sm_skin_r0c0n0s0");

        std::vector<const Zone*> iw4Dependencies;
        for (const auto& zone : stock.m_zones)
            iw4Dependencies.emplace_back(zone.get());
        iw4Dependencies.emplace_back(stock.m_iw4x.get());
        std::vector<std::unique_ptr<Zone>> iw3Stock;
        std::vector<const Zone*> iw3StockPointers;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            iw3StockPointers.emplace_back(iw3Stock.emplace_back(LoadStockZone(iw3Zones, name)).get());
        const auto iw3DestinationStock = ComparisonStock(iw3StockPointers);

        Destination iw3Destination(GameId::IW3, "mod", true);
        {
            const auto iwd = LoadWrittenIwd(iw4Destination);
            const porting::SourceScope scope(*iw4Zone, iw4Dependencies, iwd.get());
            porting::AssetPorter porter(scope, iw3Destination.m_context, iw3DestinationStock);
            const auto model = porter.Port<IW4::AssetXModel>("viewmodel_base_viewhands");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto iw3Zone = WriteAndLoad(iw3Destination);
        const auto* iw3Model = iw3Zone->m_pools.GetAsset<IW3::AssetXModel>("viewmodel_base_viewhands");
        REQUIRE(iw3Model);
        const auto* iw3Glove = SurfaceMaterial<IW3::Material>(*iw3Model->Asset(), "mc/mtl_marine_glove");
        REQUIRE(iw3Glove);
        CHECK(WithoutReference(iw3Glove->techniqueSet->name) == "mc_l_sm_skin_r0c0n0s0");
        REQUIRE(iw3Glove->constantCount == 2);
        const auto& env = iw3Glove->constantTable[0].literal;
        CHECK(std::array{env.x, env.y, env.z, env.w} == std::array{0.2f, 4.0f, 0.05f, 0.625f});
    }

    TEST_CASE("The IW4 view hands port to IW3 with the probe exponent of their glove dropped", "[porting][iw4][iw3][xmodel][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path iw3Zones = fs::path(iw3Root) / "zone" / "english";
        const fs::path iw4Zones = fs::path(iw4Root) / "zone" / "english";
        std::vector<std::unique_ptr<Zone>> iw3Stock;
        std::vector<const Zone*> iw3StockPointers;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            iw3StockPointers.emplace_back(iw3Stock.emplace_back(LoadStockZone(iw3Zones, name)).get());
        const auto stock = ComparisonStock(iw3StockPointers);

        Destination destination(GameId::IW3, "mod", true);
        {
            const auto resources = LoadResources(fs::path(iw4Root) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones("common_mp"))
                dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw4Zones, name)).get());
            const auto source = LoadStockZone(iw4Zones, "common_mp");
            const porting::SourceScope scope(*source, dependencyPointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto model = porter.Port<IW4::AssetXModel>("viewmodel_base_viewhands");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* model = loadedZone->m_pools.GetAsset<IW3::AssetXModel>("viewmodel_base_viewhands");
        REQUIRE(model);
        const auto* glove = SurfaceMaterial<IW3::Material>(*model->Asset(), "mc/mtl_us_army_glove");
        REQUIRE(glove);
        CHECK(WithoutReference(glove->techniqueSet->name) == "mc_l_sm_r0c0n0s0");
        REQUIRE(glove->constantCount == 2);
        const auto& env = glove->constantTable[0].literal;
        CHECK(std::array{env.x, env.y, env.z, env.w} == std::array{2.0f, 20.0f, 2.5f, 0.625f});
    }
} // namespace
