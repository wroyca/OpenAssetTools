#include "GlobalEffects.h"

#include "ScriptFunctions.h"

#include <algorithm>
#include <format>
#include <map>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::uint64_t IW3_GLOBAL_FX_FINGERPRINT = 0x3013df3067191484ull;
        constexpr std::uint64_t IW3_GLOBAL_FX_CREATE_FINGERPRINT = 0xae8fa50b4a79b99cull;

        struct Value
        {
            enum class Kind : std::uint8_t
            {
                STRING,
                NUMBER,
                START_DELAY,
            };

            Kind m_kind;
            std::string m_text;
        };

        class Evaluator
        {
        public:
            Evaluator(const ScriptFunctions& script, const ScriptFunction& main)
                : m_tokens(script.m_tokens),
                  m_main(main)
            {
            }

            std::expected<GlobalEffectTable, std::string> Evaluate()
            {
                const auto& t = m_tokens;
                for (auto i = m_main.m_open + 1u; i < m_main.m_close;)
                {
                    if (t[i].m_kind != ScriptTokenKind::IDENTIFIER || IsScriptKeyword(t[i].m_text))
                        return std::unexpected(Where(i, std::format("has the statement \"{}\", which the converter can't evaluate", t[i].m_text)));
                    if (IsScriptToken(t, i + 1u, "="))
                    {
                        if (auto error = Assign(i))
                            return std::unexpected(std::move(*error));
                        continue;
                    }
                    if (LowerScriptName(t[i].m_text) != "global_fx" || !IsScriptToken(t, i + 1u, "("))
                    {
                        return std::unexpected(
                            Where(i, std::format("calls {}, which is not an operation of IW3's global effects service the IW4x service supports", t[i].m_text)));
                    }
                    if (auto error = Place(i))
                        return std::unexpected(std::move(*error));
                }
                return std::move(m_table);
            }

        private:
            [[nodiscard]] std::string Where(const std::size_t i, const std::string_view what) const
            {
                const auto line = i < m_tokens.size() ? m_tokens[i].m_line : m_tokens[m_main.m_close].m_line;
                return std::format("{} on line {} {}", m_main.m_name, line, what);
            }

            std::expected<std::string, std::string> Number(std::size_t& i) const
            {
                const auto& t = m_tokens;
                if (i < m_main.m_close && t[i].m_kind == ScriptTokenKind::NUMBER)
                    return t[i++].m_text;
                if (IsScriptToken(t, i, "-") && i + 1u < m_main.m_close && t[i + 1u].m_kind == ScriptTokenKind::NUMBER)
                {
                    i += 2u;
                    return "-" + t[i - 1u].m_text;
                }
                return std::unexpected(Where(i, "has an argument that isn't a number"));
            }

            std::expected<Value, std::string> Term(std::size_t& i) const
            {
                const auto& t = m_tokens;
                if (i >= m_main.m_close)
                    return std::unexpected(Where(i, "ends inside an expression"));
                if (t[i].m_kind == ScriptTokenKind::STRING)
                    return Value{Value::Kind::STRING, t[i++].m_text};
                if (t[i].m_kind == ScriptTokenKind::NUMBER || IsScriptToken(t, i, "-"))
                {
                    auto number = Number(i);
                    if (!number)
                        return std::unexpected(std::move(number.error()));
                    return Value{Value::Kind::NUMBER, std::move(*number)};
                }
                if (t[i].m_kind == ScriptTokenKind::IDENTIFIER && !IsScriptToken(t, i + 1u, "("))
                {
                    const auto found = m_scope.find(LowerScriptName(t[i].m_text));
                    if (found == m_scope.end())
                        return std::unexpected(Where(i, std::format("reads {}, which nothing before it assigns", t[i].m_text)));
                    i++;
                    return found->second;
                }
                return std::unexpected(Where(i, std::format("has \"{}\" in an expression, which the converter can't evaluate", t[i].m_text)));
            }

            std::optional<std::string> Assign(std::size_t& i)
            {
                const auto& t = m_tokens;
                const auto name = LowerScriptName(t[i].m_text);
                i += 2u;
                if (i + 1u < m_main.m_close && t[i].m_kind == ScriptTokenKind::IDENTIFIER && IsScriptToken(t, i + 1u, "("))
                {
                    if (LowerScriptName(t[i].m_text) != "randomfloatrange")
                        return Where(i, std::format("assigns the value of {}, which the converter can't evaluate", t[i].m_text));
                    if (m_table.m_start_delay)
                        return Where(i, "draws a second random start delay, and the IW4x service draws one per level as IW3 does");
                    i += 2u;
                    auto low = Number(i);
                    if (!low)
                        return std::move(low.error());
                    if (!IsScriptToken(t, i, ","))
                        return Where(i, "passes randomFloatRange other than two numbers");
                    i++;
                    auto high = Number(i);
                    if (!high)
                        return std::move(high.error());
                    if (!IsScriptToken(t, i, ")") || !IsScriptToken(t, i + 1u, ";"))
                        return Where(i, "passes randomFloatRange other than two numbers");
                    i += 2u;
                    m_table.m_start_delay.emplace(std::move(*low), std::move(*high));
                    m_scope[name] = Value{Value::Kind::START_DELAY, {}};
                    return std::nullopt;
                }
                auto value = Term(i);
                if (!value)
                    return std::move(value.error());
                if (!IsScriptToken(t, i, ";"))
                    return Where(i, "has an assignment the converter can't evaluate");
                i++;
                m_scope[name] = std::move(*value);
                return std::nullopt;
            }

            std::optional<std::string> Place(std::size_t& i)
            {
                const auto& t = m_tokens;
                const auto line = t[i].m_line;
                i += 2u;
                std::vector<Value> arguments;
                while (!IsScriptToken(t, i, ")"))
                {
                    auto value = Term(i);
                    if (!value)
                        return std::move(value.error());
                    arguments.emplace_back(std::move(*value));
                    if (IsScriptToken(t, i, ","))
                        i++;
                    else if (!IsScriptToken(t, i, ")"))
                        return Where(i, "has an argument the converter can't evaluate");
                }
                i++;
                if (!IsScriptToken(t, i, ";"))
                    return Where(i, "uses the value of an operation");
                i++;

                if (arguments.size() < 4u || arguments.size() > 5u)
                    return std::format("{} on line {} passes global_FX {} arguments, and it takes 4 or 5", m_main.m_name, line, arguments.size());
                for (const auto a : {0u, 1u, 2u, 4u})
                {
                    if (a < arguments.size() && arguments[a].m_kind != Value::Kind::STRING)
                        return std::format("{} on line {} passes global_FX argument {} that isn't a string", m_main.m_name, line, a + 1u);
                }
                if (arguments[3].m_kind == Value::Kind::STRING)
                    return std::format("{} on line {} passes global_FX a delay that isn't a number", m_main.m_name, line);

                GlobalEffect effect{arguments[0].m_text, arguments[1].m_text, arguments[2].m_text, std::nullopt, std::nullopt, line};
                if (arguments[3].m_kind == Value::Kind::NUMBER)
                    effect.m_delay = arguments[3].m_text;
                if (arguments.size() == 5u)
                    effect.m_sound = arguments[4].m_text;
                m_table.m_effects.emplace_back(std::move(effect));
                return std::nullopt;
            }

            const std::vector<ScriptToken>& m_tokens;
            const ScriptFunction& m_main;
            std::map<std::string, Value> m_scope;
            GlobalEffectTable m_table;
        };

        std::string Quoted(const std::string& text)
        {
            std::string result = "\"";
            for (const auto c : text)
            {
                if (c == '"' || c == '\\')
                    result += '\\';
                result += c;
            }
            return result + "\"";
        }
    } // namespace

    std::expected<void, std::string> CheckIw3GlobalEffectsRuntime(const std::string_view text)
    {
        auto script = ReadScriptFunctions(text);
        if (!script)
            return std::unexpected(std::format("it can't be read: {}", script.error()));
        for (const auto& [name, expected] :
             {std::pair{std::string_view("global_FX"), IW3_GLOBAL_FX_FINGERPRINT}, std::pair{std::string_view("global_FX_create"), IW3_GLOBAL_FX_CREATE_FINGERPRINT}})
        {
            const auto* function = script->Find(name);
            if (!function)
                return std::unexpected(std::format("it doesn't define {}", name));
            if (const auto fingerprint = ScriptFunctionFingerprint(*script, *function); fingerprint != expected)
                return std::unexpected(std::format("its {} is not IW3's, which the IW4x service implements (fingerprint {:016x})", name, fingerprint));
        }
        return {};
    }

    std::expected<GlobalEffectTable, std::string> EvaluateGlobalEffects(const std::string_view text)
    {
        auto script = ReadScriptFunctions(text);
        if (!script)
            return std::unexpected(std::format("it can't be read: {}", script.error()));
        const auto* main = script->Find("main");
        if (!main || !main->m_parameters.empty())
            return std::unexpected("it doesn't define main without parameters");
        return Evaluator(*script, *main).Evaluate();
    }

    GlobalEffectTable SelectGlobalEffects(const GlobalEffectTable& table, const std::vector<std::string>& targetnames)
    {
        GlobalEffectTable selected;
        for (const auto& effect : table.m_effects)
        {
            if (std::ranges::find(targetnames, effect.m_targetname) != targetnames.end())
                selected.m_effects.emplace_back(effect);
        }
        const auto random = std::ranges::any_of(selected.m_effects,
                                                [](const GlobalEffect& effect)
                                                {
                                                    return !effect.m_delay;
                                                });
        if (random)
            selected.m_start_delay = table.m_start_delay;
        return selected;
    }

    std::vector<GlobalEffectReference> GlobalEffectReferences(const GlobalEffectTable& table)
    {
        std::vector<GlobalEffectReference> references;
        for (const auto& effect : table.m_effects)
        {
            references.emplace_back(ScriptAssetKind::FX, effect.m_effect, effect.m_targetname, effect.m_line);
            if (effect.m_sound)
                references.emplace_back(ScriptAssetKind::SOUND, *effect.m_sound, effect.m_targetname, effect.m_line);
        }
        return references;
    }

    std::string WriteGlobalEffects(const GlobalEffectTable& table, const std::vector<std::string>& claims, const GlobalEffectRename& rename)
    {
        auto text = std::format("#include {};\n\n{}()\n{{\n", IW4X_GLOBAL_EFFECTS_SERVICE, IW4X_GLOBAL_EFFECTS_FUNCTION);
        if (table.m_start_delay)
            text += std::format("\tstart_delay( {}, {} );\n", table.m_start_delay->first, table.m_start_delay->second);
        for (const auto& effect : table.m_effects)
        {
            text += std::format("\teffect( {}, {}, {}, {}",
                                Quoted(effect.m_targetname),
                                Quoted(effect.m_id),
                                Quoted(rename(ScriptAssetKind::FX, effect.m_effect)),
                                effect.m_delay.value_or("undefined"));
            if (effect.m_sound)
                text += std::format(", {}", Quoted(rename(ScriptAssetKind::SOUND, *effect.m_sound)));
            text += " );\n";
        }
        for (const auto& claim : claims)
            text += std::format("\tclaim( {} );\n", Quoted(claim));
        text += "}\n";
        return text;
    }

    std::string GlobalEffectsInitStatement(const std::string_view effectsScriptPath)
    {
        std::string path(effectsScriptPath);
        if (path.ends_with(".gsc"))
            path.resize(path.size() - 4u);
        std::ranges::replace(path, '/', '\\');
        return std::format("{}::init( {}::{} );", IW4X_GLOBAL_EFFECTS_SERVICE, path, IW4X_GLOBAL_EFFECTS_FUNCTION);
    }
} // namespace porting::iw3_iw4
