#include "WaterTransfer.h"

#include "Image/D3DFormat.h"
#include "ImageTransfer.h"

#include <bit>
#include <cstring>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        template<typename Water_t> std::optional<std::string> CheckGrid(const Water_t& water)
        {
            if (water.M != water.N)
                return std::format(
                    "its water grid is {}x{}, but both engines transpose the grid by its row length alone, so only square grids simulate", water.M, water.N);
            if (water.M < WATER_GRID_MIN || water.M > WATER_GRID_MAX || !std::has_single_bit(static_cast<unsigned>(water.M)))
                return std::format("its water grid size {} is not a power of two from {} to {}, the sizes both engines' FFT and work buffers take",
                                   water.M,
                                   WATER_GRID_MIN,
                                   WATER_GRID_MAX);
            if (!water.wTerm)
                return "its water has no dispersion term";
            return std::nullopt;
        }

        template<typename Water_t> std::optional<std::string> CheckImage(const Water_t& water)
        {
            if (!water.image)
                return "its water has no image";

            const auto& image = *water.image;
            const auto* name = image.name ? image.name : "";
            if (!image.texture.loadDef)
                return std::format(R"(its water image "{}" has no load definition)", name);

            const auto& loadDef = *image.texture.loadDef;
            if (static_cast<int>(image.mapType) != MAP_TYPE_2D || static_cast<int>(image.category) != CATEGORY_WATER
                || image.width != static_cast<unsigned>(water.M) || image.height != static_cast<unsigned>(water.N) || image.depth != 1
                || loadDef.format != static_cast<int>(oat::D3DFMT_L8) || loadDef.levelCount != 0 || loadDef.flags != 0 || loadDef.resourceSize != 0)
            {
                return std::format(
                    R"(its water image "{}" is not the empty {}x{} L8 water image with a full mip chain that the engine fills from the simulation)",
                    name,
                    water.M,
                    water.N);
            }

            return std::nullopt;
        }

        template<typename Destination_t, typename Source_t> void CopyParameters(Destination_t& destination, const Source_t& source)
        {
            destination.writable.floatTime = 0.0f;
            destination.M = source.M;
            destination.N = source.N;
            destination.Lx = source.Lx;
            destination.Lz = source.Lz;
            destination.gravity = source.gravity;
            destination.windvel = source.windvel;
            destination.winddir[0] = source.winddir[0];
            destination.winddir[1] = source.winddir[1];
            destination.amplitude = source.amplitude;
        }

        template<typename Water_t> bool SameParameters(const Water_t& a, const Water_t& b)
        {
            return a.image == b.image && a.M == b.M && a.N == b.N && a.Lx == b.Lx && a.Lz == b.Lz && a.gravity == b.gravity && a.windvel == b.windvel
                   && a.winddir[0] == b.winddir[0] && a.winddir[1] == b.winddir[1] && a.amplitude == b.amplitude
                   && std::memcmp(a.wTerm, b.wTerm, static_cast<size_t>(a.M) * static_cast<size_t>(a.N) * sizeof(float)) == 0;
        }
    } // namespace

    std::optional<std::string> CheckWater(const IW3::water_t& water)
    {
        if (auto error = CheckGrid(water))
            return error;
        if (!water.H0)
            return "its water has no initial wave spectrum";
        return CheckImage(water);
    }

    std::optional<std::string> CheckWater(const IW4::water_t& water)
    {
        if (auto error = CheckGrid(water))
            return error;
        if (!water.H0Part0 || !water.H0Part1)
            return "its water has no initial wave spectrum";
        return CheckImage(water);
    }

    IW4::water_t* BuildWater(MemoryManager& memory, const IW3::water_t& source, IW4::GfxImage* image)
    {
        const auto count = static_cast<size_t>(source.M) * static_cast<size_t>(source.N);

        auto* water = memory.Alloc<IW4::water_t>();
        CopyParameters(*water, source);
        water->H0Part0 = memory.Alloc<float>(count);
        water->H0Part1 = memory.Alloc<float>(count);
        water->wTerm = memory.Alloc<float>(count);
        for (auto i = 0uz; i < count; i++)
        {
            water->H0Part0[i] = source.H0[i].real;
            water->H0Part1[i] = source.H0[i].imag;
        }
        std::memcpy(water->wTerm, source.wTerm, count * sizeof(float));
        water->image = image;
        return water;
    }

    IW3::water_t* BuildWater(MemoryManager& memory, const IW4::water_t& source, IW3::GfxImage* image)
    {
        const auto count = static_cast<size_t>(source.M) * static_cast<size_t>(source.N);

        auto* water = memory.Alloc<IW3::water_t>();
        CopyParameters(*water, source);
        water->H0 = memory.Alloc<IW3::complex_s>(count);
        water->wTerm = memory.Alloc<float>(count);
        for (auto i = 0uz; i < count; i++)
        {
            water->H0[i].real = source.H0Part0[i];
            water->H0[i].imag = source.H0Part1[i];
        }
        std::memcpy(water->wTerm, source.wTerm, count * sizeof(float));
        water->image = image;
        return water;
    }

    bool SameWater(const IW3::water_t& a, const IW3::water_t& b)
    {
        return SameParameters(a, b) && std::memcmp(a.H0, b.H0, static_cast<size_t>(a.M) * static_cast<size_t>(a.N) * sizeof(IW3::complex_s)) == 0;
    }

    bool SameWater(const IW4::water_t& a, const IW4::water_t& b)
    {
        const auto size = static_cast<size_t>(a.M) * static_cast<size_t>(a.N) * sizeof(float);
        return SameParameters(a, b) && std::memcmp(a.H0Part0, b.H0Part0, size) == 0 && std::memcmp(a.H0Part1, b.H0Part1, size) == 0;
    }
} // namespace porting::iw3_iw4
