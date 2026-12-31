#include "ScriptFitterIW5.h"

#include "ScriptSourceIW5.h"
#include "xsk/gsc/common/assembly.hpp"
#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>

using xsk::gsc::opcode;

namespace
{
    struct Mismatch
    {
        long m_function;
        long m_instruction;

        auto operator<=>(const Mismatch& other) const = default;
    };

    struct SearchLimits
    {
        int m_steps;
        int m_width;
    };

    constexpr long SCORE_FIT = 1L << 60;
    constexpr long SCORE_STEP = 1L << 20;
    constexpr int MAX_DEPTH = 30;

    bool IsJump(const opcode code)
    {
        switch (code)
        {
        case opcode::OP_jump:
        case opcode::OP_jumpback:
        case opcode::OP_JumpOnFalse:
        case opcode::OP_JumpOnTrue:
        case opcode::OP_JumpOnFalseExpr:
        case opcode::OP_JumpOnTrueExpr:
        case opcode::OP_switch:
            return true;
        default:
            return false;
        }
    }

    bool IsLocalVariableCreation(const opcode code)
    {
        switch (code)
        {
        case opcode::OP_CreateLocalVariable:
        case opcode::OP_SetNewLocalVariableFieldCached0:
        case opcode::OP_SafeCreateVariableFieldCached:
        case opcode::OP_EvalNewLocalArrayRefCached0:
            return true;
        default:
            return false;
        }
    }

    bool IsMarker(const xsk::gsc::instruction& instruction)
    {
        return instruction.opcode == opcode::OP_StmtMark || instruction.opcode == opcode::OP_DevBlock;
    }

    std::vector<const xsk::gsc::instruction*> InstructionsOf(const xsk::gsc::function& function)
    {
        std::vector<const xsk::gsc::instruction*> instructions;
        for (const auto& instruction : function.instructions)
        {
            if (!IsMarker(*instruction))
                instructions.emplace_back(instruction.get());
        }

        return instructions;
    }

    std::vector<std::string> SwitchValues(const xsk::gsc::instruction& instruction)
    {
        std::vector<std::string> values;
        for (auto i = 1uz; i < instruction.data.size();)
        {
            if (instruction.data[i] == "default")
            {
                values.emplace_back("default");
                i += 2uz;
                continue;
            }

            values.emplace_back(std::format("{}:{}", instruction.data[i + 1uz], instruction.data[i + 2uz]));
            i += 4uz;
        }

        return values;
    }

    std::vector<long> JumpTargets(const xsk::gsc::function& function, const std::vector<const xsk::gsc::instruction*>& instructions)
    {
        std::unordered_map<std::string, std::size_t> labels;
        for (const auto& [index, name] : function.labels)
            labels.emplace(name, index);

        std::vector<std::size_t> indices;
        indices.reserve(instructions.size());
        for (const auto* instruction : instructions)
            indices.emplace_back(instruction->index);

        std::vector<long> targets(instructions.size(), -1);
        for (auto i = 0uz; i < instructions.size(); i++)
        {
            if (!IsJump(instructions[i]->opcode) || instructions[i]->data.empty())
                continue;

            const auto label = labels.find(instructions[i]->data[0]);
            if (label == labels.end())
                continue;

            targets[i] = std::ranges::lower_bound(indices, label->second) - indices.begin();
        }

        return targets;
    }

