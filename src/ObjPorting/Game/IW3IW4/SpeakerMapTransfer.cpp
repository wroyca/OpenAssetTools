#include "SpeakerMapTransfer.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        std::string DescribeRouting(const std::size_t input, const std::size_t output)
        {
            return std::format(
                "its {} to {}-speaker routing", SPEAKER_MAP_SOURCE_CHANNELS[input] == 1u ? "mono" : "stereo", SPEAKER_MAP_OUTPUT_SPEAKERS[output]);
        }
    } // namespace

    float
        SpeakerGain(const SpeakerMapRouting& map, const unsigned sourceChannels, const unsigned outputSpeakers, const unsigned speaker, const unsigned channel)
    {
        const auto input = static_cast<std::size_t>(std::ranges::find(SPEAKER_MAP_SOURCE_CHANNELS, sourceChannels) - SPEAKER_MAP_SOURCE_CHANNELS.begin());
        const auto output = static_cast<std::size_t>(std::ranges::find(SPEAKER_MAP_OUTPUT_SPEAKERS, outputSpeakers) - SPEAKER_MAP_OUTPUT_SPEAKERS.begin());
        return map.m_routings[input][output].m_gains[speaker * sourceChannels + channel];
    }

    std::expected<SpeakerMapRouting, std::string> RecoverSpeakerMap(const IW3::SpeakerMap& map)
    {
        SpeakerMapRouting result{.m_name = map.name ? map.name : "", .m_is_default = map.isDefault, .m_routings = {}};

        for (auto input = 0uz; input < SPEAKER_MAP_SOURCE_CHANNELS.size(); input++)
        {
            const auto channels = SPEAKER_MAP_SOURCE_CHANNELS[input];
            for (auto output = 0uz; output < SPEAKER_MAP_OUTPUT_SPEAKERS.size(); output++)
            {
                const auto speakers = SPEAKER_MAP_OUTPUT_SPEAKERS[output];
                const auto& channelMap = map.channelMaps[input][output];
                if (channelMap.speakerCount != static_cast<int>(speakers))
                {
                    return std::unexpected(
                        std::format("{} lists {} speakers instead of {}", DescribeRouting(input, output), channelMap.speakerCount, speakers));
                }

                auto& gains = result.m_routings[input][output].m_gains;
                for (auto speaker = 0u; speaker < std::size(channelMap.speakers); speaker++)
                {
                    const auto& levels = channelMap.speakers[speaker];
                    if (speaker >= speakers)
                    {
                        if (levels.speaker != 0 || levels.numLevels != 0 || levels.levels[0] != 0.0f || levels.levels[1] != 0.0f)
                            return std::unexpected(std::format("{} has data in its unused speaker entry {}", DescribeRouting(input, output), speaker));
                        continue;
                    }

                    if (levels.speaker != static_cast<int>(speaker))
                    {
                        return std::unexpected(std::format("{} names speaker {} in position {}, while both engines route by position",
                                                           DescribeRouting(input, output),
                                                           levels.speaker,
                                                           speaker));
                    }
                    if (levels.numLevels != static_cast<int>(channels))
                    {
                        return std::unexpected(
                            std::format("{} gives speaker {} {} levels instead of {}", DescribeRouting(input, output), speaker, levels.numLevels, channels));
                    }

                    for (auto channel = 0u; channel < std::size(levels.levels); channel++)
                    {
                        const auto gain = levels.levels[channel];
                        if (channel >= channels)
                        {
                            if (gain != 0.0f)
                                return std::unexpected(std::format("{} has an unused level for speaker {}", DescribeRouting(input, output), speaker));
                            continue;
                        }
                        if (!std::isfinite(gain))
                            return std::unexpected(std::format("{} has a gain of {} for speaker {}", DescribeRouting(input, output), gain, speaker));

                        gains.emplace_back(gain);
                    }
                }
            }
        }

        return result;
    }

    std::expected<SpeakerMapRouting, std::string> RecoverSpeakerMap(const IW4::SpeakerMap& map)
    {
        SpeakerMapRouting result{.m_name = map.name ? map.name : "", .m_is_default = map.isDefault, .m_routings = {}};

        for (auto input = 0uz; input < SPEAKER_MAP_SOURCE_CHANNELS.size(); input++)
        {
            const auto channels = SPEAKER_MAP_SOURCE_CHANNELS[input];
            for (auto output = 0uz; output < SPEAKER_MAP_OUTPUT_SPEAKERS.size(); output++)
            {
                const auto speakers = SPEAKER_MAP_OUTPUT_SPEAKERS[output];
                const auto& levels = map.channelMaps[input].speakers[output];
                if (levels.levelCount != speakers * channels)
                {
                    return std::unexpected(
                        std::format("{} has {} levels instead of {}", DescribeRouting(input, output), levels.levelCount, speakers * channels));
                }
                if (!levels.levels)
                    return std::unexpected(std::format("{} has {} levels but no data", DescribeRouting(input, output), levels.levelCount));
                if (std::ranges::any_of(levels.unknown_1,
                                        [](const unsigned char byte)
                                        {
                                            return byte != 0u;
                                        }))
                    return std::unexpected(std::format("{} has data in its padding", DescribeRouting(input, output)));

                auto& gains = result.m_routings[input][output].m_gains;
                for (auto index = 0u; index < levels.levelCount; index++)
                {
                    const auto& level = levels.levels[index];
                    const auto speaker = index / channels;
                    const auto channel = index % channels;
                    if (level.speaker != speaker || level.channel != channel)
                    {
                        return std::unexpected(
                            std::format("{} lists channel {} to speaker {} in place of channel {} to speaker {}, while the engine routes by position",
                                        DescribeRouting(input, output),
                                        level.channel,
                                        level.speaker,
                                        channel,
                                        speaker));
                    }
                    if (level.unused[0] != 0u || level.unused[1] != 0u)
                        return std::unexpected(std::format("{} has data in the padding of level {}", DescribeRouting(input, output), index));
                    if (!std::isfinite(level.gain))
                        return std::unexpected(std::format("{} has a gain of {} for speaker {}", DescribeRouting(input, output), level.gain, speaker));

                    gains.emplace_back(level.gain);
                }
            }
        }

        return result;
    }

    IW3::SpeakerMap* BuildSpeakerMapIW3(MemoryManager& memory, const SpeakerMapRouting& map)
    {
        auto* result = memory.Alloc<IW3::SpeakerMap>();
        result->isDefault = map.m_is_default;
        result->name = memory.Dup(map.m_name.c_str());

        for (auto input = 0uz; input < SPEAKER_MAP_SOURCE_CHANNELS.size(); input++)
        {
            const auto channels = SPEAKER_MAP_SOURCE_CHANNELS[input];
            for (auto output = 0uz; output < SPEAKER_MAP_OUTPUT_SPEAKERS.size(); output++)
            {
                const auto speakers = SPEAKER_MAP_OUTPUT_SPEAKERS[output];
                const auto& gains = map.m_routings[input][output].m_gains;
                auto& channelMap = result->channelMaps[input][output];
                channelMap.speakerCount = static_cast<int>(speakers);
                for (auto speaker = 0u; speaker < speakers; speaker++)
                {
                    auto& levels = channelMap.speakers[speaker];
                    levels.speaker = static_cast<int>(speaker);
                    levels.numLevels = static_cast<int>(channels);
                    for (auto channel = 0u; channel < channels; channel++)
                        levels.levels[channel] = gains[speaker * channels + channel];
                }
            }
        }

        return result;
    }

    IW4::SpeakerMap* BuildSpeakerMapIW4(MemoryManager& memory, const SpeakerMapRouting& map)
    {
        auto* result = memory.Alloc<IW4::SpeakerMap>();
        result->isDefault = map.m_is_default;
        result->name = memory.Dup(map.m_name.c_str());

        for (auto input = 0uz; input < SPEAKER_MAP_SOURCE_CHANNELS.size(); input++)
        {
            const auto channels = SPEAKER_MAP_SOURCE_CHANNELS[input];
            for (auto output = 0uz; output < SPEAKER_MAP_OUTPUT_SPEAKERS.size(); output++)
            {
                const auto speakers = SPEAKER_MAP_OUTPUT_SPEAKERS[output];
                const auto& gains = map.m_routings[input][output].m_gains;
                auto& levels = result->channelMaps[input].speakers[output];
                levels.levelCount = static_cast<unsigned char>(speakers * channels);
                levels.levels = memory.Alloc<IW4::MSSSpeakerLevel>(speakers * channels);
                for (auto index = 0u; index < speakers * channels; index++)
                {
                    auto& level = levels.levels[index];
                    level.channel = static_cast<unsigned char>(index % channels);
                    level.speaker = static_cast<unsigned char>(index / channels);
                    level.gain = gains[index];
                }
            }
        }

        return result;
    }
} // namespace porting::iw3_iw4
