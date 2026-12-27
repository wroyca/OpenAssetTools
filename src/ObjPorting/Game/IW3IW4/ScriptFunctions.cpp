#include "ScriptFunctions.h"

#include <algorithm>
#include <array>
#include <format>

namespace porting::iw3_iw4
{
    const ScriptFunction* ScriptFunctions::Find(const std::string_view name) const
    {
        const auto lower = LowerScriptName(name);
        for (const auto& function : m_functions)
        {
            if (LowerScriptName(function.m_name) == lower)
                return &function;
        }
        return nullptr;
    }

    std::string LowerScriptName(const std::string_view text)
    {
        std::string lower(text);
        for (auto& c : lower)
        {
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        }
        return lower;
    }

    bool IsScriptKeyword(const std::string_view name)
    {
        static constexpr std::array KEYWORDS{
            std::string_view("if"),
            std::string_view("else"),
            std::string_view("while"),
            std::string_view("for"),
            std::string_view("foreach"),
            std::string_view("switch"),
            std::string_view("return"),
            std::string_view("wait"),
            std::string_view("waittill"),
            std::string_view("waittillframeend"),
            std::string_view("thread"),
            std::string_view("break"),
            std::string_view("continue"),
        };
        return std::ranges::find(KEYWORDS, LowerScriptName(name)) != KEYWORDS.end();
    }

    bool IsScriptToken(const std::vector<ScriptToken>& tokens, const std::size_t index, const std::string_view text)
    {
        return index < tokens.size() && tokens[index].m_kind != ScriptTokenKind::STRING && tokens[index].m_text == text;
    }

    std::expected<std::size_t, std::string> MatchingScriptBracket(const std::vector<ScriptToken>& tokens, const std::size_t open)
    {
        const auto& opening = tokens[open].m_text;
        const auto closing = opening == "{" ? "}" : opening == "(" ? ")" : "]";
        auto depth = 0u;
        for (auto i = open; i < tokens.size(); i++)
        {
            if (tokens[i].m_kind == ScriptTokenKind::STRING)
                continue;
            if (tokens[i].m_text == opening)
                depth++;
            else if (tokens[i].m_text == closing && --depth == 0u)
                return i;
        }
        return std::unexpected(std::format("the \"{}\" on line {} isn't closed", opening, tokens[open].m_line));
    }

    std::string JoinedScriptTokens(const std::vector<ScriptToken>& tokens, const std::size_t first, const std::size_t last)
    {
        std::string text;
        for (auto i = first; i < last; i++)
        {
            if (!text.empty())
                text += ' ';
            text += tokens[i].m_kind == ScriptTokenKind::STRING ? std::format("\"{}\"", tokens[i].m_text) : tokens[i].m_text;
        }
        return text;
    }

    std::expected<ScriptFunctions, std::string> ReadScriptFunctions(const std::string_view text)
    {
        auto tokens = TokenizeScript(text);
        if (!tokens)
            return std::unexpected(std::move(tokens.error()));

        ScriptFunctions source;
        source.m_tokens = std::move(*tokens);
        const auto& t = source.m_tokens;
        for (std::size_t i = 0u; i < t.size();)
        {
            if (t[i].m_kind == ScriptTokenKind::DIRECTIVE)
            {
                if (t[i].m_text == "#using_animtree" && IsScriptToken(t, i + 1u, "(") && i + 2u < t.size() && t[i + 2u].m_kind == ScriptTokenKind::STRING)
                    source.m_animtree = t[i + 2u].m_text;
                while (i < t.size() && !IsScriptToken(t, i, ";"))
                    i++;
                i++;
                continue;
            }
            if (t[i].m_kind != ScriptTokenKind::IDENTIFIER || !IsScriptToken(t, i + 1u, "("))
                return std::unexpected(std::format("line {} doesn't start a function", t[i].m_line));
            auto close = MatchingScriptBracket(t, i + 1u);
            if (!close)
                return std::unexpected(std::move(close.error()));
            ScriptFunction function{t[i].m_text, {}, i, *close + 1u, 0u};
            for (auto p = i + 2u; p < *close; p++)
            {
                if (t[p].m_kind == ScriptTokenKind::IDENTIFIER)
                    function.m_parameters.emplace_back(t[p].m_text);
                else if (!IsScriptToken(t, p, ","))
                    return std::unexpected(std::format("the parameters of {} on line {} aren't names", function.m_name, t[i].m_line));
            }
            if (!IsScriptToken(t, function.m_open, "{"))
                return std::unexpected(std::format("{} on line {} has no body", function.m_name, t[i].m_line));
            auto end = MatchingScriptBracket(t, function.m_open);
            if (!end)
                return std::unexpected(std::move(end.error()));
            function.m_close = *end;
            source.m_functions.emplace_back(std::move(function));
            i = *end + 1u;
        }
        return source;
    }

    std::uint64_t ScriptFingerprint(const std::vector<ScriptToken>& tokens)
    {
        auto hash = 0xcbf29ce484222325ull;
        const auto add = [&hash](const unsigned char byte)
        {
            hash ^= byte;
            hash *= 0x100000001b3ull;
        };
        for (const auto& token : tokens)
        {
            add(static_cast<unsigned char>(token.m_kind));
            for (const auto c : token.m_text)
                add(static_cast<unsigned char>(c));
            add(0u);
        }
        return hash;
    }

    std::uint64_t ScriptFunctionFingerprint(const ScriptFunctions& script, const ScriptFunction& function)
    {
        const std::vector tokens(script.m_tokens.begin() + static_cast<std::ptrdiff_t>(function.m_first),
                                 script.m_tokens.begin() + static_cast<std::ptrdiff_t>(function.m_close + 1u));
        return ScriptFingerprint(tokens);
    }
} // namespace porting::iw3_iw4
