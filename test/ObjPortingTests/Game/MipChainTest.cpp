#include "Game/IW3IW4/ImageTransfer.h"
#include "Image/D3DFormat.h"
#include "Image/ImageFormat.h"
#include "Image/Texture.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <tuple>

using namespace porting::iw3_iw4;

namespace
{
    TEST_CASE("The engines count one mip more than D3D when the largest dimension is not a power of two", "[porting][image]")
    {
        const auto [width, height, depth, engineCount, d3dCount] = GENERATE(std::tuple{1u, 1u, 1u, 1u, 1},
                                                                            std::tuple{32u, 1u, 1u, 6u, 6},
                                                                            std::tuple{512u, 300u, 1u, 10u, 10},
                                                                            std::tuple{16u, 6u, 1u, 5u, 5},
                                                                            std::tuple{300u, 4u, 1u, 10u, 9},
                                                                            std::tuple{640u, 16u, 1u, 11u, 10},
                                                                            std::tuple{3u, 2u, 1u, 3u, 2},
                                                                            std::tuple{4u, 4u, 5u, 4u, 3});
        CAPTURE(width, height, depth);

        CHECK(EngineMipCount(width, height, depth, true) == engineCount);
        CHECK(EngineMipCount(width, height, depth, false) == 1u);

        const auto texture =
            image::Texture::CreateForType(depth > 1u ? image::TextureType::T_3D : image::TextureType::T_2D, &image::format::R8, width, height, depth, true);
        CHECK(texture->GetMipMapCount() == d3dCount);

        CHECK(CheckMipChain(width, height, depth, true).has_value() == (static_cast<int>(engineCount) != d3dCount));
        CHECK(!CheckMipChain(width, height, depth, false));
    }

    TEST_CASE("Mip chain sizes follow the engines where they agree with D3D", "[porting][image]")
    {
        CHECK(EmbeddedDataSize(oat::D3DFMT_L8, MAP_TYPE_2D, 32u, 1u, 1u, true) == 63u);
        CHECK(EmbeddedDataSize(oat::D3DFMT_DXT1, MAP_TYPE_2D, 16u, 6u, 1u, true) == 64u + 16u + 8u + 8u + 8u);
        CHECK(EmbeddedDataSize(oat::D3DFMT_A8R8G8B8, MAP_TYPE_CUBE, 2u, 2u, 1u, true) == 6u * (16u + 4u));
        CHECK(EmbeddedDataSize(oat::D3DFMT_DXT3, MAP_TYPE_2D, 300u, 4u, 1u, false) == 75u * 16u);
    }
} // namespace
