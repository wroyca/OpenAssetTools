#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Utils/MemoryManager.h"

#include <array>
#include <expected>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::array SPEAKER_MAP_SOURCE_CHANNELS{1u, 2u};
    constexpr std::array SPEAKER_MAP_OUTPUT_SPEAKERS{2u, 6u};

    struct SpeakerRouting
    {
        std::vector<float> m_gains;
    };

    struct SpeakerMapRouting
    {
        std::string m_name;
        bool m_is_default;
        std::array<std::array<SpeakerRouting, SPEAKER_MAP_OUTPUT_SPEAKERS.size()>, SPEAKER_MAP_SOURCE_CHANNELS.size()> m_routings;
    };

    [[nodiscard]] float SpeakerGain(const SpeakerMapRouting& map, unsigned sourceChannels, unsigned outputSpeakers, unsigned speaker, unsigned channel);

    [[nodiscard]] std::expected<SpeakerMapRouting, std::string> RecoverSpeakerMap(const IW3::SpeakerMap& map);
    [[nodiscard]] std::expected<SpeakerMapRouting, std::string> RecoverSpeakerMap(const IW4::SpeakerMap& map);

    [[nodiscard]] IW3::SpeakerMap* BuildSpeakerMapIW3(MemoryManager& memory, const SpeakerMapRouting& map);
    [[nodiscard]] IW4::SpeakerMap* BuildSpeakerMapIW4(MemoryManager& memory, const SpeakerMapRouting& map);
} // namespace porting::iw3_iw4
