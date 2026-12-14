#pragma once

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
    enum class ScriptTokenKind : std::uint8_t
    {
        IDENTIFIER,
        STRING,
        LOCALIZED_STRING,
        HASH_STRING,
        NUMBER,
        ANIMATION,
        PUNCTUATION,
        DIRECTIVE,
    };

    struct ScriptToken
    {
        ScriptTokenKind m_kind;
        std::size_t m_offset;
        std::size_t m_length;
        unsigned m_line;
        std::string m_text;
    };

    enum class ScriptAssetKind : std::uint8_t
    {
        XMODEL,
        FX,
        WEAPON,
        SOUND,
        MATERIAL,
        MENU,
        SHELLSHOCK,
        RUMBLE,
        STRINGTABLE,
        VISION,
    };

    struct ScriptAssetReference
    {
        ScriptAssetKind m_kind;
        std::string m_function;
        unsigned m_line;
        std::optional<std::string> m_name;
        std::size_t m_first_token;
        std::size_t m_last_token;
        std::string m_caller;
        bool m_developer = false;
        bool m_resolved_elsewhere = false;
    };

    struct ScriptFileReference
    {
        std::string m_path;
        std::string m_function;
        unsigned m_line;
        bool m_include;
        std::size_t m_first_token;
        std::size_t m_last_token;
        std::string m_caller;
        bool m_developer = false;
        bool m_call = false;
    };

    struct ScriptCall
    {
        std::string m_name;
        unsigned m_line;
        bool m_method;
        std::string m_caller;
        bool m_developer = false;
        bool m_pointer = false;
        std::size_t m_name_token = 0u;
        std::size_t m_close_token = 0u;
        std::vector<std::pair<std::size_t, std::size_t>> m_arguments;
    };

    struct ScriptGameValue
    {
        std::string m_key;
        std::string m_value;
        unsigned m_line;
        std::size_t m_value_token;
        std::string m_caller;
        bool m_developer = false;
    };

    struct ScriptAnalysis
    {
        std::vector<ScriptToken> m_tokens;
        std::vector<std::string> m_functions;
        std::vector<std::pair<std::size_t, std::size_t>> m_function_tokens;
        std::vector<ScriptAssetReference> m_references;
        std::vector<ScriptFileReference> m_files;
        std::vector<ScriptCall> m_calls;
        std::vector<ScriptGameValue> m_game_values;
        std::vector<std::size_t> m_other_strings;
    };

    struct ScriptEdit
    {
        std::size_t m_offset;
        std::size_t m_length;
        std::string m_text;
    };

    [[nodiscard]] std::string_view ScriptAssetKindName(ScriptAssetKind kind);
    [[nodiscard]] std::expected<std::vector<ScriptToken>, std::string> TokenizeScript(std::string_view text);
    [[nodiscard]] std::expected<ScriptAnalysis, std::string> AnalyzeScript(std::string_view text);
    [[nodiscard]] std::string ScriptPathOf(std::string_view fileReference);

    using ScriptAssetRename = std::function<std::optional<std::string>(ScriptAssetKind kind, const std::string& name)>;
    using ScriptPathRename = std::function<std::optional<std::string>(const std::string& path)>;

    [[nodiscard]] std::expected<std::string, std::string> RewriteScript(std::string_view text,
                                                                        const ScriptAnalysis& analysis,
                                                                        const ScriptAssetRename& assets,
                                                                        const ScriptPathRename& paths,
                                                                        std::vector<ScriptEdit> edits = {});
} // namespace porting::iw3_iw4
