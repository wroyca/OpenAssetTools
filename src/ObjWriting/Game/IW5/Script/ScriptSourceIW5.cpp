#include "ScriptSourceIW5.h"

#include "xsk/gsc/common/assembly.hpp"
#include "xsk/stdinc.hpp"

#include <algorithm>

namespace
{
    bool OpensLoneBody(const std::string& line)
    {
        const auto first = line.find_first_not_of(' ');
        if (first == std::string::npos)
            return false;

        const auto text = line.substr(first);
        if (text == "{")
            return false;

        return text.starts_with("if") || text.starts_with("else") || text.starts_with("while") || text.starts_with("for");
    }

    bool IsBlank(const std::string& text)
    {
        return text.find_first_not_of(' ') == std::string::npos;
    }
} // namespace

namespace script
{
    std::vector<std::string> SplitLines(const std::string& text)
    {
        std::vector<std::string> lines;
        std::string current;
        for (const auto c : text)
        {
            if (c == '\n')
            {
                lines.emplace_back(std::move(current));
                current.clear();
            }
            else
                current += c;
        }

        lines.emplace_back(std::move(current));
        return lines;
    }

    std::string JoinLines(const std::vector<std::string>& lines)
    {
        std::string text;
        for (auto i = 0uz; i < lines.size(); i++)
        {
            text += lines[i];
            if (i + 1uz < lines.size())
                text += '\n';
        }

        return text;
    }

    int IndentOf(const std::string& line)
    {
        const auto first = line.find_first_not_of(' ');
        return first == std::string::npos ? -1 : static_cast<int>(first);
    }

    std::vector<StatementMark> MarksOfAssembly(const xsk::gsc::assembly& assembly)
    {
        std::vector<StatementMark> marks;
        for (auto function = 0uz; function < assembly.functions.size(); function++)
        {
            for (const auto& instruction : assembly.functions[function]->instructions)
            {
                if (instruction->opcode != xsk::gsc::opcode::OP_StmtMark)
                    continue;

                marks.emplace_back(instruction->index,
                                   function,
                                   std::stoi(instruction->data[0]),
                                   std::stoi(instruction->data[1]),
                                   std::stoi(instruction->data[2]),
                                   std::stoi(instruction->data[3]));
            }
        }

        return marks;
    }

    std::string StripDeveloperBlocks(std::string text)
    {
        while (true)
        {
            const auto begin = text.find("/#");
            if (begin == std::string::npos)
                break;

            const auto end = text.find("#/", begin);
            if (end == std::string::npos)
                break;

            text.erase(begin, end + 2uz - begin);
        }

        return text;
    }

    bool StartsLine(const std::vector<std::string>& lines, const StatementMark& mark, const bool afterDeveloperBlocks)
    {
        const auto line = lines[mark.m_line - 1].substr(0uz, mark.m_column - 1);
        const auto prefix = afterDeveloperBlocks ? StripDeveloperBlocks(line) : line;
        const auto first = prefix.find_first_not_of(' ');
        if (first == std::string::npos)
            return true;

        if (afterDeveloperBlocks)
            return prefix.compare(first, 4uz, "else") == 0;

        return prefix.substr(first) == "else ";
    }

    bool NeedsBraces(const std::vector<std::string>& lines, const StatementMark& mark)
    {
        if (!IsBlank(StripDeveloperBlocks(lines[mark.m_line - 1].substr(0uz, mark.m_column - 1))))
            return true;

        auto previous = mark.m_line - 2;
        while (previous >= 0 && IsBlank(lines[previous]))
            previous--;

        return previous >= 0 && OpensLoneBody(lines[previous]);
    }

    void InsertBefore(std::vector<std::string>& lines, const StatementMark& mark, const std::string& text)
    {
        const auto braces = NeedsBraces(lines, mark);
        if (braces)
        {
            auto& end = lines[mark.m_end_line - 1];
            end.insert(std::min<std::size_t>(mark.m_end_column - 1, end.size()), " }");
        }

        lines[mark.m_line - 1].insert(mark.m_column - 1, (braces ? "{ " : "") + text + " ");
    }

    void InsertAfter(std::vector<std::string>& lines, const StatementMark& mark, const std::string& text)
    {
        const auto braces = NeedsBraces(lines, mark);

        auto& end = lines[mark.m_end_line - 1];
        end.insert(std::min<std::size_t>(mark.m_end_column - 1, end.size()), " " + text + (braces ? " }" : ""));

        if (braces)
            lines[mark.m_line - 1].insert(mark.m_column - 1, "{ ");
    }
} // namespace script
