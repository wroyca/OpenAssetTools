#pragma once

#include "Asset/IZoneAssetCreationState.h"

#include <cstdint>

namespace IW3
{
    class LinkerRandomState final : public IZoneAssetCreationState
    {
    public:
        [[nodiscard]] int Next()
        {
            m_state = m_state * 214013u + 2531011u;
            return static_cast<int>((m_state >> 16u) & 0x7FFFu);
        }

        [[nodiscard]] float NextFloat()
        {
            return static_cast<float>(static_cast<double>(Next()) * 0.000030517578125);
        }

        void SkipWaterSetup(const int m, const int n)
        {
            for (auto texel = 0; texel < m * n; texel++)
            {
                float lengthSquared;
                do
                {
                    const auto x = static_cast<float>(static_cast<double>(NextFloat()) * 2.0 - 1.0);
                    const auto y = static_cast<float>(static_cast<double>(NextFloat()) * 2.0 - 1.0);
                    lengthSquared = static_cast<float>(static_cast<double>(y) * y + static_cast<double>(x) * x);
                } while (lengthSquared > 1.0f);
            }
        }

    private:
        uint32_t m_state = 1u;
    };
} // namespace IW3