    long FunctionMismatch(const xsk::gsc::function& original, const xsk::gsc::function& compiled, const bool ignoreAnimTrees)
    {
        const auto wanted = InstructionsOf(original);
        const auto got = InstructionsOf(compiled);
        const auto wantedTargets = JumpTargets(original, wanted);
        const auto gotTargets = JumpTargets(compiled, got);

        for (auto i = 0uz; i < std::max(wanted.size(), got.size()); i++)
        {
            if (i >= wanted.size() || i >= got.size())
                return static_cast<long>(i);

            const auto& x = *wanted[i];
            const auto& y = *got[i];
            if (x.opcode != y.opcode)
                return static_cast<long>(i);

            if (IsJump(x.opcode))
            {
                if (wantedTargets[i] != gotTargets[i])
                    return static_cast<long>(i);

                continue;
            }

            if (x.opcode == opcode::OP_endswitch)
            {
                if (SwitchValues(x) != SwitchValues(y))
                    return static_cast<long>(i);

                continue;
            }

            if (ignoreAnimTrees && x.opcode == opcode::OP_GetAnimTree)
                continue;

            if (ignoreAnimTrees && x.opcode == opcode::OP_GetAnimation)
            {
                if (x.data.size() < 2uz || y.data.size() < 2uz || x.data[1] != y.data[1])
                    return static_cast<long>(i);

                continue;
            }

            if (x.data != y.data)
                return static_cast<long>(i);
        }

        return -1;
    }

    long SuffixMatch(const xsk::gsc::function& original, const xsk::gsc::function& compiled)
    {
        const auto wanted = InstructionsOf(original);
        const auto got = InstructionsOf(compiled);

        auto length = 0uz;
        while (length < wanted.size() && length < got.size())
        {
            const auto& x = *wanted[wanted.size() - 1uz - length];
            const auto& y = *got[got.size() - 1uz - length];
            if (x.opcode != y.opcode)
                break;

            const auto dataFree =
                IsJump(x.opcode) || x.opcode == opcode::OP_endswitch || x.opcode == opcode::OP_GetAnimTree || x.opcode == opcode::OP_GetAnimation;
            if (!dataFree && x.data != y.data)
                break;

            length++;
        }

        return static_cast<long>(length);
    }

    std::optional<Mismatch> FirstMismatch(const xsk::gsc::assembly& original, const xsk::gsc::assembly& compiled)
    {
        for (auto function = 0uz; function < std::max(original.functions.size(), compiled.functions.size()); function++)
        {
            if (function >= original.functions.size() || function >= compiled.functions.size())
                return Mismatch{static_cast<long>(function), 0};

            const auto instruction = FunctionMismatch(*original.functions[function], *compiled.functions[function], false);
            if (instruction >= 0)
                return Mismatch{static_cast<long>(function), instruction};
        }

        return std::nullopt;
    }

    bool IsFunctionHead(const std::vector<std::string>& lines, const std::size_t line)
    {
        const auto& text = lines[line];
        if (text.empty() || line + 1uz >= lines.size() || lines[line + 1uz] != "{")
            return false;

        return text[0] != ' ' && text[0] != '/' && text[0] != '#' && text[0] != '{' && text[0] != '}';
    }

    std::string OneFunctionSource(const std::string& source, const std::size_t function)
    {
        const auto lines = script::SplitLines(source);

        std::vector<std::string> result;
        auto index = 0uz;
        for (auto line = 0uz; line < lines.size(); line++)
        {
            if (!IsFunctionHead(lines, line))
            {
                if (!lines[line].empty() && lines[line][0] == '#')
                    result.emplace_back(lines[line]);

                continue;
            }

            auto end = line + 2uz;
            while (end < lines.size() && lines[end] != "}")
                end++;

            if (index == function)
            {
                for (auto i = line; i <= end && i < lines.size(); i++)
                    result.emplace_back(lines[i]);
            }
            else
            {
                result.emplace_back(lines[line]);
                result.emplace_back("{");
                result.emplace_back("}");
            }

            index++;
            line = end;
        }

        return script::JoinLines(result);
    }

    bool LineIs(const std::string& line, const int indent, const std::string& text)
    {
        return script::IndentOf(line) == indent && line.compare(indent, std::string::npos, text) == 0;
    }

    bool LineStartsWith(const std::string& line, const int indent, const std::string& text)
    {
        return script::IndentOf(line) == indent && line.compare(indent, text.size(), text) == 0;
    }

