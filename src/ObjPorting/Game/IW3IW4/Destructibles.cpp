#include "Destructibles.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <optional>
#include <set>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::uint64_t IW3_RUNTIME_FINGERPRINT = 0xccc1f23c47269221ull;
        constexpr std::uint64_t IW3_INFO_INDEX_FINGERPRINT = 0x44104297b1609b10ull;

        struct Builder
        {
            std::string_view m_name;
            DestructibleOperation m_operation;
            std::size_t m_parameters;
        };

        constexpr std::array BUILDERS{
            Builder{"destructible_create",      DestructibleOperation::CREATE,      5u},
            Builder{"destructible_part",        DestructibleOperation::PART,        8u},
            Builder{"destructible_state",       DestructibleOperation::STATE,       6u},
            Builder{"destructible_fx",          DestructibleOperation::FX,          3u},
            Builder{"destructible_loopfx",      DestructibleOperation::LOOPFX,      3u},
            Builder{"destructible_healthdrain", DestructibleOperation::HEALTHDRAIN, 2u},
            Builder{"destructible_sound",       DestructibleOperation::SOUND,       2u},
            Builder{"destructible_loopsound",   DestructibleOperation::LOOPSOUND,   2u},
            Builder{"destructible_anim",        DestructibleOperation::ANIM,        3u},
            Builder{"destructible_physics",     DestructibleOperation::PHYSICS,     0u},
            Builder{"destructible_explode",     DestructibleOperation::EXPLODE,     5u},
        };

        std::string Lower(std::string_view text)
        {
            std::string lower(text);
            for (auto& c : lower)
            {
                if (c >= 'A' && c <= 'Z')
                    c = static_cast<char>(c - 'A' + 'a');
            }
            return lower;
        }

        bool IsKeyword(const std::string_view name)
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
            return std::ranges::find(KEYWORDS, Lower(name)) != KEYWORDS.end();
        }

        const Builder* FindBuilder(const std::string_view name)
        {
            const auto lower = Lower(name);
            const auto found = std::ranges::find(BUILDERS, lower, &Builder::m_name);
            return found == BUILDERS.end() ? nullptr : &*found;
        }

        struct Function
        {
            std::string m_name;
            std::vector<std::string> m_parameters;
            std::size_t m_first;
            std::size_t m_open;
            std::size_t m_close;
        };

        struct Source
        {
            std::vector<ScriptToken> m_tokens;
            std::vector<Function> m_functions;
            std::string m_animtree;

            [[nodiscard]] const Function* Find(const std::string_view name) const
            {
                const auto lower = Lower(name);
                for (const auto& function : m_functions)
                {
                    if (Lower(function.m_name) == lower)
                        return &function;
                }
                return nullptr;
            }
        };

        bool Is(const std::vector<ScriptToken>& t, const std::size_t i, const std::string_view text)
        {
            return i < t.size() && t[i].m_kind != ScriptTokenKind::STRING && t[i].m_text == text;
        }

        std::expected<std::size_t, std::string> Matching(const std::vector<ScriptToken>& t, const std::size_t open)
        {
            const auto& opening = t[open].m_text;
            const auto closing = opening == "{" ? "}" : opening == "(" ? ")" : "]";
            auto depth = 0u;
            for (auto i = open; i < t.size(); i++)
            {
                if (t[i].m_kind == ScriptTokenKind::STRING)
                    continue;
                if (t[i].m_text == opening)
                    depth++;
                else if (t[i].m_text == closing && --depth == 0u)
                    return i;
            }
            return std::unexpected(std::format("the \"{}\" on line {} isn't closed", opening, t[open].m_line));
        }

        std::expected<Source, std::string> Read(const std::string_view text)
        {
            auto tokens = TokenizeScript(text);
            if (!tokens)
                return std::unexpected(std::move(tokens.error()));

            Source source;
            source.m_tokens = std::move(*tokens);
            const auto& t = source.m_tokens;
            for (std::size_t i = 0u; i < t.size();)
            {
                if (t[i].m_kind == ScriptTokenKind::DIRECTIVE)
                {
                    if (t[i].m_text == "#using_animtree" && Is(t, i + 1u, "(") && i + 2u < t.size() && t[i + 2u].m_kind == ScriptTokenKind::STRING)
                        source.m_animtree = t[i + 2u].m_text;
                    while (i < t.size() && !Is(t, i, ";"))
                        i++;
                    i++;
                    continue;
                }
                if (t[i].m_kind != ScriptTokenKind::IDENTIFIER || !Is(t, i + 1u, "("))
                    return std::unexpected(std::format("line {} doesn't start a function", t[i].m_line));
                auto close = Matching(t, i + 1u);
                if (!close)
                    return std::unexpected(std::move(close.error()));
                Function function{t[i].m_text, {}, i, *close + 1u, 0u};
                for (auto p = i + 2u; p < *close; p++)
                {
                    if (t[p].m_kind == ScriptTokenKind::IDENTIFIER)
                        function.m_parameters.emplace_back(t[p].m_text);
                    else if (!Is(t, p, ","))
                        return std::unexpected(std::format("the parameters of {} on line {} aren't names", function.m_name, t[i].m_line));
                }
                if (!Is(t, function.m_open, "{"))
                    return std::unexpected(std::format("{} on line {} has no body", function.m_name, t[i].m_line));
                auto end = Matching(t, function.m_open);
                if (!end)
                    return std::unexpected(std::move(end.error()));
                function.m_close = *end;
                source.m_functions.emplace_back(std::move(function));
                i = *end + 1u;
            }
            return source;
        }

        std::string Joined(const std::vector<ScriptToken>& t, const std::size_t first, const std::size_t last)
        {
            std::string text;
            for (auto i = first; i < last; i++)
            {
                if (!text.empty())
                    text += ' ';
                text += t[i].m_kind == ScriptTokenKind::STRING ? std::format("\"{}\"", t[i].m_text) : t[i].m_text;
            }
            return text;
        }

        using Scope = std::map<std::string, DestructibleValue>;

        class Evaluator
        {
        public:
            Evaluator(const Source& source, const Function& function)
                : m_source(source),
                  m_tokens(source.m_tokens),
                  m_function(function)
            {
            }

            std::expected<DestructibleValue, std::string> Expression(std::size_t& i, const Scope& scope) const
            {
                auto value = Term(i, scope);
                if (!value)
                    return value;
                while (Is(m_tokens, i, "+"))
                {
                    i++;
                    auto next = Term(i, scope);
                    if (!next)
                        return next;
                    if (value->m_kind != DestructibleValueKind::STRING || next->m_kind != DestructibleValueKind::STRING)
                        return std::unexpected(Where(i, "adds values that aren't both strings"));
                    value->m_text += next->m_text;
                }
                return value;
            }

            std::expected<std::vector<DestructibleValue>, std::string> Arguments(std::size_t& i, const Scope& scope) const
            {
                std::vector<DestructibleValue> arguments;
                if (!Is(m_tokens, i, "("))
                    return std::unexpected(Where(i, "has a call without its arguments"));
                i++;
                if (Is(m_tokens, i, ")"))
                {
                    i++;
                    return arguments;
                }
                while (true)
                {
                    auto value = Expression(i, scope);
                    if (!value)
                        return std::unexpected(std::move(value.error()));
                    arguments.emplace_back(std::move(*value));
                    if (Is(m_tokens, i, ")"))
                    {
                        i++;
                        return arguments;
                    }
                    if (!Is(m_tokens, i, ","))
                        return std::unexpected(Where(i, "has an argument the converter can't evaluate"));
                    i++;
                }
            }

            [[nodiscard]] std::string Where(const std::size_t i, const std::string_view what) const
            {
                const auto line = i < m_tokens.size() ? m_tokens[i].m_line : m_tokens[m_function.m_close].m_line;
                return std::format("{} on line {} {}", m_function.m_name, line, what);
            }

        private:
            std::expected<DestructibleValue, std::string> Term(std::size_t& i, const Scope& scope) const
            {
                if (i >= m_function.m_close)
                    return std::unexpected(Where(i, "ends inside an expression"));
                const auto& token = m_tokens[i];
                switch (token.m_kind)
                {
                case ScriptTokenKind::STRING:
                    i++;
                    return DestructibleValue{DestructibleValueKind::STRING, token.m_text};
                case ScriptTokenKind::NUMBER:
                    i++;
                    return DestructibleValue{DestructibleValueKind::NUMBER, token.m_text};
                case ScriptTokenKind::ANIMATION:
                    i++;
                    return DestructibleValue{DestructibleValueKind::ANIMATION, token.m_text};
                case ScriptTokenKind::DIRECTIVE:
                    if (token.m_text != "#animtree")
                        break;
                    if (m_source.m_animtree.empty())
                        return std::unexpected(Where(i, "names #animtree, and its script uses no animation tree"));
                    i++;
                    return DestructibleValue{DestructibleValueKind::ANIMTREE, m_source.m_animtree};
                case ScriptTokenKind::IDENTIFIER:
                {
                    const auto lower = Lower(token.m_text);
                    if (Is(m_tokens, i + 1u, "(") || Is(m_tokens, i + 1u, "::") || Is(m_tokens, i + 1u, ".") || Is(m_tokens, i + 1u, "["))
                        break;
                    i++;
                    if (lower == "undefined")
                        return DestructibleValue{DestructibleValueKind::UNDEFINED, {}};
                    if (lower == "true" || lower == "false")
                        return DestructibleValue{DestructibleValueKind::NUMBER, lower};
                    const auto found = scope.find(lower);
                    if (found == scope.end())
                        return std::unexpected(Where(i - 1u, std::format("reads {}, which nothing before it assigns", token.m_text)));
                    return found->second;
                }
                case ScriptTokenKind::PUNCTUATION:
                    if (token.m_text == "-" && i + 1u < m_function.m_close && m_tokens[i + 1u].m_kind == ScriptTokenKind::NUMBER)
                    {
                        i += 2u;
                        return DestructibleValue{DestructibleValueKind::NUMBER, "-" + m_tokens[i - 1u].m_text};
                    }
                    break;
                default:
                    break;
                }
                return std::unexpected(Where(i, std::format("has \"{}\" in an expression, which the converter can't evaluate", token.m_text)));
            }

            const Source& m_source;
            const std::vector<ScriptToken>& m_tokens;
            const Function& m_function;
        };

        std::expected<DestructibleType, std::string>
            EvaluateType(const Source& source, const Function& function, const std::vector<DestructibleValue>& arguments)
        {
            if (arguments.size() > function.m_parameters.size())
                return std::unexpected(std::format("{} takes {} parameters and is passed {}", function.m_name, function.m_parameters.size(), arguments.size()));

            Scope scope;
            for (auto p = 0uz; p < function.m_parameters.size(); p++)
                scope[Lower(function.m_parameters[p])] = p < arguments.size() ? arguments[p] : DestructibleValue{DestructibleValueKind::UNDEFINED, {}};

            const Evaluator evaluator(source, function);
            const auto& t = source.m_tokens;
            DestructibleType type;
            for (auto i = function.m_open + 1u; i < function.m_close;)
            {
                if (t[i].m_kind != ScriptTokenKind::IDENTIFIER)
                    return std::unexpected(evaluator.Where(i, std::format("has the statement \"{}\", which the converter can't evaluate", t[i].m_text)));
                const auto line = t[i].m_line;
                if (Is(t, i + 1u, "="))
                {
                    const auto name = Lower(t[i].m_text);
                    i += 2u;
                    auto value = evaluator.Expression(i, scope);
                    if (!value)
                        return std::unexpected(std::move(value.error()));
                    if (!Is(t, i, ";"))
                        return std::unexpected(evaluator.Where(i, "has an assignment the converter can't evaluate"));
                    i++;
                    scope[name] = std::move(*value);
                    continue;
                }
                const auto* builder = FindBuilder(t[i].m_text);
                if (!builder && (!Is(t, i + 1u, "(") || IsKeyword(t[i].m_text)))
                    return std::unexpected(evaluator.Where(i, std::format("has the statement \"{}\", which the converter can't evaluate", t[i].m_text)));
                if (!builder)
                {
                    return std::unexpected(evaluator.Where(
                        i, std::format("calls {}, which is not an operation of IW3's destructibles service the IW4x service supports", t[i].m_text)));
                }
                i++;
                auto values = evaluator.Arguments(i, scope);
                if (!values)
                    return std::unexpected(std::move(values.error()));
                if (!Is(t, i, ";"))
                    return std::unexpected(evaluator.Where(i, "uses the value of an operation"));
                i++;
                if (values->size() > builder->m_parameters)
                {
                    return std::unexpected(std::format("{} on line {} passes {} {} arguments, and it takes {}",
                                                       function.m_name,
                                                       line,
                                                       builder->m_name,
                                                       values->size(),
                                                       builder->m_parameters));
                }
                const auto created = std::ranges::any_of(type.m_steps,
                                                         [](const DestructibleStep& step)
                                                         {
                                                             return step.m_operation == DestructibleOperation::CREATE;
                                                         });
                if (builder->m_operation == DestructibleOperation::CREATE && created)
                    return std::unexpected(std::format("{} on line {} creates a second destructible type", function.m_name, line));
                if (builder->m_operation != DestructibleOperation::CREATE && !created)
                    return std::unexpected(std::format("{} on line {} calls {} before it creates its type", function.m_name, line, builder->m_name));
                type.m_steps.emplace_back(builder->m_operation, std::move(*values), line);
            }
            return type;
        }

        struct Switch
        {
            std::map<std::string, std::size_t> m_cases;
            std::vector<std::pair<std::size_t, std::size_t>> m_bodies;
            std::optional<std::size_t> m_default;
        };

        std::expected<Switch, std::string> ReadSwitch(const Source& source, const Function& makeType)
        {
            const auto& t = source.m_tokens;
            const auto& parameter = makeType.m_parameters[0];
            const auto preamble = std::format("infoIndex = getInfoIndex ( {0} ) ; if ( infoIndex >= 0 ) {{ return infoIndex ; }} switch ( {0} ) {{", parameter);
            const auto postamble = std::format("infoIndex = getInfoIndex ( {} ) ; assert ( infoIndex >= 0 ) ; return infoIndex ;", parameter);

            auto open = makeType.m_open + 1u;
            while (open < makeType.m_close && !Is(t, open, "switch"))
                open++;
            if (open + 4u >= makeType.m_close)
                return std::unexpected(std::format("{} has no switch on its type", makeType.m_name));
            const auto switchOpen = open + 4u;
            if (Joined(t, makeType.m_open + 1u, switchOpen + 1u) != preamble)
                return std::unexpected(std::format("{} doesn't start as IW3's does, looking its type up before it switches on the type", makeType.m_name));
            auto switchClose = Matching(t, switchOpen);
            if (!switchClose)
                return std::unexpected(std::move(switchClose.error()));
            if (Joined(t, *switchClose + 1u, makeType.m_close) != postamble)
                return std::unexpected(std::format("{} doesn't end as IW3's does, returning the index it looks up after the switch", makeType.m_name));

            Switch result;
            std::vector<std::string> labels;
            auto isDefault = false;
            auto bodyStart = 0uz;
            const auto flush = [&](const std::size_t end)
            {
                if (labels.empty() && !isDefault)
                    return;
                const auto index = result.m_bodies.size();
                result.m_bodies.emplace_back(bodyStart, end);
                for (auto& label : labels)
                    result.m_cases.try_emplace(std::move(label), index);
                if (isDefault)
                    result.m_default = index;
                labels.clear();
                isDefault = false;
            };
            for (auto i = switchOpen + 1u; i < *switchClose;)
            {
                if (Is(t, i, "case") && i + 2u < *switchClose && t[i + 1u].m_kind == ScriptTokenKind::STRING && Is(t, i + 2u, ":"))
                {
                    if (bodyStart != 0uz && bodyStart != i)
                        flush(i);
                    labels.emplace_back(t[i + 1u].m_text);
                    i += 3u;
                    bodyStart = i;
                    continue;
                }
                if (Is(t, i, "default") && Is(t, i + 1u, ":"))
                {
                    if (bodyStart != 0uz && bodyStart != i)
                        flush(i);
                    isDefault = true;
                    i += 2u;
                    bodyStart = i;
                    continue;
                }
                if (bodyStart == 0uz)
                    return std::unexpected(std::format("the switch of {} has code on line {} before its first case", makeType.m_name, t[i].m_line));
                i++;
            }
            flush(*switchClose);
            return result;
        }

        std::expected<DestructibleType, std::string>
            EvaluateCase(const Source& source, const Function& makeType, const std::pair<std::size_t, std::size_t>& body, const std::string& name)
        {
            const auto& t = source.m_tokens;
            const Evaluator evaluator(source, makeType);
            Scope scope;
            scope[Lower(makeType.m_parameters[0])] = DestructibleValue{DestructibleValueKind::STRING, name};

            const auto [first, last] = body;
            if (Joined(t, first, last) == "return - 1 ;")
                return DestructibleType{name, false, {}};
            if (Joined(t, first, last) == "break ;")
                return DestructibleType{name, false, {}};

            std::optional<DestructibleType> type;
            auto i = first;
            while (i < last && !Is(t, i, "break"))
            {
                if (t[i].m_kind != ScriptTokenKind::IDENTIFIER || !Is(t, i + 1u, "("))
                    return std::unexpected(
                        evaluator.Where(i, std::format("has the statement \"{}\" for the type \"{}\", which the converter can't evaluate", t[i].m_text, name)));
                const auto* function = source.Find(t[i].m_text);
                if (!function || function == &makeType)
                {
                    return std::unexpected(
                        evaluator.Where(i, std::format("calls {} for the type \"{}\", which its script doesn't define as a type", t[i].m_text, name)));
                }
                if (type)
                    return std::unexpected(evaluator.Where(i, std::format("calls a second type function for the type \"{}\"", name)));
                i++;
                auto arguments = evaluator.Arguments(i, scope);
                if (!arguments)
                    return std::unexpected(std::move(arguments.error()));
                if (!Is(t, i, ";"))
                    return std::unexpected(evaluator.Where(i, "uses the value of a type function"));
                i++;
                auto evaluated = EvaluateType(source, *function, *arguments);
                if (!evaluated)
                    return std::unexpected(std::move(evaluated.error()));
                type = std::move(*evaluated);
            }
            if (Joined(t, i, last) != "break ;")
                return std::unexpected(evaluator.Where(i, std::format("doesn't end the case of the type \"{}\" with break", name)));
            if (!type)
                return DestructibleType{name, false, {}};

            const auto& create = type->m_steps.front();
            if (create.m_arguments.empty() || create.m_arguments[0].m_kind != DestructibleValueKind::STRING || create.m_arguments[0].m_text != name)
                return std::unexpected(std::format("the type function for \"{}\" on line {} creates a type of another name", name, create.m_line));
            type->m_name = name;
            type->m_created = true;
            return std::move(*type);
        }
    } // namespace

    std::string_view DestructibleOperationName(const DestructibleOperation operation)
    {
        const auto found = std::ranges::find(BUILDERS, operation, &Builder::m_operation);
        return found == BUILDERS.end() ? "unknown" : found->m_name;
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

    std::expected<void, std::string> CheckIw3DestructibleRuntime(const std::string_view text)
    {
        auto tokens = TokenizeScript(text);
        if (!tokens)
            return std::unexpected(std::format("it can't be read: {}", tokens.error()));
        if (const auto fingerprint = ScriptFingerprint(*tokens); fingerprint != IW3_RUNTIME_FINGERPRINT)
            return std::unexpected(std::format("it is not IW3's, the runtime the IW4x service implements (fingerprint {:016x})", fingerprint));
        return {};
    }

    std::expected<std::vector<DestructibleType>, std::string> EvaluateIw3DestructibleTypes(const std::string_view text, const std::vector<std::string>& types)
    {
        auto source = Read(text);
        if (!source)
            return std::unexpected(std::format("it can't be read: {}", source.error()));

        const auto* infoIndex = source->Find("getInfoIndex");
        if (!infoIndex)
            return std::unexpected("it doesn't define getInfoIndex");
        const std::vector infoTokens(source->m_tokens.begin() + static_cast<std::ptrdiff_t>(infoIndex->m_first),
                                     source->m_tokens.begin() + static_cast<std::ptrdiff_t>(infoIndex->m_close + 1u));
        if (const auto fingerprint = ScriptFingerprint(infoTokens); fingerprint != IW3_INFO_INDEX_FINGERPRINT)
            return std::unexpected(std::format("its getInfoIndex is not IW3's (fingerprint {:016x})", fingerprint));

        const auto* makeType = source->Find("makeType");
        if (!makeType || makeType->m_parameters.size() != 1u)
            return std::unexpected("it doesn't define makeType with one parameter");
        auto cases = ReadSwitch(*source, *makeType);
        if (!cases)
            return std::unexpected(std::move(cases.error()));

        std::vector<DestructibleType> result;
        for (const auto& name : types)
        {
            const auto found = cases->m_cases.find(name);
            const auto body = found != cases->m_cases.end() ? std::optional(found->second) : cases->m_default;
            if (!body)
            {
                result.emplace_back(name, false, std::vector<DestructibleStep>{});
                continue;
            }
            if (found == cases->m_cases.end())
            {
                const auto [first, last] = cases->m_bodies[*body];
                const auto joined = Joined(source->m_tokens, first, last);
                if (joined != "break ;" && !(joined.starts_with("assertMsg (") && joined.ends_with(") ; break ;")))
                    return std::unexpected(std::format("its default case for the type \"{}\" does more than IW3's, which leaves the type undefined", name));
                result.emplace_back(name, false, std::vector<DestructibleStep>{});
                continue;
            }
            auto type = EvaluateCase(*source, *makeType, cases->m_bodies[*body], name);
            if (!type)
                return std::unexpected(std::move(type.error()));
            result.emplace_back(std::move(*type));
        }
        return result;
    }

    std::vector<DestructibleReference> DestructibleReferences(const std::vector<DestructibleType>& types)
    {
        std::vector<DestructibleReference> references;
        for (const auto& type : types)
        {
            for (const auto& step : type.m_steps)
            {
                const auto add = [&](const ScriptAssetKind kind, const std::size_t argument, const bool lower)
                {
                    if (argument >= step.m_arguments.size() || step.m_arguments[argument].m_kind != DestructibleValueKind::STRING)
                        return;
                    const auto& name = step.m_arguments[argument].m_text;
                    references.emplace_back(kind, lower ? Lower(name) : name, type.m_name, step.m_line);
                };
                switch (step.m_operation)
                {
                case DestructibleOperation::PART:
                case DestructibleOperation::STATE:
                    add(ScriptAssetKind::XMODEL, 1u, true);
                    break;
                case DestructibleOperation::FX:
                case DestructibleOperation::LOOPFX:
                    add(ScriptAssetKind::FX, 1u, false);
                    break;
                case DestructibleOperation::SOUND:
                case DestructibleOperation::LOOPSOUND:
                    add(ScriptAssetKind::SOUND, 0u, false);
                    break;
                default:
                    break;
                }
            }
        }
        return references;
    }

    std::string WriteDestructibleTypes(const std::vector<DestructibleType>& types, const DestructibleRename& rename)
    {
        const auto quoted = [](const std::string& text)
        {
            std::string result = "\"";
            for (const auto c : text)
            {
                if (c == '"' || c == '\\')
                    result += '\\';
                result += c;
            }
            return result + "\"";
        };

        std::string text =
            std::format("#include {};\n\n{}( type )\n{{\n\tswitch ( type )\n\t{{\n", IW4X_DESTRUCTIBLE_SERVICE, IW4X_DESTRUCTIBLE_TYPES_FUNCTION);
        for (const auto& type : types)
        {
            if (!type.m_created)
                continue;
            text += std::format("\t\tcase {}:\n", quoted(type.m_name));
            for (const auto& step : type.m_steps)
            {
                std::string arguments;
                for (auto a = 0uz; a < step.m_arguments.size(); a++)
                {
                    const auto& value = step.m_arguments[a];
                    std::string written;
                    switch (value.m_kind)
                    {
                    case DestructibleValueKind::UNDEFINED:
                        written = "undefined";
                        break;
                    case DestructibleValueKind::NUMBER:
                        written = value.m_text;
                        break;
                    case DestructibleValueKind::ANIMATION:
                    case DestructibleValueKind::ANIMTREE:
                        written = quoted(value.m_text);
                        break;
                    case DestructibleValueKind::STRING:
                    {
                        auto name = value.m_text;
                        const auto op = step.m_operation;
                        if ((op == DestructibleOperation::PART || op == DestructibleOperation::STATE) && a == 1u)
                            name = rename(ScriptAssetKind::XMODEL, Lower(name));
                        else if ((op == DestructibleOperation::FX || op == DestructibleOperation::LOOPFX) && a == 1u)
                            name = rename(ScriptAssetKind::FX, name);
                        else if ((op == DestructibleOperation::SOUND || op == DestructibleOperation::LOOPSOUND) && a == 0u)
                            name = rename(ScriptAssetKind::SOUND, name);
                        written = quoted(name);
                        break;
                    }
                    }
                    arguments += a == 0uz ? " " : ", ";
                    arguments += written;
                }
                if (!arguments.empty())
                    arguments += ' ';
                text += std::format("\t\t\t{}({});\n", DestructibleOperationName(step.m_operation), arguments);
            }
            text += "\t\t\tbreak;\n";
        }
        text += "\t}\n}\n";
        return text;
    }

    std::string DestructibleInitStatement(const std::string_view typesScriptPath)
    {
        std::string path(typesScriptPath);
        if (path.ends_with(".gsc"))
            path.resize(path.size() - 4u);
        std::ranges::replace(path, '/', '\\');
        return std::format("{}::init( {}::{} );", IW4X_DESTRUCTIBLE_SERVICE, path, IW4X_DESTRUCTIBLE_TYPES_FUNCTION);
    }
} // namespace porting::iw3_iw4
