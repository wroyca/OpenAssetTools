#include "Game/IW5/IW5.h"
#include "Game/IW5/Localize/LocalizeFilesIW5.h"
#include "Zone/Zone.h"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace IW5;

namespace test::game::iw5::localize_files
{
    XAssetInfoGeneric* AddListed(Zone& zone, const asset_type_t type, const std::string& name)
    {
        auto* asset = zone.m_pools.AddAsset(type, name, nullptr, {}, {}, {});
        zone.m_asset_list.emplace_back(asset);

        return asset;
    }

    std::vector<std::string> NamesOf(const LocalizeFile& file)
    {
        std::vector<std::string> names;
        for (const auto* entry : file.m_entries)
            names.emplace_back(entry->m_name);

        return names;
    }

    TEST_CASE("IW5: localize files follow the runs of the asset list", "[iw5][localize]")
    {
        Zone zone("test", 0, GameId::IW5, GamePlatform::PC);
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "MP_A");
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "MP_B");
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "MPUI_C");
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "MP_PATCH_D");
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "MP_PATCH_E");

        const auto files = GetLocalizeFiles(zone);

        REQUIRE(files.size() == 3u);
        REQUIRE(files[0].m_name == "mp");
        REQUIRE(NamesOf(files[0]) == std::vector<std::string>{"MP_A", "MP_B"});
        REQUIRE(files[1].m_name == "mpui");
        REQUIRE(NamesOf(files[1]) == std::vector<std::string>{"MPUI_C"});
        REQUIRE(files[2].m_name == "mp_patch");
        REQUIRE(NamesOf(files[2]) == std::vector<std::string>{"MP_PATCH_D", "MP_PATCH_E"});
    }

    TEST_CASE("IW5: another asset ends a localize file", "[iw5][localize]")
    {
        Zone zone("test", 0, GameId::IW5, GamePlatform::PC);
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "PLATFORM_A");
        AddListed(zone, ASSET_TYPE_MATERIAL, "white");
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "PLATFORM_B");
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "PLATFORM_C");

        const auto files = GetLocalizeFiles(zone);

        REQUIRE(files.size() == 2u);
        REQUIRE(files[0].m_name == "platform");
        REQUIRE(NamesOf(files[0]) == std::vector<std::string>{"PLATFORM_A"});
        REQUIRE(files[1].m_name == "platform_2");
        REQUIRE(NamesOf(files[1]) == std::vector<std::string>{"PLATFORM_B", "PLATFORM_C"});
    }

    TEST_CASE("IW5: unlisted localize entries follow the listed ones", "[iw5][localize]")
    {
        Zone zone("test", 0, GameId::IW5, GamePlatform::PC);
        zone.m_pools.AddAsset(ASSET_TYPE_LOCALIZE_ENTRY, "MENU_UNLISTED", nullptr, {}, {}, {});
        AddListed(zone, ASSET_TYPE_LOCALIZE_ENTRY, "EXE_LISTED");

        const auto names = GetLocalizeFileNames(zone);
        const auto files = GetLocalizeFiles(zone);

        REQUIRE(files.size() == 2u);
        REQUIRE(NamesOf(files[0]) == std::vector<std::string>{"EXE_LISTED"});
        REQUIRE(NamesOf(files[1]) == std::vector<std::string>{"MENU_UNLISTED"});
        REQUIRE(names.size() == 2u);
        REQUIRE(names.at(zone.m_asset_list.front()) == "exe");
    }
} // namespace test::game::iw5::localize_files
