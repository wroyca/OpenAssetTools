#include "Game/IW5/Script/ScriptDrawsIW5.h"

#include "Game/IW5/Script/ScriptCompilerIW5.h"
#include "xsk/gsc/common/assembly.hpp"
#include "xsk/stdinc.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

using namespace script;

namespace
{
    std::vector<std::uint32_t> SequentialDraws(const std::size_t count)
    {
        std::vector<std::uint32_t> values;
        DrawStream stream(0u);
        for (auto i = 0uz; i < count; i++)
            values.emplace_back(stream.Next());

        return values;
    }

    TEST_CASE("ScriptDrawsIW5: Draws the MSVC rand sequence", "[iw5][script]")
    {
        const auto values = SequentialDraws(5uz);

        REQUIRE(values == std::vector<std::uint32_t>{41u, 18467u, 6334u, 26500u, 19169u});
    }

    TEST_CASE("ScriptDrawsIW5: Jumps ahead to a position", "[iw5][script]")
    {
        const auto values = SequentialDraws(600000uz);

        for (const auto position : {0uz, 1uz, 2uz, 255uz, 4096uz, 63236uz, 529634uz})
        {
            DrawStream stream(position);
            REQUIRE(stream.Next() == values[position]);
            REQUIRE(stream.Next() == values[position + 1uz]);
        }
    }

    TEST_CASE("ScriptDrawsIW5: Writes and reads placements", "[iw5][script]")
    {
        DrawPlacement placement;
        placement.m_start = 63236u;
        placement.m_skips = {
            {.m_instruction = 7uz,   .m_count = 2u  },
            {.m_instruction = 120uz, .m_count = 301u},
        };

        const auto text = PlacementToString(placement);
        REQUIRE(text == "63236 7:2 120:301");

        const auto parsed = PlacementFromString(text);
        REQUIRE(parsed);
        REQUIRE(parsed->m_start == 63236u);
        REQUIRE(parsed->m_skips.size() == 2uz);
        REQUIRE(parsed->m_skips[1].m_instruction == 120uz);
        REQUIRE(parsed->m_skips[1].m_count == 301u);
    }

    TEST_CASE("ScriptDrawsIW5: Rejects malformed placements", "[iw5][script]")
    {
        REQUIRE(!PlacementFromString(""));
        REQUIRE(!PlacementFromString("start"));
        REQUIRE(!PlacementFromString("12x"));
        REQUIRE(!PlacementFromString("12 7"));
        REQUIRE(!PlacementFromString("12 7:"));
    }

    TEST_CASE("ScriptDrawsIW5: Fills string operands from the placement", "[iw5][script]")
    {
        const CompilerIW5 compiler;

        std::string error;
        const auto assembly = compiler.Compile("main()\n{\n    level.a = \"x\";\n    level.b = \"y\";\n}\n", false, error);
        REQUIRE(assembly);

        std::vector<std::uint8_t> bytecode;
        std::vector<std::uint8_t> stack;
        compiler.Assemble(*assembly, bytecode, stack);

        const auto draws = DrawsOfAssembly(*assembly);
        REQUIRE(draws.size() == 2uz);
        REQUIRE(draws[0].m_kind == DrawKind::STRING);

        DrawPlacement placement;
        placement.m_start = 100u;
        placement.m_skips = {
            {.m_instruction = draws[1].m_instruction, .m_count = 3u},
        };
        FillOperands(bytecode, draws, placement);

        const auto values = SequentialDraws(110uz);
        const auto operand = [&bytecode](const Draw& draw)
        {
            return static_cast<std::uint32_t>(bytecode[draw.m_operand] | bytecode[draw.m_operand + 1uz] << 8u);
        };

        REQUIRE(operand(draws[0]) == values[100]);
        REQUIRE(operand(draws[1]) == values[104]);
    }
} // namespace
