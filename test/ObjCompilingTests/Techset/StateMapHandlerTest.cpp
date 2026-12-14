#include "Techset/StateMap/StateMapHandler.h"

#include "Game/IW4/Techset/TechsetConstantsIW4.h"
#include "Techset/StateMap/StateMapReader.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <sstream>
#include <string>

namespace
{
    constexpr std::uint32_t STATE_BITS_1 = 0xe00e0002u;

    constexpr auto ALPHA_TEST_FROM_BLEND = R"(alphaTest
{
    mtlAlphaTest == Always && mtlBlendOp == Add && mtlSrcBlend == SrcAlpha && mtlDestBlend == InvSrcAlpha:
        GT0;
    default:
        passthrough;
}

blendFunc
{
    default:
        passthrough;
}

separateAlphaBlendFunc
{
    mtlBlendOp == Disable:
        Disable, One, Zero;
    default:
        Add, InvDestAlpha, One;
}

cullFace
{
    default:
        passthrough;
}

depthTest
{
    default:
        passthrough;
}

depthWrite
{
    default:
        passthrough;
}

colorWrite
{
    default:
        passthrough;
}

gammaWrite
{
    default:
        passthrough;
}

polygonOffset
{
    default:
        passthrough;
}

stencil
{
    default:
        passthrough;
}

wireframe
{
    default:
        passthrough;
}
)";

    TEST_CASE("State map variables take the value of the whole state bits field", "[techset][statemap]")
    {
        const auto [input, output] = GENERATE(std::pair{0x00124965u, 0x01285165u},
                                              std::pair{0x00124961u, 0x01284961u},
                                              std::pair{0x00124966u, 0x01284966u},
                                              std::pair{0x00124925u, 0x01284925u},
                                              std::pair{0x00124812u, 0x00124812u});
        CAPTURE(input, output);

        std::istringstream stream(ALPHA_TEST_FROM_BLEND);
        const state_map::StateMapReader reader(stream, "test.sm", "test", IW4::stateMapLayout);
        const auto stateMap = reader.ReadStateMapDefinition();
        REQUIRE(stateMap);

        const state_map::StateMapHandler handler(IW4::stateMapLayout, *stateMap);
        const std::uint32_t base[2]{input, STATE_BITS_1};
        std::uint32_t out[2]{};
        handler.ApplyStateMap(base, out);

        CHECK(out[0] == output);
        CHECK(out[1] == STATE_BITS_1);
    }
} // namespace
