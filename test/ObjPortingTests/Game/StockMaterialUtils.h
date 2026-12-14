#pragma once

#include "StockTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace stock_material_test
{
    template<typename Material_t> std::string TechsetOf(const Material_t& material)
    {
        REQUIRE(material.techniqueSet);
        REQUIRE(material.techniqueSet->name);
        const std::string name = material.techniqueSet->name;
        return name.starts_with(',') ? name.substr(1) : name;
    }

    template<typename Material_t> std::vector<std::pair<std::uint32_t, std::uint32_t>> BitsOf(const Material_t& material)
    {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> bits;
        for (auto i = 0u; i < material.stateBitsCount; i++)
            bits.emplace_back(material.stateBitsTable[i].loadBits.raw[0], material.stateBitsTable[i].loadBits.raw[1]);
        return bits;
    }

    template<typename Material_t> std::vector<unsigned char> EntriesOf(const Material_t& material)
    {
        const auto* entries = reinterpret_cast<const unsigned char*>(material.stateBitsEntry);
        return {entries, entries + sizeof(material.stateBitsEntry)};
    }

    template<typename Material_t> void CheckStates(const Material_t& ported, const Material_t& stock)
    {
        CHECK(TechsetOf(ported) == TechsetOf(stock));
        CHECK(ported.stateFlags == stock.stateFlags);
        CHECK(ported.cameraRegion == stock.cameraRegion);
        CHECK(EntriesOf(ported) == EntriesOf(stock));
        CHECK(BitsOf(ported) == BitsOf(stock));
    }

    template<typename Material_t> void CheckLayout(const Material_t& ported, const Material_t& stock)
    {
        REQUIRE(ported.textureCount == stock.textureCount);
        for (auto i = 0u; i < ported.textureCount; i++)
        {
            CHECK(ported.textureTable[i].nameHash == stock.textureTable[i].nameHash);
            CHECK(ported.textureTable[i].semantic == stock.textureTable[i].semantic);
        }
        REQUIRE(ported.constantCount == stock.constantCount);
        for (auto i = 0u; i < ported.constantCount; i++)
            CHECK(ported.constantTable[i].nameHash == stock.constantTable[i].nameHash);
    }

    template<typename Material_t> void CheckSameAsStock(const Material_t& ported, const Material_t& stock)
    {
        CAPTURE(ported.info.name);
        CheckStates(ported, stock);
        CheckLayout(ported, stock);
        CHECK(ported.info.gameFlags == stock.info.gameFlags);
        CHECK(ported.info.sortKey == stock.info.sortKey);
        for (auto i = 0u; i < ported.constantCount; i++)
        {
            CHECK(ported.constantTable[i].literal.x == stock.constantTable[i].literal.x);
            CHECK(ported.constantTable[i].literal.y == stock.constantTable[i].literal.y);
            CHECK(ported.constantTable[i].literal.z == stock.constantTable[i].literal.z);
            CHECK(ported.constantTable[i].literal.w == stock.constantTable[i].literal.w);
        }
    }

    template<typename MaterialAsset_t> const auto& MaterialIn(const Zone& zone, const std::string& name)
    {
        const auto* material = zone.m_pools.GetAsset<MaterialAsset_t>(name);
        REQUIRE(material);
        REQUIRE(!material->IsReference());
        return *material->Asset();
    }

    inline std::unique_ptr<Zone> LoadZone(const char* variable, const std::string& name)
    {
        return stock_test::LoadStockZone(std::filesystem::path(std::getenv(variable)) / "zone" / "english", name);
    }

    inline bool HasStock()
    {
        return std::getenv("OAT_IW3_PATH") && std::getenv("OAT_IW4_PATH");
    }

    template<typename MaterialAsset_t>
    auto* CopyMaterial(Zone& zone, const asset_type_t type, const Zone& stockZone, const std::string& stockName, const std::string& name)
    {
        const auto* info = stockZone.m_pools.GetAsset<MaterialAsset_t>(stockName);
        REQUIRE(info);
        const auto& stock = *info->Asset();
        using Material_t = std::remove_cvref_t<decltype(stock)>;
        auto& memory = zone.Memory();
        auto* copy = memory.Alloc<Material_t>();
        *copy = stock;
        copy->info.name = memory.Dup(name.c_str());
        auto* constants = memory.Alloc<std::remove_pointer_t<decltype(copy->constantTable)>>(stock.constantCount + 1u);
        std::memcpy(constants, stock.constantTable, sizeof(*constants) * stock.constantCount);
        copy->constantTable = constants;
        auto* bits = memory.Alloc<std::remove_pointer_t<decltype(copy->stateBitsTable)>>(stock.stateBitsCount);
        std::memcpy(bits, stock.stateBitsTable, sizeof(*bits) * stock.stateBitsCount);
        copy->stateBitsTable = bits;
        zone.m_pools.AddAsset(type, name, copy, info->m_dependencies, {}, {});
        return copy;
    }

} // namespace stock_material_test
