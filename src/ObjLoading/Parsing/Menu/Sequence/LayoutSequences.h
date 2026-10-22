#pragma once

#include "Parsing/Menu/MenuFileParser.h"

#include <memory>
#include <vector>

namespace menu
{
    class LayoutSequences
    {
    public:
        static void EnsureIsLayoutMenu(const MenuFileParserState* state, const TokenPos& pos);

        static void EnsureIsNotLayoutMenu(const MenuFileParserState* state, const TokenPos& pos, const char* what);

        static void EnsureCompactPropertiesHaveThreshold(const MenuFileParserState* state, const TokenPos& pos);

        static void SetRect(const MenuFileParserState* state, const TokenPos& pos, double x, double y, double w, double h);

        static std::vector<std::unique_ptr<MenuFileParser::sequence_t>> CreateMenuSequences();
        static std::vector<std::unique_ptr<MenuFileParser::sequence_t>> CreateItemSequences();
    };
} // namespace menu
