#pragma once

#include "ScriptReferences.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    struct ScriptFunction
    {
        std::string m_name;
        std::vector<std::string> m_parameters;
        std::size_t m_first;
        std::size_t m_open;
        std::size_t m_close;
    };

    struct ScriptFunctions
    {
        std::vector<ScriptToken> m_tokens;
        std::vector<ScriptFunction> m_functions;
        std::string m_animtree;

        [[nodiscard]] const ScriptFunction* Find(std::string_view name) const;
    };

    [[nodiscard]] std::string LowerScriptName(std::string_view text);
    [[nodiscard]] bool IsScriptKeyword(std::string_view name);
    [[nodiscard]] bool IsScriptToken(const std::vector<ScriptToken>& tokens, std::size_t index, std::string_view text);
    [[nodiscard]] std::expected<std::size_t, std::string> MatchingScriptBracket(const std::vector<ScriptToken>& tokens, std::size_t open);
    [[nodiscard]] std::string JoinedScriptTokens(const std::vector<ScriptToken>& tokens, std::size_t first, std::size_t last);
    [[nodiscard]] std::expected<ScriptFunctions, std::string> ReadScriptFunctions(std::string_view text);
    [[nodiscard]] std::uint64_t ScriptFingerprint(const std::vector<ScriptToken>& tokens);
    [[nodiscard]] std::uint64_t ScriptFunctionFingerprint(const ScriptFunctions& script, const ScriptFunction& function);
} // namespace porting::iw3_iw4
