#pragma once

#include "Asset/IZoneAssetCreationState.h"
#include "Game/IW4/IW4.h"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace IW4
{
    class MenuConversionZoneState final : public IZoneAssetCreationState
    {
    public:
        MenuConversionZoneState();
        void Inject(ZoneAssetCreationInjection& inject) override;

        Statement_s* FindFunction(const std::string& functionName);

        Statement_s* AddFunction(const std::string& functionName, Statement_s* function);
        size_t AddStaticDvar(const std::string& dvarName);
        const char* AddString(const std::string& str);
        Statement_s* FindStatement(const std::string& content) const;
        void AddStatement(std::string content, Statement_s* statement);

        void AddLoadedFile(std::string loadedFileName, std::vector<XAssetInfo<menuDef_t>*> menusOfFile);

        void FinalizeSupportingData();

        std::unordered_map<std::string, std::vector<XAssetInfo<menuDef_t>*>> m_menus_by_filename;
        std::unordered_map<std::string, std::vector<std::string>> m_menus_to_load_by_filename;
        std::unordered_map<std::string, std::vector<size_t>> m_menus_to_load_positions_by_filename;
        ExpressionSupportingData* m_supporting_data;
        bool m_supporting_data_seeded = false;
        std::set<size_t> m_null_function_indices;

    private:
        Zone* m_zone;
        std::vector<Statement_s*> m_functions;
        std::unordered_map<std::string, Statement_s*> m_function_by_name;

        std::vector<StaticDvar*> m_static_dvars;
        std::unordered_map<std::string, size_t> m_dvars_by_name;

        std::vector<const char*> m_strings;
        std::unordered_map<std::string, const char*> m_strings_by_value;

        std::unordered_map<std::string, Statement_s*> m_statements_by_content;
    };
} // namespace IW4