    std::vector<std::string> Indented(const std::vector<std::string>& lines)
    {
        std::vector<std::string> result;
        result.reserve(lines.size());
        for (const auto& line : lines)
            result.emplace_back(line.empty() ? line : "    " + line);

        return result;
    }

    std::string Replaced(std::vector<std::string> lines, const std::size_t begin, const std::size_t end, const std::vector<std::string>& replacement)
    {
        lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(begin), lines.begin() + static_cast<std::ptrdiff_t>(end));
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(begin), replacement.begin(), replacement.end());
        return script::JoinLines(lines);
    }

    std::vector<std::string> AbortRewrites(const std::string& source, const int low, const int high)
    {
        std::vector<std::string> rewrites;
        const auto lines = script::SplitLines(source);

        for (auto abort = 0uz; abort < lines.size(); abort++)
        {
            if (static_cast<int>(abort) + 1 < low || static_cast<int>(abort) + 1 > high)
                continue;

            const auto& line = lines[abort];
            const auto indent = script::IndentOf(line);
            if (indent < 0 || (line.substr(indent) != "continue;" && line.substr(indent) != "return;"))
                continue;

            const auto bodyIndent = indent - 4;
            auto previous = static_cast<int>(abort) - 1;
            while (previous >= 0 && script::IndentOf(lines[previous]) < 0)
                previous--;

            if (previous < 0)
                continue;

            std::size_t condition;
            std::size_t bodyEnd;
            bool braced;
            if (LineStartsWith(lines[previous], bodyIndent, "if ("))
            {
                condition = previous;
                bodyEnd = abort;
                braced = false;
            }
            else
            {
                auto open = static_cast<int>(abort) - 1;
                while (open >= 0 && !LineIs(lines[open], bodyIndent, "{"))
                {
                    if (script::IndentOf(lines[open]) >= 0 && script::IndentOf(lines[open]) < bodyIndent)
                    {
                        open = -1;
                        break;
                    }

                    open--;
                }

                if (open <= 0 || !LineStartsWith(lines[open - 1], bodyIndent, "if ("))
                    continue;

                auto close = abort + 1uz;
                while (close < lines.size() && script::IndentOf(lines[close]) < 0)
                    close++;

                if (close >= lines.size() || !LineIs(lines[close], bodyIndent, "}"))
                    continue;

                condition = open - 1;
                bodyEnd = close;
                braced = true;
            }

            const auto restBegin = bodyEnd + 1uz;
            auto restEnd = restBegin;
            while (restEnd < lines.size() && (script::IndentOf(lines[restEnd]) < 0 || script::IndentOf(lines[restEnd]) >= bodyIndent))
                restEnd++;

            if (restEnd >= lines.size() || !LineIs(lines[restEnd], bodyIndent - 4, "}"))
                continue;

            auto next = restBegin;
            while (next < restEnd && script::IndentOf(lines[next]) < 0)
                next++;

            if (next < restEnd && lines[next].compare(bodyIndent, 4uz, "else") == 0)
                continue;

            const std::string pad(bodyIndent, ' ');
            const std::vector rest(lines.begin() + static_cast<std::ptrdiff_t>(restBegin), lines.begin() + static_cast<std::ptrdiff_t>(restEnd));
            const auto indentedRest = Indented(rest);

            std::vector<std::string> dropped;
            if (braced)
            {
                for (auto i = condition; i < bodyEnd; i++)
                {
                    if (i != abort)
                        dropped.emplace_back(lines[i]);
                }

                dropped.emplace_back(lines[bodyEnd]);
            }
            else
            {
                dropped.emplace_back(lines[condition]);
                dropped.emplace_back(pad + "{");
                dropped.emplace_back(pad + "}");
            }

            dropped.emplace_back(pad + "else");
            dropped.emplace_back(pad + "{");
            dropped.insert(dropped.end(), indentedRest.begin(), indentedRest.end());
            dropped.emplace_back(pad + "}");
            rewrites.emplace_back(Replaced(lines, condition, restEnd, dropped));

            std::vector<std::string> kept;
            if (braced)
            {
                for (auto i = condition; i <= bodyEnd; i++)
                    kept.emplace_back(lines[i]);
            }
            else
            {
                kept.emplace_back(lines[condition]);
                kept.emplace_back(pad + "{");
                kept.emplace_back(lines[abort]);
                kept.emplace_back(pad + "}");
            }

            kept.emplace_back(pad + "else");
            kept.emplace_back(pad + "{");
            kept.insert(kept.end(), indentedRest.begin(), indentedRest.end());
            kept.emplace_back(pad + "}");
            rewrites.emplace_back(Replaced(lines, condition, restEnd, kept));

            if (line.substr(indent) == "return;")
            {
                auto last = static_cast<int>(dropped.size()) - 2;
                while (last >= 0 && script::IndentOf(dropped[last]) < 0)
                    last--;

                if (last >= 0 && LineIs(dropped[last], bodyIndent + 4, "return;"))
                {
                    dropped.erase(dropped.begin() + last);
                    rewrites.emplace_back(Replaced(lines, condition, restEnd, dropped));
                }
            }
        }

        return rewrites;
    }

    std::vector<std::pair<int, std::string>> ElseIfRewrites(const std::string& source, const int low, const int high)
    {
        std::vector<std::pair<int, std::string>> rewrites;
        const auto lines = script::SplitLines(source);

        for (auto abort = 0uz; abort + 2uz < lines.size(); abort++)
        {
            if (static_cast<int>(abort) + 1 < low || static_cast<int>(abort) + 1 > high)
                continue;

            const auto indent = script::IndentOf(lines[abort]);
            if (indent < 4 || (lines[abort].substr(indent) != "continue;" && lines[abort].substr(indent) != "return;"))
                continue;

            const auto bodyIndent = indent - 4;
            if (!LineIs(lines[abort + 1uz], bodyIndent, "}"))
                continue;

            auto next = abort + 2uz;
            while (next < lines.size() && script::IndentOf(lines[next]) < 0)
                next++;

            if (next >= lines.size() || !LineStartsWith(lines[next], bodyIndent, "if ("))
                continue;

            auto result = lines;
            result[next] = std::string(bodyIndent, ' ') + "else " + result[next].substr(bodyIndent);
            result.erase(result.begin() + static_cast<std::ptrdiff_t>(abort + 2uz), result.begin() + static_cast<std::ptrdiff_t>(next));
            result.erase(result.begin() + static_cast<std::ptrdiff_t>(abort));
            rewrites.emplace_back(static_cast<int>(abort) + 1, script::JoinLines(result));
        }

        return rewrites;
    }

    std::vector<std::string> DropReturnRewrites(const std::string& source, const int low, const int high)
    {
        std::vector<std::string> rewrites;
        const auto lines = script::SplitLines(source);

        for (auto line = 0uz; line < lines.size(); line++)
        {
            if (static_cast<int>(line) + 1 < low || static_cast<int>(line) + 1 > high)
                continue;

            const auto indent = script::IndentOf(lines[line]);
            if (indent < 0 || !LineIs(lines[line], indent, "return;"))
                continue;

            auto result = lines;
            result.erase(result.begin() + static_cast<std::ptrdiff_t>(line));
            rewrites.emplace_back(script::JoinLines(result));
        }

        return rewrites;
    }

    std::vector<std::string> ElseReturnRewrites(const std::string& source, const int low, const int high)
    {
        std::vector<std::string> rewrites;
        const auto lines = script::SplitLines(source);

        for (auto elseLine = 1uz; elseLine + 1uz < lines.size(); elseLine++)
        {
            if (static_cast<int>(elseLine) + 1 < low || static_cast<int>(elseLine) + 1 > high)
                continue;

            const auto indent = script::IndentOf(lines[elseLine]);
            if (indent < 4 || !LineIs(lines[elseLine], indent, "else") || !LineIs(lines[elseLine + 1uz], indent, "{"))
                continue;

            auto close = elseLine + 2uz;
            while (close < lines.size() && !LineIs(lines[close], indent, "}"))
            {
                if (script::IndentOf(lines[close]) >= 0 && script::IndentOf(lines[close]) < indent)
                    break;

                close++;
            }

            if (close >= lines.size() || !LineIs(lines[close], indent, "}"))
                continue;

            auto next = close + 1uz;
            while (next < lines.size() && script::IndentOf(lines[next]) < 0)
                next++;

            if (next >= lines.size() || !LineIs(lines[next], indent - 4, "}"))
                continue;

            auto previous = static_cast<int>(elseLine) - 1;
            while (previous >= 0 && script::IndentOf(lines[previous]) < 0)
                previous--;

            if (previous < 0)
                continue;

            std::vector<std::string> then;
            int condition;
            if (LineIs(lines[previous], indent, "}"))
            {
                auto open = previous - 1;
                while (open >= 0 && !LineIs(lines[open], indent, "{"))
                    open--;

                if (open < 1)
                    continue;

                condition = open - 1;
                then.assign(lines.begin() + open + 1, lines.begin() + previous);
            }
            else if (script::IndentOf(lines[previous]) == indent + 4)
            {
                condition = previous - 1;
                then.emplace_back(lines[previous]);
            }
            else
                continue;

            if (condition < 0 || !LineStartsWith(lines[condition], indent, "if ("))
                continue;

            const std::string pad(indent, ' ');
            std::vector<std::string> replacement{lines[condition], pad + "{"};
            replacement.insert(replacement.end(), then.begin(), then.end());
            replacement.emplace_back(pad + "    return;");
            replacement.emplace_back(pad + "}");
            replacement.emplace_back("");
            for (auto i = elseLine + 2uz; i < close; i++)
                replacement.emplace_back(lines[i].starts_with("    ") ? lines[i].substr(4uz) : lines[i]);

            rewrites.emplace_back(Replaced(lines, static_cast<std::size_t>(condition), close + 1uz, replacement));
        }

        return rewrites;
    }

    class Fitter
    {
    public:
        Fitter(const script::CompilerIW5& compiler, const xsk::gsc::assembly& original)
            : m_compiler(compiler),
              m_original(original)
        {
        }

        std::string WithSwitchOrders(std::string source) const
        {
            std::string error;
            const auto compiled = m_compiler.Compile(source, true, error);
            if (!compiled)
                return source;

            const auto marks = script::MarksOfAssembly(*compiled);
            const auto lines = script::SplitLines(source);

            std::vector<std::pair<script::StatementMark, std::string>> orders;
            for (auto function = 0uz; function < std::min(m_original.functions.size(), compiled->functions.size()); function++)
            {
                std::vector<const xsk::gsc::instruction*> wanted;
                for (const auto& instruction : m_original.functions[function]->instructions)
                {
                    if (instruction->opcode == opcode::OP_endswitch)
                        wanted.emplace_back(instruction.get());
                }

                std::vector<const xsk::gsc::instruction*> got;
                for (const auto& instruction : compiled->functions[function]->instructions)
                {
                    if (instruction->opcode == opcode::OP_endswitch)
                        got.emplace_back(instruction.get());
                }

                if (wanted.size() != got.size())
                    continue;

                std::map<std::string, std::size_t> labels;
                for (const auto& [index, name] : compiled->functions[function]->labels)
                    labels.emplace(name, index);

                for (auto i = 0uz; i < got.size(); i++)
                {
                    if (SwitchValues(*wanted[i]) == SwitchValues(*got[i]))
                        continue;

                    std::optional<std::size_t> switchIndex;
                    for (const auto& instruction : compiled->functions[function]->instructions)
                    {
                        if (instruction->opcode != opcode::OP_switch)
                            continue;

                        if (const auto label = labels.find(instruction->data[0]); label != labels.end() && label->second == got[i]->index)
                            switchIndex = instruction->index;
                    }

                    if (!switchIndex)
                        continue;

                    std::optional<script::StatementMark> statement;
                    for (const auto& mark : marks)
                    {
                        if (mark.m_function == function && mark.m_instruction <= *switchIndex && script::StartsLine(lines, mark, false)
                            && lines[mark.m_line - 1].compare(mark.m_column - 1, 8uz, "switch (") == 0)
                            statement = mark;
                    }

                    if (!statement)
                        continue;

                    std::string order = "/# switch_order( ";
                    auto first = true;
                    const auto& data = wanted[i]->data;
                    for (auto j = 1uz; j < data.size();)
                    {
                        if (data[j] == "default")
                        {
                            j += 2uz;
                            continue;
                        }

                        const auto isString = data[j + 1uz] != "1";
                        order += (first ? "" : ", ") + (isString ? xsk::utils::string::to_literal(data[j + 2uz]) : data[j + 2uz]);
                        first = false;
                        j += 4uz;
                    }

                    order += " ); #/";
                    orders.emplace_back(*statement, std::move(order));
                }
            }

            std::ranges::sort(orders,
                              [](const auto& x, const auto& y)
                              {
                                  return std::tie(x.first.m_line, x.first.m_column) > std::tie(y.first.m_line, y.first.m_column);
                              });

            auto result = lines;
            for (const auto& [mark, order] : orders)
                script::InsertBefore(result, mark, order);

            return script::JoinLines(result);
        }

        std::optional<std::string> Search(const std::string& source, const SearchLimits limits)
        {
            m_limits = limits;
            m_steps = 0;
            m_visited.clear();

            if (Visit(source, 0))
                return m_result;

            return std::nullopt;
        }

    private:
        bool Visit(const std::string& source, const int depth)
        {
            if (!m_visited.emplace(source).second || ++m_steps > m_limits.m_steps)
                return false;

            std::string error;
            const auto compiled = m_compiler.Compile(source, true, error);
            if (!compiled)
                return false;

            const auto mismatch = FirstMismatch(m_original, *compiled);
            if (!mismatch)
            {
                m_result = source;
                return true;
            }

            if (depth > MAX_DEPTH || static_cast<std::size_t>(mismatch->m_function) >= m_original.functions.size()
                || static_cast<std::size_t>(mismatch->m_function) >= compiled->functions.size())
                return false;

            const auto function = static_cast<std::size_t>(mismatch->m_function);
            const auto candidates = Candidates(source, *compiled, function, mismatch->m_instruction);

            auto tried = 0;
            for (const auto& candidate : candidates)
            {
                if (tried++ >= m_limits.m_width)
                    break;

                if (Visit(candidate, depth + 1))
                    return true;
            }

            return false;
        }

        std::vector<std::string>
            Candidates(const std::string& source, const xsk::gsc::assembly& compiled, const std::size_t function, const long instruction) const
        {
            const auto marks = script::MarksOfAssembly(compiled);
            const auto lines = script::SplitLines(source);

            std::set<int> used;
            auto highest = -1;
            for (const auto& entry : m_original.functions[function]->instructions)
            {
                if (IsLocalVariableCreation(entry->opcode))
                {
                    const auto id = std::stoi(entry->data[0]);
                    used.emplace(id);
                    highest = std::max(highest, id);
                }
                else if (entry->opcode == opcode::OP_FormalParams)
                {
                    for (auto i = 1uz; i < entry->data.size(); i++)
                    {
                        const auto id = std::stoi(entry->data[i]);
                        used.emplace(id);
                        highest = std::max(highest, id);
                    }
                }
            }

            auto firstLine = 1 << 30;
            auto lastLine = 0;
            for (const auto& mark : marks)
            {
                if (mark.m_function != function)
                    continue;

                firstLine = std::min(firstLine, mark.m_line);
                lastLine = std::max(lastLine, mark.m_end_line);
            }

            std::set<std::string> named;
            for (auto line = std::max(1, firstLine - 2); line <= std::min(static_cast<int>(lines.size()), lastLine + 1); line++)
            {
                const auto& text = lines[line - 1];
                for (auto position = text.find("var_"); position != std::string::npos; position = text.find("var_", position))
                {
                    auto end = position + 4uz;
                    while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end])))
                        end++;

                    if (end > position + 4uz)
                        named.emplace(text.substr(position, end - position));

                    position = end;
                }
            }

            std::vector<std::string> texts;
            for (auto id = 0; id <= highest; id++)
            {
                if (!used.contains(id))
                    texts.emplace_back(std::format("/# var_{} = 0; #/", id));
            }

            for (const auto& name : named)
                texts.emplace_back(std::format("/# {} = 0; #/", name));

            const auto wanted = InstructionsOf(*m_original.functions[function]);
            const auto got = InstructionsOf(*compiled.functions[function]);
            if (instruction < static_cast<long>(wanted.size()) && instruction < static_cast<long>(got.size())
                && wanted[instruction]->opcode == got[instruction]->opcode && IsLocalVariableCreation(wanted[instruction]->opcode))
            {
                const auto wantedId = std::stoi(wanted[instruction]->data[0]);
                const auto gotId = std::stoi(got[instruction]->data[0]);
                if (wantedId - gotId > 1)
                {
                    std::string holes = "/# ";
                    auto count = 0;
                    for (auto id = 0; id <= highest && count < wantedId - gotId; id++)
                    {
                        if (!used.contains(id) && !named.contains(std::format("var_{}", id)))
                        {
                            holes += std::format("var_{} = 0; ", id);
                            count++;
                        }
                    }

                    auto top = highest;
                    for (const auto& name : named)
                        top = std::max(top, std::stoi(name.substr(4uz)));

                    for (auto id = top + 1; count < wantedId - gotId; id++)
                    {
                        holes += std::format("var_{} = 0; ", id);
                        count++;
                    }

                    texts.emplace_back(holes + "#/");

                    std::string exact = "/# ";
                    for (auto id = gotId; id < wantedId; id++)
                        exact += std::format("var_{} = 0; ", id);

                    texts.emplace_back(exact + "#/");
                }
            }

            texts.emplace_back("breakpoint;");
            texts.emplace_back("/# continue; #/");
            texts.emplace_back("/# break; #/");
            texts.emplace_back("/# return; #/");

            const auto& originalFunction = *m_original.functions[function];

            auto baseSuffix = 0L;
            {
                std::string error;
                if (const auto base = m_compiler.Compile(OneFunctionSource(source, function), false, error); base && function < base->functions.size())
                    baseSuffix = SuffixMatch(originalFunction, *base->functions[function]);
            }

            std::vector<std::pair<long, std::string>> scored;
            const auto consider = [&](const std::string& candidate)
            {
                std::string error;
                const auto trial = m_compiler.Compile(OneFunctionSource(candidate, function), false, error);
                if (!trial || function >= trial->functions.size())
                    return;

                const auto& trialFunction = *trial->functions[function];
                const auto reached = FunctionMismatch(originalFunction, trialFunction, true);
                if (reached < 0)
                    scored.emplace_back(SCORE_FIT, candidate);
                else if (reached > instruction)
                    scored.emplace_back(reached * SCORE_STEP + SCORE_STEP / 2, candidate);
                else if (reached == instruction)
                {
                    if (const auto suffix = SuffixMatch(originalFunction, trialFunction); suffix > baseSuffix)
                        scored.emplace_back(reached * SCORE_STEP + suffix, candidate);
                }
            };

            for (const auto& mark : marks)
            {
                if (mark.m_function != function || !script::StartsLine(lines, mark, false))
                    continue;

                for (const auto& text : texts)
                {
                    auto before = lines;
                    script::InsertBefore(before, mark, text);
                    consider(script::JoinLines(before));
                }

                for (const auto& text : texts)
                {
                    auto after = lines;
                    script::InsertAfter(after, mark, text);
                    consider(script::JoinLines(after));
                }
            }

            auto rewrites = AbortRewrites(source, firstLine, lastLine);
            {
                auto current = source;
                auto high = lastLine;
                for (auto chain = 0; chain < 6; chain++)
                {
                    const auto next = AbortRewrites(current, firstLine, high);
                    if (next.empty())
                        break;

                    high += static_cast<int>(script::SplitLines(next.back()).size()) - static_cast<int>(script::SplitLines(current).size());
                    current = next.back();
                    if (chain != 0)
                        rewrites.emplace_back(current);
                }
            }

            for (const auto& [startLine, start] : ElseIfRewrites(source, firstLine, lastLine))
            {
                rewrites.emplace_back(start);

                auto current = start;
                auto at = startLine;
                auto high = lastLine - (static_cast<int>(script::SplitLines(source).size()) - static_cast<int>(script::SplitLines(start).size()));
                for (auto chain = 0; chain < 8; chain++)
                {
                    const auto next = ElseIfRewrites(current, at, high);
                    if (next.empty())
                        break;

                    high -= static_cast<int>(script::SplitLines(current).size()) - static_cast<int>(script::SplitLines(next[0].second).size());
                    at = next[0].first;
                    current = next[0].second;
                    rewrites.emplace_back(current);
                }
            }

            for (auto& rewrite : ElseReturnRewrites(source, firstLine, lastLine))
                rewrites.emplace_back(std::move(rewrite));

            for (auto& rewrite : DropReturnRewrites(source, firstLine, lastLine))
                rewrites.emplace_back(std::move(rewrite));

            for (const auto& rewrite : rewrites)
                consider(rewrite);

            if (scored.empty())
            {
                const auto sourceLines = static_cast<int>(script::SplitLines(source).size());
                const auto expand = [&](const std::string& text)
                {
                    const auto high = lastLine + static_cast<int>(script::SplitLines(text).size()) - sourceLines + 2;

                    auto result = AbortRewrites(text, firstLine, high);
                    for (auto& rewrite : DropReturnRewrites(text, firstLine, high))
                        result.emplace_back(std::move(rewrite));
                    for (auto& rewrite : ElseReturnRewrites(text, firstLine, high))
                        result.emplace_back(std::move(rewrite));
                    for (auto& [line, rewrite] : ElseIfRewrites(text, firstLine, high))
                        result.emplace_back(std::move(rewrite));

                    return result;
                };

                std::set<std::string> seen(rewrites.begin(), rewrites.end());
                auto level = std::move(rewrites);
                for (auto round = 0; round < 2 && scored.empty(); round++)
                {
                    std::vector<std::string> next;
                    for (const auto& text : level)
                    {
                        for (auto& rewrite : expand(text))
                        {
                            if (!seen.emplace(rewrite).second)
                                continue;

                            consider(rewrite);
                            next.emplace_back(std::move(rewrite));
                        }
                    }

                    level = std::move(next);
                }
            }

            std::ranges::stable_sort(scored,
                                     [](const auto& x, const auto& y)
                                     {
                                         return x.first > y.first;
                                     });

            std::vector<std::string> candidates;
            candidates.reserve(scored.size());
            for (auto& [score, candidate] : scored)
                candidates.emplace_back(std::move(candidate));

            return candidates;
        }

        const script::CompilerIW5& m_compiler;
        const xsk::gsc::assembly& m_original;
        SearchLimits m_limits{};
        int m_steps = 0;
        std::set<std::string> m_visited;
        std::string m_result;
    };
} // namespace

namespace script
{
    std::optional<std::string> FitSourceIW5(const CompilerIW5& compiler, const xsk::gsc::assembly& original, const std::string& source)
    {
        Fitter fitter(compiler, original);
        const auto ordered = fitter.WithSwitchOrders(source);

        if (auto fitted = fitter.Search(ordered, SearchLimits{.m_steps = 400, .m_width = 3}))
            return fitted;

        return fitter.Search(ordered, SearchLimits{.m_steps = 3000, .m_width = 8});
    }
} // namespace script
