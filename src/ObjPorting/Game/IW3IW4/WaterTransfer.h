#pragma once

#include "Asset/IZoneAssetCreationState.h"
#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "ImageTransfer.h"
#include "Porting/ConversionContext.h"
#include "Utils/MemoryManager.h"

#include <expected>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    inline constexpr unsigned char WATER_MAP_SEMANTIC = 11;
    inline constexpr int WATER_GRID_MIN = 4;
    inline constexpr int WATER_GRID_MAX = 64;

    [[nodiscard]] std::optional<std::string> CheckWater(const IW3::water_t& water);
    [[nodiscard]] std::optional<std::string> CheckWater(const IW4::water_t& water);

    [[nodiscard]] IW4::water_t* BuildWater(MemoryManager& memory, const IW3::water_t& source, IW4::GfxImage* image);
    [[nodiscard]] IW3::water_t* BuildWater(MemoryManager& memory, const IW4::water_t& source, IW3::GfxImage* image);

    [[nodiscard]] bool SameWater(const IW3::water_t& a, const IW3::water_t& b);
    [[nodiscard]] bool SameWater(const IW4::water_t& a, const IW4::water_t& b);

    template<typename Water_t> class WaterShares final : public IZoneAssetCreationState
    {
    public:
        Water_t* Share(Water_t* water)
        {
            for (auto* existing : m_waters)
            {
                if (SameWater(*existing, *water))
                    return existing;
            }

            m_waters.emplace_back(water);
            return water;
        }

    private:
        std::vector<Water_t*> m_waters;
    };

    template<AssetDefinition SourceImage_t, AssetDefinition DestinationImage_t, typename SourceWater_t>
    auto PortWater(const SourceWater_t* source, ConversionContext& conversion, GenericAssetRegistration& registration)
        -> std::expected<std::remove_pointer_t<decltype(BuildWater(conversion.GetMemory(), *source, nullptr))>*, std::string>
    {
        using DestinationWater_t = std::remove_pointer_t<decltype(BuildWater(conversion.GetMemory(), *source, nullptr))>;

        if (!source)
            return std::unexpected("it has no water");
        if (auto error = CheckWater(*source))
            return std::unexpected(std::move(*error));

        auto image = conversion.PortIsolatedDependency<SourceImage_t, DestinationImage_t>(
            source->image, ImageIsolation<SourceImage_t, DestinationImage_t>(conversion), registration);
        if (!image)
            return std::unexpected(
                std::format(R"(its water image "{}" could not be ported: {})", source->image->name ? source->image->name : "", image.error()));

        auto* water = BuildWater(conversion.GetMemory(), *source, *image);
        return conversion.GetCreationContext().template GetZoneAssetCreationState<WaterShares<DestinationWater_t>>().Share(water);
    }
} // namespace porting::iw3_iw4
