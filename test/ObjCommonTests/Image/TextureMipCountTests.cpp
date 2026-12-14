#include "Image/ImageFormat.h"
#include "Image/Texture.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <tuple>

using namespace image;

namespace
{
    TEST_CASE("Texture mip counts follow the D3D convention", "[image][texture]")
    {
        const auto [type, width, height, depth, expected] = GENERATE(std::tuple{TextureType::T_2D, 1u, 1u, 1u, 1},
                                                                     std::tuple{TextureType::T_2D, 4u, 4u, 1u, 3},
                                                                     std::tuple{TextureType::T_2D, 512u, 300u, 1u, 10},
                                                                     std::tuple{TextureType::T_2D, 300u, 4u, 1u, 9},
                                                                     std::tuple{TextureType::T_2D, 640u, 16u, 1u, 10},
                                                                     std::tuple{TextureType::T_2D, 3u, 2u, 1u, 2},
                                                                     std::tuple{TextureType::T_CUBE, 8u, 8u, 1u, 4},
                                                                     std::tuple{TextureType::T_3D, 4u, 4u, 8u, 4},
                                                                     std::tuple{TextureType::T_3D, 4u, 4u, 5u, 3});
        CAPTURE(width, height, depth);

        const auto texture = Texture::CreateForType(type, &format::BC1, width, height, depth, true);
        CHECK(texture->GetMipMapCount() == expected);
    }

    TEST_CASE("Texture mip levels shrink by truncation down to one texel", "[image][texture]")
    {
        const auto texture = Texture::CreateForType(TextureType::T_2D, &format::R8, 300u, 4u, 1u, true);
        CHECK(texture->GetSizeOfMipLevel(0) == 1200u);
        CHECK(texture->GetSizeOfMipLevel(1) == 300u);
        CHECK(texture->GetSizeOfMipLevel(2) == 75u);
        CHECK(texture->GetSizeOfMipLevel(3) == 37u);
        CHECK(texture->GetSizeOfMipLevel(8) == 1u);
    }
} // namespace
