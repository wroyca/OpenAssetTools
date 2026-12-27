#include "ScriptReferences.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        struct ReferenceFunction
        {
            std::string_view m_name;
            ScriptAssetKind m_kind;
            unsigned m_argument;
        };

        constexpr std::array REFERENCE_FUNCTIONS{
            ReferenceFunction{"ambientplay",          ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"attach",               ScriptAssetKind::XMODEL,      0u},
            ReferenceFunction{"closemenu",            ScriptAssetKind::MENU,        0u},
            ReferenceFunction{"detach",               ScriptAssetKind::XMODEL,      0u},
            ReferenceFunction{"getweaponmodel",       ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"givemaxammo",          ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"givestartammo",        ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"giveweapon",           ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"hasweapon",            ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"loadfx",               ScriptAssetKind::FX,          0u},
            ReferenceFunction{"magicbullet",          ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"openmenu",             ScriptAssetKind::MENU,        0u},
            ReferenceFunction{"playloopsound",        ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"playlocalsound",       ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"playrumbleonentity",   ScriptAssetKind::RUMBLE,      0u},
            ReferenceFunction{"playrumbleonposition", ScriptAssetKind::RUMBLE,      0u},
            ReferenceFunction{"playsound",            ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"playsoundasmaster",    ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"playsoundatpos",       ScriptAssetKind::SOUND,       1u},
            ReferenceFunction{"playsoundtoplayer",    ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"playsoundtoteam",      ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"precacheitem",         ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"precachemenu",         ScriptAssetKind::MENU,        0u},
            ReferenceFunction{"precachemodel",        ScriptAssetKind::XMODEL,      0u},
            ReferenceFunction{"precacherumble",       ScriptAssetKind::RUMBLE,      0u},
            ReferenceFunction{"precacheshader",       ScriptAssetKind::MATERIAL,    0u},
            ReferenceFunction{"precacheshellshock",   ScriptAssetKind::SHELLSHOCK,  0u},
            ReferenceFunction{"precacheturret",       ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"setminimap",           ScriptAssetKind::MATERIAL,    0u},
            ReferenceFunction{"setmodel",             ScriptAssetKind::XMODEL,      0u},
            ReferenceFunction{"setshader",            ScriptAssetKind::MATERIAL,    0u},
            ReferenceFunction{"setspawnweapon",       ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"setviewmodel",         ScriptAssetKind::XMODEL,      0u},
            ReferenceFunction{"setweaponammoclip",    ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"setweaponammostock",   ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"shellshock",           ScriptAssetKind::SHELLSHOCK,  0u},
            ReferenceFunction{"soundexists",          ScriptAssetKind::SOUND,       0u},
            ReferenceFunction{"spawnturret",          ScriptAssetKind::WEAPON,      2u},
            ReferenceFunction{"switchtoweapon",       ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"tablelookup",          ScriptAssetKind::STRINGTABLE, 0u},
            ReferenceFunction{"tablelookupistring",   ScriptAssetKind::STRINGTABLE, 0u},
            ReferenceFunction{"visionsetnaked",       ScriptAssetKind::VISION,      0u},
            ReferenceFunction{"visionsetnight",       ScriptAssetKind::VISION,      0u},
            ReferenceFunction{"takeweapon",           ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponclass",          ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponclipsize",       ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponfiretime",       ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponinventorytype",  ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponisboltaction",   ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponissemiauto",     ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponmaxammo",        ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weaponstartammo",      ScriptAssetKind::WEAPON,      0u},
            ReferenceFunction{"weapontype",           ScriptAssetKind::WEAPON,      0u},
        };

        struct QualifiedReferenceFunction
        {
            std::string_view m_path;
            std::string_view m_name;
            ScriptAssetKind m_kind;
            unsigned m_argument;
        };

        constexpr std::array QUALIFIED_REFERENCE_FUNCTIONS{
            QualifiedReferenceFunction{"maps/mp/_compass.gsc", "setupminimap", ScriptAssetKind::MATERIAL, 0u},
        };

        constexpr std::array KEYWORDS{
            std::string_view("break"),
            std::string_view("case"),
            std::string_view("continue"),
            std::string_view("default"),
            std::string_view("else"),
            std::string_view("false"),
            std::string_view("for"),
            std::string_view("if"),
            std::string_view("notify"),
            std::string_view("return"),
            std::string_view("switch"),
            std::string_view("thread"),
            std::string_view("true"),
            std::string_view("undefined"),
            std::string_view("wait"),
            std::string_view("waittill"),
            std::string_view("waittillframeend"),
            std::string_view("waittillmatch"),
            std::string_view("while"),
            std::string_view("endon"),
            std::string_view("self"),
            std::string_view("level"),
            std::string_view("game"),
            std::string_view("anim"),
        };

        constexpr std::array PUNCTUATION{
            std::string_view("::"), std::string_view("=="), std::string_view("!="), std::string_view("<="), std::string_view(">="), std::string_view("&&"),
            std::string_view("||"), std::string_view("++"), std::string_view("--"), std::string_view("+="), std::string_view("-="), std::string_view("*="),
            std::string_view("/="), std::string_view("%="), std::string_view("&="), std::string_view("|="), std::string_view("^="), std::string_view("<<"),
            std::string_view(">>"), std::string_view("/#"), std::string_view("#/"),
        };

        std::string Lower(std::string_view text)
        {
            std::string lowered(text);
            std::ranges::transform(lowered,
                                   lowered.begin(),
                                   [](const unsigned char c)
                                   {
                                       return static_cast<char>(std::tolower(c));
                                   });
            return lowered;
        }

        bool IsKeyword(const std::string& lowered)
        {
            return std::ranges::find(KEYWORDS, lowered) != KEYWORDS.end();
        }

        const ReferenceFunction* FindReferenceFunction(const std::string& lowered)
        {
            for (const auto& function : REFERENCE_FUNCTIONS)
            {
                if (function.m_name == lowered)
                    return &function;
            }
            return nullptr;
        }

        bool IsIdentifierStart(const char c)
        {
            return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
        }

        bool IsIdentifierPart(const char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
        }

        bool Is(const std::vector<ScriptToken>& tokens, const std::size_t index, const std::string_view text)
        {
            return index < tokens.size() && tokens[index].m_kind == ScriptTokenKind::PUNCTUATION && tokens[index].m_text == text;
        }

        bool IsPathPart(const ScriptToken& token)
        {
            return token.m_kind == ScriptTokenKind::IDENTIFIER || token.m_kind == ScriptTokenKind::NUMBER;
        }

        std::size_t PathStart(const std::vector<ScriptToken>& tokens, std::size_t last)
        {
            auto first = last;
            while (first >= 2u && Is(tokens, first - 1u, "\\") && IsPathPart(tokens[first - 2u]))
                first -= 2u;
            return first;
        }

        std::string PathText(const std::vector<ScriptToken>& tokens, const std::size_t first, const std::size_t last)
        {
            std::string path;
            for (auto i = first; i <= last; i++)
                path += tokens[i].m_kind == ScriptTokenKind::PUNCTUATION ? std::string("\\") : tokens[i].m_text;
            return path;
        }

        struct CallParameters
        {
            std::vector<std::pair<std::size_t, std::size_t>> m_arguments;
            std::size_t m_close;
        };

        std::optional<CallParameters> CallArguments(const std::vector<ScriptToken>& t, const std::size_t open)
        {
            CallParameters parameters;
            auto nesting = 0;
            auto argumentStart = open + 1u;
            auto close = open + 1u;
            for (; close < t.size(); close++)
            {
                if (Is(t, close, "(") || Is(t, close, "[") || Is(t, close, "{"))
                    nesting++;
                else if (Is(t, close, ")") || Is(t, close, "]") || Is(t, close, "}"))
                {
                    if (nesting == 0)
                        break;
                    nesting--;
                }
                else if (nesting == 0 && Is(t, close, ","))
                {
                    parameters.m_arguments.emplace_back(argumentStart, close);
                    argumentStart = close + 1u;
                }
            }
            if (close >= t.size())
                return std::nullopt;
            if (argumentStart < close || !parameters.m_arguments.empty())
                parameters.m_arguments.emplace_back(argumentStart, close);
            parameters.m_close = close;
            return parameters;
        }

        std::optional<std::string> ResolveArgument(const std::vector<ScriptToken>& tokens, const std::size_t first, const std::size_t last)
        {
            std::string value;
            for (auto i = first; i <= last; i++)
            {
                const auto even = (i - first) % 2u == 0u;
                if (even && tokens[i].m_kind != ScriptTokenKind::STRING)
                    return std::nullopt;
                if (!even && !Is(tokens, i, "+"))
                    return std::nullopt;
                if (even)
                    value += tokens[i].m_text;
            }
            if ((last - first) % 2u != 0u)
                return std::nullopt;
            return value;
        }

        std::string Quote(const std::string& value)
        {
            std::string quoted("\"");
            for (const auto c : value)
            {
                if (c == '"' || c == '\\')
                    quoted.push_back('\\');
                quoted.push_back(c);
            }
            quoted.push_back('"');
            return quoted;
        }
    } // namespace

    std::string_view ScriptAssetKindName(const ScriptAssetKind kind)
    {
        switch (kind)
        {
        case ScriptAssetKind::XMODEL:
            return "xmodel";
        case ScriptAssetKind::FX:
            return "fx";
        case ScriptAssetKind::WEAPON:
            return "weapon";
        case ScriptAssetKind::SOUND:
            return "sound";
        case ScriptAssetKind::MATERIAL:
            return "material";
        case ScriptAssetKind::MENU:
            return "menu";
        case ScriptAssetKind::SHELLSHOCK:
            return "shellshock";
        case ScriptAssetKind::RUMBLE:
            return "rumble";
        case ScriptAssetKind::STRINGTABLE:
            return "stringtable";
        case ScriptAssetKind::VISION:
            return "vision";
        }
        return "unknown";
    }

    std::expected<std::vector<ScriptToken>, std::string> TokenizeScript(const std::string_view text)
    {
        std::vector<ScriptToken> tokens;
        auto line = 1u;
        std::size_t i = 0u;
        const auto peek = [&text](const std::size_t at)
        {
            return at < text.size() ? text[at] : '\0';
        };

        while (i < text.size())
        {
            const auto c = text[i];
            if (c == '\0')
                return std::unexpected(std::format("line {} has a NUL character", line));
            if (c == '\n')
            {
                line++;
                i++;
                continue;
            }
            if (std::isspace(static_cast<unsigned char>(c)))
            {
                i++;
                continue;
            }
            if (c == '/' && peek(i + 1u) == '/')
            {
                while (i < text.size() && text[i] != '\n')
                    i++;
                continue;
            }
            if (c == '/' && peek(i + 1u) == '*')
            {
                const auto startLine = line;
                i += 2u;
                while (i < text.size() && !(text[i] == '*' && peek(i + 1u) == '/'))
                {
                    if (text[i] == '\n')
                        line++;
                    i++;
                }
                if (i >= text.size())
                    return std::unexpected(std::format("the comment on line {} doesn't end", startLine));
                i += 2u;
                continue;
            }

            const auto start = i;
            const auto startLine = line;
            if (c == '"' || ((c == '&' || c == '#') && peek(i + 1u) == '"'))
            {
                const auto kind = c == '&' ? ScriptTokenKind::LOCALIZED_STRING : c == '#' ? ScriptTokenKind::HASH_STRING : ScriptTokenKind::STRING;
                i += c == '"' ? 1u : 2u;
                std::string value;
                while (true)
                {
                    if (i >= text.size() || text[i] == '\n')
                        return std::unexpected(std::format("the string on line {} doesn't end on its line", startLine));
                    if (text[i] == '"')
                        break;
                    if (text[i] == '\\' && i + 1u < text.size())
                    {
                        const auto escaped = text[i + 1u];
                        value.push_back(escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped == 'r' ? '\r' : escaped);
                        i += 2u;
                        continue;
                    }
                    value.push_back(text[i]);
                    i++;
                }
                i++;
                tokens.emplace_back(kind, start, i - start, startLine, std::move(value));
                continue;
            }
            if (c == '#' && IsIdentifierStart(peek(i + 1u)))
            {
                i++;
                while (i < text.size() && IsIdentifierPart(text[i]))
                    i++;
                tokens.emplace_back(ScriptTokenKind::DIRECTIVE, start, i - start, startLine, Lower(text.substr(start, i - start)));
                continue;
            }
            if (c == '%' && IsIdentifierStart(peek(i + 1u)))
            {
                i++;
                while (i < text.size() && IsIdentifierPart(text[i]))
                    i++;
                tokens.emplace_back(ScriptTokenKind::ANIMATION, start, i - start, startLine, std::string(text.substr(start + 1u, i - start - 1u)));
                continue;
            }
            if (IsIdentifierStart(c))
            {
                while (i < text.size() && IsIdentifierPart(text[i]))
                    i++;
                tokens.emplace_back(ScriptTokenKind::IDENTIFIER, start, i - start, startLine, std::string(text.substr(start, i - start)));
                continue;
            }
            if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && std::isdigit(static_cast<unsigned char>(peek(i + 1u)))))
            {
                while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '.' || text[i] == '_'))
                    i++;
                tokens.emplace_back(ScriptTokenKind::NUMBER, start, i - start, startLine, std::string(text.substr(start, i - start)));
                continue;
            }

            std::string_view punctuation = text.substr(i, 1u);
            for (const auto candidate : PUNCTUATION)
            {
                if (text.substr(i, candidate.size()) == candidate)
                {
                    punctuation = candidate;
                    break;
                }
            }
            if (punctuation.size() == 1u && std::string_view("{}()[];,.=+-*/%<>!&|^~?:\\").find(c) == std::string_view::npos)
                return std::unexpected(std::format("line {} has the character 0x{:02x}, which no GSC token starts with", line, static_cast<unsigned char>(c)));
            i += punctuation.size();
            tokens.emplace_back(ScriptTokenKind::PUNCTUATION, start, punctuation.size(), startLine, std::string(punctuation));
        }
        return tokens;
    }

    std::string ScriptPathOf(const std::string_view fileReference)
    {
        auto path = Lower(fileReference);
        std::ranges::replace(path, '\\', '/');
        return path + ".gsc";
    }

    std::expected<ScriptAnalysis, std::string> AnalyzeScript(const std::string_view text)
    {
        auto tokens = TokenizeScript(text);
        if (!tokens)
            return std::unexpected(std::move(tokens.error()));

        ScriptAnalysis analysis;
        analysis.m_tokens = std::move(*tokens);
        const auto& t = analysis.m_tokens;
        std::vector<bool> referenced(t.size(), false);
        std::vector<bool> conditionEnd(t.size(), false);
        {
            std::vector<bool> open;
            for (std::size_t i = 0u; i < t.size(); i++)
            {
                if (Is(t, i, "("))
                {
                    auto control = false;
                    if (i > 0u && t[i - 1u].m_kind == ScriptTokenKind::IDENTIFIER)
                    {
                        const auto word = Lower(t[i - 1u].m_text);
                        control = word == "if" || word == "while" || word == "for" || word == "switch";
                    }
                    open.emplace_back(control);
                }
                else if (Is(t, i, ")") && !open.empty())
                {
                    conditionEnd[i] = open.back();
                    open.pop_back();
                }
            }
        }
        auto depth = 0;
        auto developer = 0;
        std::string caller;
        for (std::size_t i = 0u; i < t.size(); i++)
        {
            const auto& token = t[i];
            if (Is(t, i, "/#"))
            {
                if (developer++ != 0)
                    return std::unexpected(std::format("line {} opens a developer block inside another", token.m_line));
                continue;
            }
            if (Is(t, i, "#/"))
            {
                if (--developer != 0)
                    return std::unexpected(std::format("line {} closes a developer block it never opened", token.m_line));
                continue;
            }
            if (token.m_kind == ScriptTokenKind::DIRECTIVE && token.m_text == "#include")
            {
                auto last = i + 1u;
                while (last + 1u < t.size() && !Is(t, last + 1u, ";"))
                    last++;
                if (last >= t.size() || !Is(t, last + 1u, ";") || PathStart(t, last) != i + 1u)
                    return std::unexpected(std::format("the #include on line {} is not a path followed by \";\"", token.m_line));
                analysis.m_files.emplace_back(PathText(t, i + 1u, last), std::string(), token.m_line, true, i + 1u, last);
                i = last + 1u;
                continue;
            }
            if (Is(t, i, "{"))
                depth++;
            else if (Is(t, i, "}"))
            {
                if (--depth < 0)
                    return std::unexpected(std::format("line {} closes a brace it never opened", token.m_line));
                if (depth == 0 && analysis.m_function_tokens.size() == analysis.m_functions.size() && !analysis.m_function_tokens.empty())
                    analysis.m_function_tokens.back().second = i;
            }

            if (token.m_kind == ScriptTokenKind::PUNCTUATION && token.m_text == "::")
            {
                if (i + 1u >= t.size() || t[i + 1u].m_kind != ScriptTokenKind::IDENTIFIER)
                    return std::unexpected(std::format("the \"::\" on line {} names no function", token.m_line));
                if (i > 0u && IsPathPart(t[i - 1u]))
                {
                    const auto first = PathStart(t, i - 1u);
                    ScriptFileReference file{PathText(t, first, i - 1u), Lower(t[i + 1u].m_text), token.m_line, false, first, i - 1u};
                    file.m_caller = caller;
                    file.m_developer = developer != 0;
                    file.m_call = Is(t, i + 2u, "(");
                    const auto path = ScriptPathOf(file.m_path);
                    const auto* qualified = std::ranges::find_if(QUALIFIED_REFERENCE_FUNCTIONS,
                                                                 [&path, &file](const QualifiedReferenceFunction& function)
                                                                 {
                                                                     return function.m_path == path && function.m_name == file.m_function;
                                                                 });
                    if (file.m_call && qualified != QUALIFIED_REFERENCE_FUNCTIONS.end())
                    {
                        const auto parameters = CallArguments(t, i + 2u);
                        if (!parameters)
                            return std::unexpected(std::format("the call to {} on line {} doesn't end", file.m_function, token.m_line));
                        const auto& arguments = parameters->m_arguments;
                        if (qualified->m_argument < arguments.size() && arguments[qualified->m_argument].first < arguments[qualified->m_argument].second)
                        {
                            const auto [first, end] = arguments[qualified->m_argument];
                            auto name = ResolveArgument(t, first, end - 1u);
                            if (name)
                            {
                                for (auto k = first; k < end; k++)
                                    referenced[k] = true;
                            }
                            ScriptAssetReference reference{qualified->m_kind, file.m_function, token.m_line, std::move(name), first, end - 1u};
                            reference.m_caller = caller;
                            reference.m_developer = developer != 0;
                            analysis.m_references.emplace_back(std::move(reference));
                        }
                    }
                    analysis.m_files.emplace_back(std::move(file));
                }
                else if (depth > 0)
                {
                    ScriptCall pointer{Lower(t[i + 1u].m_text), token.m_line, false};
                    pointer.m_caller = caller;
                    pointer.m_developer = developer != 0;
                    pointer.m_pointer = true;
                    pointer.m_name_token = i + 1u;
                    pointer.m_close_token = i + 1u;
                    analysis.m_calls.emplace_back(std::move(pointer));
                }
                i++;
                continue;
            }

            if (depth > 0 && token.m_kind == ScriptTokenKind::IDENTIFIER && Lower(token.m_text) == "game" && Is(t, i + 1u, "[") && i + 6u < t.size()
                && t[i + 2u].m_kind == ScriptTokenKind::STRING && Is(t, i + 3u, "]") && Is(t, i + 4u, "=") && t[i + 5u].m_kind == ScriptTokenKind::STRING
                && Is(t, i + 6u, ";") && (i == 0u || !Is(t, i - 1u, ".")))
            {
                ScriptGameValue value{Lower(t[i + 2u].m_text), t[i + 5u].m_text, token.m_line, i + 5u};
                value.m_caller = caller;
                value.m_developer = developer != 0;
                analysis.m_game_values.emplace_back(std::move(value));
            }

            if (token.m_kind != ScriptTokenKind::IDENTIFIER || !Is(t, i + 1u, "("))
                continue;
            const auto lowered = Lower(token.m_text);
            if (IsKeyword(lowered))
                continue;
            if (i > 0u && Is(t, i - 1u, "::"))
                continue;
            if (depth == 0)
            {
                analysis.m_functions.emplace_back(lowered);
                analysis.m_function_tokens.emplace_back(i, i);
                caller = lowered;
                continue;
            }

            const auto expressionEnd = [&t, &conditionEnd](const std::size_t at)
            {
                if (Is(t, at, ")"))
                    return !conditionEnd[at];
                if (Is(t, at, "]"))
                    return true;
                if (t[at].m_kind != ScriptTokenKind::IDENTIFIER)
                    return false;
                const auto word = Lower(t[at].m_text);
                return !IsKeyword(word) || word == "self" || word == "level" || word == "game" || word == "anim";
            };
            const auto threaded = i > 0u && t[i - 1u].m_kind == ScriptTokenKind::IDENTIFIER && Lower(t[i - 1u].m_text) == "thread";
            const auto method = i > 0u && (threaded ? i > 1u && expressionEnd(i - 2u) : expressionEnd(i - 1u));
            const auto parameters = CallArguments(t, i + 1u);
            if (!parameters)
                return std::unexpected(std::format("the call to {} on line {} doesn't end", token.m_text, token.m_line));
            const auto& arguments = parameters->m_arguments;
            const auto close = parameters->m_close;

            ScriptCall call{lowered, token.m_line, method};
            call.m_caller = caller;
            call.m_developer = developer != 0;
            call.m_name_token = i;
            call.m_close_token = close;
            call.m_arguments = arguments;
            analysis.m_calls.emplace_back(std::move(call));

            const auto* function = FindReferenceFunction(lowered);
            if (!function)
                continue;
            if (function->m_argument >= arguments.size())
                continue;

            const auto [first, end] = arguments[function->m_argument];
            if (first >= end)
                continue;
            auto name = ResolveArgument(t, first, end - 1u);
            if (name)
            {
                for (auto k = first; k < end; k++)
                    referenced[k] = true;
            }
            ScriptAssetReference reference{function->m_kind, lowered, token.m_line, std::move(name), first, end - 1u};
            reference.m_caller = caller;
            reference.m_developer = developer != 0;
            analysis.m_references.emplace_back(std::move(reference));
        }
        if (depth != 0)
            return std::unexpected("its braces don't balance");
        if (developer != 0)
            return std::unexpected("a developer block doesn't end");

        for (std::size_t i = 0u; i < t.size(); i++)
        {
            if (t[i].m_kind == ScriptTokenKind::STRING && !referenced[i])
                analysis.m_other_strings.emplace_back(i);
        }
        return analysis;
    }

    std::expected<std::string, std::string> RewriteScript(const std::string_view text,
                                                          const ScriptAnalysis& analysis,
                                                          const ScriptAssetRename& assets,
                                                          const ScriptPathRename& paths,
                                                          std::vector<ScriptEdit> edits)
    {
        auto replacements = std::move(edits);
        const auto& t = analysis.m_tokens;
        for (const auto& reference : analysis.m_references)
        {
            if (!reference.m_name || reference.m_resolved_elsewhere)
                continue;
            const auto renamed = assets(reference.m_kind, *reference.m_name);
            if (!renamed || *renamed == *reference.m_name)
                continue;
            const auto offset = t[reference.m_first_token].m_offset;
            const auto end = t[reference.m_last_token].m_offset + t[reference.m_last_token].m_length;
            replacements.emplace_back(offset, end - offset, Quote(*renamed));
        }
        for (const auto& file : analysis.m_files)
        {
            const auto renamed = paths(ScriptPathOf(file.m_path));
            if (!renamed)
                continue;
            if (!renamed->ends_with(".gsc"))
                return std::unexpected(std::format(R"(the script path "{}" doesn't end in ".gsc")", *renamed));
            auto reference = renamed->substr(0u, renamed->size() - 4u);
            std::ranges::replace(reference, '/', '\\');
            if (Lower(reference) == Lower(file.m_path))
                continue;
            for (const auto c : reference)
            {
                if (!IsIdentifierPart(c) && c != '\\')
                    return std::unexpected(std::format(R"(the script path "{}" can't be written as a GSC file reference)", *renamed));
            }
            const auto offset = t[file.m_first_token].m_offset;
            const auto end = t[file.m_last_token].m_offset + t[file.m_last_token].m_length;
            replacements.emplace_back(offset, end - offset, reference);
        }

        std::ranges::stable_sort(replacements,
                          [](const ScriptEdit& a, const ScriptEdit& b)
                          {
                              return a.m_offset < b.m_offset;
                          });
        std::string rewritten;
        std::size_t position = 0u;
        for (const auto& replacement : replacements)
        {
            if (replacement.m_offset < position)
                return std::unexpected("two rewritten references overlap");
            rewritten.append(text.substr(position, replacement.m_offset - position));
            rewritten.append(replacement.m_text);
            position = replacement.m_offset + replacement.m_length;
        }
        rewritten.append(text.substr(position));
        return rewritten;
    }
} // namespace porting::iw3_iw4
