#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace xsk::gsc
{
    struct assembly;
}

namespace script
{
    struct StatementMark
    {
        std::size_t m_instruction;
        std::size_t m_function;
        int m_line;
        int m_column;
        int m_end_line;
        int m_end_column;
    };

    [[nodiscard]] std::vector<std::string> SplitLines(const std::string& text);
    [[nodiscard]] std::string JoinLines(const std::vector<std::string>& lines);
    [[nodiscard]] int IndentOf(const std::string& line);

    [[nodiscard]] std::vector<StatementMark> MarksOfAssembly(const xsk::gsc::assembly& assembly);
    [[nodiscard]] std::string StripDeveloperBlocks(std::string text);
    [[nodiscard]] bool StartsLine(const std::vector<std::string>& lines, const StatementMark& mark, bool afterDeveloperBlocks);
    [[nodiscard]] bool NeedsBraces(const std::vector<std::string>& lines, const StatementMark& mark);

    void InsertBefore(std::vector<std::string>& lines, const StatementMark& mark, const std::string& text);
    void InsertAfter(std::vector<std::string>& lines, const StatementMark& mark, const std::string& text);
} // namespace script
