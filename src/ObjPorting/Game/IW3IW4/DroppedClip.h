#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr int RANDOM_VALUES = 32768;
    constexpr int IW4X_IW3_CLIP_FALLBACK_PERCENT_MIN = 0;
    constexpr int IW4X_IW3_CLIP_FALLBACK_PERCENT_MAX = 100;
    constexpr int IW4_DROP_CLIP_PERCENT_MIN_DEFAULT = 30;
    constexpr int IW4_DROP_CLIP_PERCENT_MAX_DEFAULT = 100;

    struct DroppedStock
    {
        int m_clip_size;
        int m_minimum;
        int m_maximum;

        [[nodiscard]] int Low() const
        {
            return std::min(m_minimum, m_maximum);
        }

        [[nodiscard]] int High() const
        {
            return std::max(m_minimum, m_maximum);
        }
    };

    struct DroppedClipDistribution
    {
        bool m_draws;
        std::map<int, std::uint32_t> m_counts;

        bool operator==(const DroppedClipDistribution& other) const = default;
    };

    inline int Iw4DroppedClip(const int clipSize, const int percent)
    {
        return static_cast<int>(static_cast<float>(clipSize) * (static_cast<float>(percent) / 100.0f) + 0.5f);
    }

    inline int Iw3DroppedClip(const int clipSize, const int random)
    {
        if (clipSize == 1)
            return 1;
        return random % (clipSize + 1);
    }

    inline int CapDroppedClip(const int clip, const int high)
    {
        return std::min(clip, high);
    }

    inline DroppedClipDistribution Iw3DroppedClipDistribution(const DroppedStock& stock)
    {
        DroppedClipDistribution distribution{stock.m_clip_size != 1, {}};
        if (stock.High() <= 0)
            return {false, {}};
        for (auto random = 0; random < RANDOM_VALUES; random++)
            distribution.m_counts[CapDroppedClip(Iw3DroppedClip(stock.m_clip_size, random), stock.High())]++;
        return distribution;
    }

    inline DroppedClipDistribution Iw4DroppedClipDistribution(const DroppedStock& stock, const int percentMin, const int percentMax)
    {
        if (stock.High() <= 0)
            return {false, {}};
        if (stock.m_clip_size == 1)
            return {false, {{CapDroppedClip(1, stock.High()), RANDOM_VALUES}}};
        if (percentMax <= percentMin)
            return {false, {{CapDroppedClip(Iw4DroppedClip(stock.m_clip_size, percentMax), stock.High()), RANDOM_VALUES}}};

        const auto span = static_cast<std::int64_t>(percentMax) - percentMin + 1;
        DroppedClipDistribution distribution{true, {}};
        if (span > RANDOM_VALUES)
        {
            for (auto random = 0; random < RANDOM_VALUES; random++)
                distribution.m_counts[CapDroppedClip(Iw4DroppedClip(stock.m_clip_size, percentMin + random), stock.High())]++;
            return distribution;
        }
        const auto n = static_cast<int>(span);
        const auto quotient = static_cast<std::uint32_t>(RANDOM_VALUES / n);
        const auto remainder = RANDOM_VALUES % n;
        for (auto residue = 0; residue < n; residue++)
            distribution.m_counts[CapDroppedClip(Iw4DroppedClip(stock.m_clip_size, percentMin + residue), stock.High())] +=
                quotient + (residue < remainder ? 1u : 0u);
        return distribution;
    }

    inline bool Iw4DroppedClipMatchesIw3(const DroppedStock& stock, const int percentMin, const int percentMax)
    {
        return Iw4DroppedClipDistribution(stock, percentMin, percentMax) == Iw3DroppedClipDistribution(stock);
    }

    inline std::optional<std::pair<int, int>> FindIw4DroppedClipPercentages(const DroppedStock& stock)
    {
        if (Iw4DroppedClipMatchesIw3(stock, IW4_DROP_CLIP_PERCENT_MIN_DEFAULT, IW4_DROP_CLIP_PERCENT_MAX_DEFAULT))
            return std::make_pair(IW4_DROP_CLIP_PERCENT_MIN_DEFAULT, IW4_DROP_CLIP_PERCENT_MAX_DEFAULT);
        if (Iw4DroppedClipMatchesIw3(stock, 0, 100))
            return std::make_pair(0, 100);

        const auto target = Iw3DroppedClipDistribution(stock);
        if (!target.m_draws)
            return std::nullopt;

        struct Bucket
        {
            int m_clip;
            int m_first;
            int m_last;
            std::uint32_t m_count;
        };

        const auto lowest = -150 / std::max(stock.m_clip_size, 1) - 1;
        const auto highest = 100;
        const auto last = highest + RANDOM_VALUES - 1;
        std::vector<Bucket> buckets;
        for (const auto& [clip, count] : target.m_counts)
            buckets.emplace_back(Bucket{clip, std::numeric_limits<int>::max(), std::numeric_limits<int>::min(), count});
        for (auto percent = lowest; percent <= last; percent++)
        {
            const auto clip = CapDroppedClip(Iw4DroppedClip(stock.m_clip_size, percent), stock.High());
            for (auto& bucket : buckets)
            {
                if (bucket.m_clip == clip)
                {
                    bucket.m_first = std::min(bucket.m_first, percent);
                    bucket.m_last = std::max(bucket.m_last, percent);
                }
            }
        }

        const auto overlap = [](const int first, const int last, const int from, const int to)
        {
            return static_cast<std::uint32_t>(std::max(0, std::min(last, to) - std::max(first, from) + 1));
        };
        for (auto n = 2; n <= RANDOM_VALUES; n++)
        {
            const auto quotient = static_cast<std::uint32_t>(RANDOM_VALUES / n);
            const auto remainder = RANDOM_VALUES % n;
            for (auto percentMin = lowest; percentMin <= highest; percentMin++)
            {
                const auto percentMax = percentMin + n - 1;
                std::uint32_t total = 0;
                auto matches = true;
                for (const auto& bucket : buckets)
                {
                    const auto count = overlap(bucket.m_first, bucket.m_last, percentMin, percentMax) * quotient
                                       + overlap(bucket.m_first, bucket.m_last, percentMin, percentMin + remainder - 1);
                    if (count != bucket.m_count)
                    {
                        matches = false;
                        break;
                    }
                    total += count;
                }
                if (matches && total == static_cast<std::uint32_t>(RANDOM_VALUES))
                    return std::make_pair(percentMin, percentMax);
            }
        }
        return std::nullopt;
    }
} // namespace porting::iw3_iw4
