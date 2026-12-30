#pragma once

#include "Asset/IZoneAssetCreationState.h"

#include <string>
#include <unordered_map>

namespace IW5
{
    class WeaponArrayState final : public IZoneAssetCreationState
    {
    public:
        template<typename T> [[nodiscard]] T* Get(const std::string& key, T* array)
        {
            const auto [existing, inserted] = m_arrays.try_emplace(key, array);
            return static_cast<T*>(existing->second);
        }

    private:
        std::unordered_map<std::string, void*> m_arrays;
    };
} // namespace IW5
