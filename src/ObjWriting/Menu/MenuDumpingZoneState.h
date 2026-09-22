#pragma once
#include "Dumping/IZoneAssetDumperState.h"

#include <cstddef>
#include <map>
#include <set>

namespace menu
{
    class MenuDumpingZoneState final : public IZoneAssetDumperState
    {
    public:
        class MenuDumpingState
        {
        public:
            std::string m_path;
            const void* m_alias_menu_list;

            MenuDumpingState(std::string path, const void* aliasMenuList);
        };

        std::map<const void*, MenuDumpingState> m_menu_dumping_state_map;
        std::set<std::size_t> m_registered_strings;
        std::set<std::size_t> m_registered_static_dvars;
        bool m_supporting_data_checked = false;

        void CreateMenuDumpingState(const void* menuDef, std::string path, const void* aliasMenuList);
    };
} // namespace menu
