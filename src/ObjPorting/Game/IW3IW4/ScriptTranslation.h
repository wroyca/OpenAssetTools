#pragma once

#include "Destructibles.h"
#include "GlobalEffects.h"
#include "EntityString.h"
#include "ScriptReferences.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    struct ScriptSource
    {
        std::string m_text;
        bool m_map_zone;
    };

    using ScriptSourceLookup = std::function<std::optional<ScriptSource>(const std::string& path)>;

    enum class ScriptIssueKind : std::uint8_t
    {
        READ_FAILURE,
        MISSING_SCRIPT,
        MISSING_FUNCTION,
        UNKNOWN_CALL,
        IW3_ONLY_BUILTIN,
        UNESTABLISHED_BUILTIN,
        ADAPTATION,
        SHARED_FUNCTION,
        SHARED_INCLUDE,
        CREATEFX_FORMAT,
        COMPUTED_REFERENCE,
        UNCONVERTED_REFERENCE,
        TEAM_VALUE,
        LIFECYCLE_SERVICE,
    };

    struct ScriptIssue
    {
        ScriptIssueKind m_kind;
        std::string m_path;
        std::string m_caller;
        unsigned m_line;
        std::string m_name;
        bool m_developer;
        bool m_multiplayer;
        std::string m_detail;
        std::size_t m_token = NO_TOKEN;
        bool m_compiles = false;

        static constexpr std::size_t NO_TOKEN = static_cast<std::size_t>(-1);
    };

    [[nodiscard]] std::string_view ScriptIssueKindName(ScriptIssueKind kind);
    [[nodiscard]] std::string DescribeScriptIssue(const ScriptIssue& issue);

    struct ScriptGraph
    {
        std::vector<std::string> m_scripts;
        std::vector<std::string> m_map_zone_scripts;
        std::vector<ScriptIssue> m_issues;
        unsigned m_functions = 0u;
        unsigned m_multiplayer_functions = 0u;
    };

    [[nodiscard]] ScriptGraph DiagnoseScriptGraph(const std::string& rootPath, const ScriptSourceLookup& lookup);

    struct ScriptUnit
    {
        std::string m_path;
        std::string m_text;
        ScriptAnalysis m_analysis;
        bool m_createfx = false;
        std::vector<ScriptEdit> m_edits;
    };

    struct ScriptTranslationInput
    {
        std::string m_root_path;
        ScriptSourceLookup m_lookup;
        ScriptSourceLookup m_destination;
        std::string m_source_map;
        std::optional<std::pair<std::string, std::string>> m_soldier_types;
        const std::vector<MapEntity>* m_entities = nullptr;
    };

    struct ScriptTranslationPlan
    {
        std::vector<ScriptUnit> m_units;
        std::vector<ScriptIssue> m_issues;
        std::vector<ScriptIssue> m_excluded_developer;
        std::vector<ScriptIssue> m_unreached;
        std::vector<ScriptIssue> m_removed_unreached;
        std::vector<std::string> m_unestablished_builtins;
        std::vector<std::string> m_naked_visions;
        bool m_iw3_character_sets = false;
        bool m_iw3_destructibles = false;
        std::vector<DestructibleType> m_destructible_types;
        unsigned m_destructible_entities = 0u;
        std::string m_destructible_unit;
        std::size_t m_destructible_init_offset = 0u;
        bool m_iw3_global_effects = false;
        GlobalEffectTable m_global_effects;
        std::vector<std::string> m_global_effect_claims;
        unsigned m_global_effect_structs = 0u;
        std::string m_global_effects_unit;
        std::size_t m_global_effects_init_offset = 0u;
        bool m_iw3_oldschool_pickups = false;
        unsigned m_oldschool_pickups = 0u;
        std::string m_oldschool_unit;
        std::size_t m_oldschool_offset = 0u;
        unsigned m_builtin_calls = 0u;
        unsigned m_supported_builtin_calls = 0u;
        unsigned m_shared_calls = 0u;
        unsigned m_supported_shared_calls = 0u;
        unsigned m_references = 0u;
        unsigned m_rewritable_references = 0u;
    };

    [[nodiscard]] ScriptTranslationPlan PlanScriptTranslation(const ScriptTranslationInput& input);
} // namespace porting::iw3_iw4
