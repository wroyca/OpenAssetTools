#pragma once

#include "Game/IW3IW4/Material/AdmittedTechniques.h"
#include "SearchPath/IWD.h"
#include "SearchPath/SearchPaths.h"
#include "Zone/Zone.h"
#include "ZoneLoading.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <regex>
#include <string>
#include <vector>

namespace stock_test
{
    namespace fs = std::filesystem;

    inline const std::vector<std::string> IW3_ZONES{
        "airlift",      "ambush",      "armada",       "blackout",        "bog_a",          "cargoship",        "code_post_gfx", "code_post_gfx_mp",
        "common_mp",    "hunted",      "icbm",         "jeepride",        "killhouse",      "launchfacility_b", "mp_backlot",    "mp_bloc",
        "mp_broadcast", "mp_carentan", "mp_cargoship", "mp_convoy",       "mp_crash",       "mp_creek",         "mp_crossfire",  "mp_farm",
        "mp_strike",    "scoutsniper", "sniperescape", "village_assault", "village_defend",
    };

    inline const std::vector<std::string> IW4_ZONES{
        "af_caves",      "af_chase",    "airport",      "arcadia",     "cliffhanger",   "code_post_gfx", "code_post_gfx_mp", "co_hunted",
        "common_mp",     "contingency", "dcburning",    "dcemp",       "dc_whitehouse", "ending",        "estate",           "favela",
        "favela_escape", "gulag",       "invasion",     "mp_afghan",   "mp_boneyard",   "mp_brecourt",   "mp_checkpoint",    "mp_derail",
        "mp_estate",     "mp_favela",   "mp_highrise",  "mp_invasion", "mp_nightshift", "mp_quarry",     "mp_rundown",       "mp_rust",
        "mp_subbase",    "mp_terminal", "mp_underpass", "oilrig",      "roadkill",      "so_bridge",     "so_ghillies",      "trainer",
    };

    inline std::vector<std::string> DependencyZones(const std::string& zone)
    {
        if (zone.starts_with("code_post_gfx"))
            return {};
        if (zone == "common_mp")
            return {"code_post_gfx_mp", "localized_common_mp", "localized_code_post_gfx_mp"};
        if (zone.starts_with("mp_"))
            return {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"};
        return {"code_post_gfx", "common"};
    }

    inline std::unique_ptr<SearchPaths> LoadResources(const fs::path& mainDirectory)
    {
        std::vector<fs::path> iwds;
        for (const auto& entry : fs::directory_iterator(mainDirectory))
        {
            if (entry.path().extension() == ".iwd")
                iwds.emplace_back(entry.path());
        }

        std::ranges::sort(iwds, std::greater());
        auto searchPaths = std::make_unique<SearchPaths>();
        for (const auto& iwdPath : iwds)
        {
            auto iwd = iwd::LoadFromFile(iwdPath.string());
            REQUIRE(iwd);
            searchPaths->CommitSearchPath(std::move(iwd));
        }

        return searchPaths;
    }

    inline std::unique_ptr<SearchPaths> LoadIw4xResources(const fs::path& mainDirectory)
    {
        auto searchPaths = std::make_unique<SearchPaths>();
        for (const auto& directory : {mainDirectory / "iw4", mainDirectory})
        {
            if (!fs::is_directory(directory))
                continue;
            std::vector<fs::path> iwds;
            for (const auto& entry : fs::directory_iterator(directory))
            {
                if (entry.path().extension() == ".iwd")
                    iwds.emplace_back(entry.path());
            }
            std::ranges::sort(iwds, std::greater());
            for (const auto& iwdPath : iwds)
            {
                auto iwd = iwd::LoadFromFile(iwdPath.string());
                REQUIRE(iwd);
                searchPaths->CommitSearchPath(std::move(iwd));
            }
        }
        return searchPaths;
    }

    inline std::unique_ptr<Zone> LoadStockZone(const fs::path& zoneDirectory, const std::string& name)
    {
        auto zone = ZoneLoading::LoadZone((zoneDirectory / (name + ".ff")).string(), std::nullopt);
        REQUIRE(zone);
        return std::move(*zone);
    }

    inline void LoadIw4xStockZones(const fs::path& zoneDirectory,
                                   std::vector<std::unique_ptr<Zone>>& owned,
                                   std::vector<const Zone*>& zones,
                                   const std::initializer_list<const char*> stockNames)
    {
        std::vector<std::string> names{"../iw3/common_mp"};
        names.insert(names.end(), stockNames.begin(), stockNames.end());
        names.emplace_back("../iw4/patch_mp");
        names.emplace_back("../iw4/code_post_gfx_mp");
        for (const auto& name : names)
            zones.emplace_back(owned.emplace_back(LoadStockZone(zoneDirectory, name)).get());
    }

    inline void AddAdmittedTechniques(const fs::path& zoneDirectory, std::vector<std::unique_ptr<Zone>>& owned, std::vector<const Zone*>& zones)
    {
        std::vector<const Zone*> techniqueZones;
        for (const std::string name : {"code_post_gfx", "common", "so_ghillies", "co_hunted"})
        {
            if (fs::exists(zoneDirectory / (name + ".ff")))
                techniqueZones.emplace_back(owned.emplace_back(LoadStockZone(zoneDirectory, name)).get());
        }
        auto admitted = porting::iw3_iw4::CreateAdmittedTechniqueZone(porting::DestinationStock(zones), techniqueZones);
        if (!admitted)
            FAIL(admitted.error());
        zones.emplace_back(owned.emplace_back(std::move(*admitted)).get());
    }

    inline std::string Generalize(const std::string& error)
    {
        return std::regex_replace(error, std::regex(R"("[^"]*")"), "\"*\"");
    }
} // namespace stock_test
