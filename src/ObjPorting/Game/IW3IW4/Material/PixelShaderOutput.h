#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace porting::iw3_iw4
{
    struct SamplerChannelOutput
    {
        bool m_alpha;
        bool m_color;
        bool m_kill;
    };

    [[nodiscard]] std::expected<SamplerChannelOutput, std::string>
        TraceSamplerChannel(std::span<const std::uint32_t> program, unsigned sampler, unsigned channel);

    inline constexpr unsigned SAMPLER_TEXTURE_2D = 2;
    inline constexpr unsigned SAMPLER_TEXTURE_CUBE = 3;
    inline constexpr unsigned SAMPLER_TEXTURE_VOLUME = 4;

    [[nodiscard]] std::expected<unsigned, std::string> SamplerTextureType(std::span<const std::uint32_t> program, unsigned sampler);
} // namespace porting::iw3_iw4
