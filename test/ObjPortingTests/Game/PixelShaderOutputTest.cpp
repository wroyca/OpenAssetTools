#include "Game/IW3IW4/Material/PixelShaderOutput.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace
{
    constexpr std::uint32_t PS_3_0 = 0xffff0300u;
    constexpr std::uint32_t END = 0x0000ffffu;

    constexpr std::uint32_t TEMP = 0;
    constexpr std::uint32_t INPUT = 1;
    constexpr std::uint32_t CONST = 2;
    constexpr std::uint32_t COLOR_OUT = 8;
    constexpr std::uint32_t SAMPLER = 10;
    constexpr std::uint32_t CONST_BOOL = 14;
    constexpr std::uint32_t PREDICATE = 19;

    constexpr std::uint32_t MOV = 1;
    constexpr std::uint32_t ADD = 2;
    constexpr std::uint32_t MUL = 5;
    constexpr std::uint32_t LIT = 16;
    constexpr std::uint32_t REP = 38;
    constexpr std::uint32_t ENDREP = 39;
    constexpr std::uint32_t IF = 40;
    constexpr std::uint32_t ELSE = 42;
    constexpr std::uint32_t ENDIF = 43;
    constexpr std::uint32_t TEXKILL = 65;
    constexpr std::uint32_t TEX = 66;

    constexpr std::uint32_t IDENTITY = 0xe4;
    constexpr std::uint32_t WWWW = 0xff;

    std::uint32_t Register(const std::uint32_t type, const std::uint32_t number)
    {
        return 0x80000000u | ((type & 7u) << 28) | ((type & 0x18u) << 8) | number;
    }

    std::uint32_t Destination(const std::uint32_t type, const std::uint32_t number, const std::uint32_t mask = 0xf)
    {
        return Register(type, number) | (mask << 16);
    }

    std::uint32_t Source(const std::uint32_t type, const std::uint32_t number, const std::uint32_t swizzle = IDENTITY)
    {
        return Register(type, number) | (swizzle << 16);
    }

    class Program
    {
    public:
        Program& Op(const std::uint32_t opcode, const std::initializer_list<std::uint32_t> parameters, const std::uint32_t flags = 0)
        {
            m_tokens.emplace_back(opcode | (static_cast<std::uint32_t>(parameters.size()) << 24) | flags);
            m_tokens.insert(m_tokens.end(), parameters);
            return *this;
        }

        std::vector<std::uint32_t> Build() const
        {
            auto tokens = m_tokens;
            tokens.emplace_back(END);
            return tokens;
        }

    private:
        std::vector<std::uint32_t> m_tokens{PS_3_0};
    };

    Program SampleColorMap()
    {
        Program program;
        program.Op(TEX, {Destination(TEMP, 0), Source(INPUT, 0), Source(SAMPLER, 0)});
        return program;
    }

    TEST_CASE("The pixel shader analysis traces a sampler channel to the color output", "[porting][material][shader]")
    {
        SECTION("straight alpha")
        {
            const auto program = SampleColorMap().Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(output->m_alpha);
            CHECK(!output->m_color);
            CHECK(!output->m_kill);
        }

        SECTION("premultiplied alpha")
        {
            const auto program = SampleColorMap()
                                     .Op(MUL, {Destination(TEMP, 1, 0x7), Source(TEMP, 0), Source(TEMP, 0, WWWW)})
                                     .Op(MOV, {Destination(TEMP, 1, 0x8), Source(TEMP, 0)})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 1)})
                                     .Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(output->m_alpha);
            CHECK(output->m_color);
        }

        SECTION("red channel")
        {
            const auto program = SampleColorMap()
                                     .Op(MUL, {Destination(TEMP, 1), Source(TEMP, 0, 0x00), Source(CONST, 0)})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 1)})
                                     .Build();
            const auto red = porting::iw3_iw4::TraceSamplerChannel(program, 0, 0);
            REQUIRE(red);
            CHECK(red->m_alpha);
            CHECK(red->m_color);
            const auto alpha = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(alpha);
            CHECK(!alpha->m_alpha);
        }

        SECTION("another sampler")
        {
            const auto program = SampleColorMap().Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 1, 3);
            REQUIRE(output);
            CHECK(!output->m_alpha);
        }

        SECTION("overwritten alpha")
        {
            const auto program =
                SampleColorMap().Op(MOV, {Destination(TEMP, 0, 0x8), Source(CONST, 0)}).Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(!output->m_alpha);
        }
    }

    TEST_CASE("The pixel shader analysis merges branches by what every path computes", "[porting][material][shader]")
    {
        SECTION("both branches")
        {
            const auto program = SampleColorMap()
                                     .Op(IF, {Source(CONST_BOOL, 0)})
                                     .Op(MOV, {Destination(TEMP, 1), Source(TEMP, 0)})
                                     .Op(ELSE, {})
                                     .Op(ADD, {Destination(TEMP, 1), Source(TEMP, 0), Source(CONST, 0)})
                                     .Op(ENDIF, {})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 1)})
                                     .Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(output->m_alpha);
        }

        SECTION("one branch")
        {
            const auto program = SampleColorMap()
                                     .Op(IF, {Source(CONST_BOOL, 0)})
                                     .Op(MOV, {Destination(TEMP, 1), Source(TEMP, 0)})
                                     .Op(ELSE, {})
                                     .Op(MOV, {Destination(TEMP, 1), Source(CONST, 0)})
                                     .Op(ENDIF, {})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 1)})
                                     .Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(!output->m_alpha);
        }

        SECTION("no else")
        {
            const auto program = SampleColorMap()
                                     .Op(MOV, {Destination(TEMP, 1), Source(CONST, 0)})
                                     .Op(IF, {Source(CONST_BOOL, 0)})
                                     .Op(MOV, {Destination(TEMP, 1), Source(TEMP, 0)})
                                     .Op(ENDIF, {})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 1)})
                                     .Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(!output->m_alpha);
        }

        SECTION("unterminated")
        {
            const auto program = SampleColorMap().Op(IF, {Source(CONST_BOOL, 0)}).Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            CHECK(!porting::iw3_iw4::TraceSamplerChannel(program, 0, 3));
        }
    }

    TEST_CASE("The pixel shader analysis finds a texkill by a sampler channel", "[porting][material][shader]")
    {
        SECTION("unconditional")
        {
            const auto program = SampleColorMap()
                                     .Op(ADD, {Destination(TEMP, 1), Source(TEMP, 0, WWWW), Source(CONST, 0)})
                                     .Op(TEXKILL, {Destination(TEMP, 1)})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(CONST, 1)})
                                     .Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(!output->m_alpha);
            CHECK(output->m_kill);
        }

        SECTION("conditional")
        {
            const auto program = SampleColorMap()
                                     .Op(IF, {Source(CONST_BOOL, 0)})
                                     .Op(TEXKILL, {Destination(TEMP, 0)})
                                     .Op(ENDIF, {})
                                     .Op(MOV, {Destination(COLOR_OUT, 0), Source(CONST, 1)})
                                     .Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(output);
            CHECK(!output->m_kill);
        }
    }

    TEST_CASE("The pixel shader analysis refuses what it doesn't model", "[porting][material][shader]")
    {
        SECTION("unknown instruction")
        {
            const auto program =
                SampleColorMap().Op(LIT, {Destination(TEMP, 1), Source(TEMP, 0)}).Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(!output);
            CHECK(output.error().contains("opcode 16"));
        }

        SECTION("loop")
        {
            const auto program = SampleColorMap().Op(REP, {Source(7, 0)}).Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Op(ENDREP, {}).Build();
            CHECK(!porting::iw3_iw4::TraceSamplerChannel(program, 0, 3));
        }

        SECTION("predication")
        {
            const auto program = SampleColorMap().Op(MOV, {Destination(COLOR_OUT, 0), Source(PREDICATE, 0), Source(TEMP, 0)}, 1u << 28).Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(!output);
            CHECK(output.error().contains("predicated"));
        }

        SECTION("relative addressing")
        {
            const auto program = SampleColorMap().Op(MOV, {Destination(COLOR_OUT, 0), Source(CONST, 0) | (1u << 13), Source(0, 0)}).Build();
            const auto output = porting::iw3_iw4::TraceSamplerChannel(program, 0, 3);
            REQUIRE(!output);
            CHECK(output.error().contains("relative addressing"));
        }

        SECTION("predicate branch")
        {
            const auto program = SampleColorMap().Op(IF, {Source(PREDICATE, 0)}).Op(ENDIF, {}).Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            CHECK(!porting::iw3_iw4::TraceSamplerChannel(program, 0, 3));
        }

        SECTION("other shader model")
        {
            auto program = SampleColorMap().Op(MOV, {Destination(COLOR_OUT, 0), Source(TEMP, 0)}).Build();
            program[0] = 0xffff0200u;
            CHECK(!porting::iw3_iw4::TraceSamplerChannel(program, 0, 3));
        }
    }
} // namespace
