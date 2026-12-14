#include "TriggerGeometry.h"

#include "ClipMapTransfer.h"

#include <cmath>
#include <format>
#include <limits>

namespace porting::iw3_iw4
{
    namespace
    {
        bool Opposite(const float* a, const float* b)
        {
            return a[0] == -b[0] && a[1] == -b[1] && a[2] == -b[2];
        }

        float LowSupport(const IW4::Bounds& box, const float* dir)
        {
            auto value = 0.0f;
            for (auto axis = 0; axis < 3; axis++)
                value += dir[axis] * box.midPoint.v[axis] - std::fabs(dir[axis]) * box.halfSize.v[axis];
            return value;
        }

        std::expected<IW4::TriggerSlab, std::string> MakeSlab(const float* dir, const float low, const float high)
        {
            const auto length = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
            if (!std::isfinite(length) || std::fabs(length - 1.0f) > 1e-4f)
                return std::unexpected(std::format("its plane normal {} {} {} is not a unit vector", dir[0], dir[1], dir[2]));
            if (!std::isfinite(low) || !std::isfinite(high) || !(low < high))
                return std::unexpected(std::format("its planes along {} {} {} leave no space between {} and {}", dir[0], dir[1], dir[2], low, high));

            IW4::TriggerSlab slab{};
            slab.dir[0] = dir[0];
            slab.dir[1] = dir[1];
            slab.dir[2] = dir[2];
            slab.midPoint = (low + high) * 0.5f;
            slab.halfSize = (high - low) * 0.5f;
            return slab;
        }
    } // namespace

    std::expected<std::vector<unsigned>, std::string> BrushModelBrushes(const IW3::clipMap_t& clipMap, const unsigned model)
    {
        if (model >= clipMap.numSubModels)
            return std::unexpected(std::format("it has no brush model {}", model));
        const auto node = clipMap.cmodels[model].leaf.leafBrushNode;
        if (node < 0 || static_cast<unsigned>(node) >= clipMap.leafbrushNodesCount)
            return std::unexpected(std::format("its brush model {} starts at leaf brush node {} of {}", model, node, clipMap.leafbrushNodesCount));
        const auto& leaf = clipMap.leafbrushNodes[node];
        if (leaf.leafBrushCount <= 0 || !leaf.data.leaf.brushes)
        {
            return std::unexpected(std::format("its brush model {} keeps its brushes in a tree of leaf brush nodes, where every stock trigger keeps one list, "
                                               "which the converter reads",
                                               model));
        }

        std::vector<unsigned> brushes;
        for (auto i = 0; i < leaf.leafBrushCount; i++)
        {
            const auto brush = leaf.data.leaf.brushes[i];
            if (brush >= clipMap.numBrushes)
                return std::unexpected(std::format("its brush model {} names brush {}, and it has {} brushes", model, brush, clipMap.numBrushes));
            brushes.emplace_back(brush);
        }
        return brushes;
    }

    std::expected<TriggerGeometry, std::string> BuildTriggerGeometry(const IW3::clipMap_t& clipMap, const std::vector<unsigned>& sourceModels)
    {
        TriggerGeometry geometry;
        for (const auto model : sourceModels)
        {
            const auto brushes = BrushModelBrushes(clipMap, model);
            if (!brushes)
                return std::unexpected(brushes.error());

            IW4::TriggerModel triggerModel{};
            triggerModel.contents = static_cast<int>(IW4_TRIGGER_HULL_CONTENTS);
            triggerModel.firstHull = static_cast<std::uint16_t>(geometry.m_hulls.size());
            triggerModel.hullCount = static_cast<std::uint16_t>(brushes->size());
            if (geometry.m_hulls.size() + brushes->size() > std::numeric_limits<std::uint16_t>::max())
                return std::unexpected("its triggers need more hulls than IW4's 16-bit hull indices reach");

            for (const auto b : *brushes)
            {
                const auto& brush = clipMap.brushes[b];
                if (static_cast<std::uint32_t>(brush.contents) != IW3_TRIGGER_BRUSH_CONTENTS)
                {
                    return std::unexpected(std::format("brush {} of its brush model {} has contents 0x{:x}, and every stock IW3 trigger brush has 0x{:x}, "
                                                       "whose IW4 trigger hulls have 0x{:x}",
                                                       b,
                                                       model,
                                                       static_cast<std::uint32_t>(brush.contents),
                                                       IW3_TRIGGER_BRUSH_CONTENTS,
                                                       IW4_TRIGGER_HULL_CONTENTS));
                }
                if (auto error = CheckBounds(brush.mins, brush.maxs))
                    return std::unexpected(std::format("brush {} of its brush model {}: {}", b, model, *error));

                IW4::TriggerHull hull{};
                hull.bounds = EnclosingBounds(brush.mins, brush.maxs);
                hull.contents = static_cast<int>(IW4_TRIGGER_HULL_CONTENTS);
                hull.firstSlab = static_cast<std::uint16_t>(geometry.m_slabs.size());

                std::vector<bool> used(brush.numsides, false);
                auto slabCount = 0u;
                for (auto s = 0u; s < brush.numsides; s++)
                {
                    if (used[s])
                        continue;
                    if (!brush.sides || !brush.sides[s].plane)
                        return std::unexpected(std::format("side {} of brush {} of its brush model {} has no plane", s, b, model));
                    const auto& plane = *brush.sides[s].plane;
                    used[s] = true;

                    auto low = LowSupport(hull.bounds, plane.normal);
                    for (auto t = s + 1u; t < brush.numsides; t++)
                    {
                        if (!used[t] && brush.sides[t].plane && Opposite(plane.normal, brush.sides[t].plane->normal))
                        {
                            used[t] = true;
                            low = -brush.sides[t].plane->dist;
                            break;
                        }
                    }

                    auto slab = MakeSlab(plane.normal, low, plane.dist);
                    if (!slab)
                        return std::unexpected(std::format("side {} of brush {} of its brush model {}: {}", s, b, model, slab.error()));
                    geometry.m_slabs.emplace_back(*slab);
                    slabCount++;
                }
                if (geometry.m_slabs.size() > std::numeric_limits<std::uint16_t>::max())
                    return std::unexpected("its triggers need more slabs than IW4's 16-bit slab indices reach");
                hull.slabCount = static_cast<std::uint16_t>(slabCount);
                geometry.m_hulls.emplace_back(hull);
            }
            geometry.m_models.emplace_back(triggerModel);
        }
        return geometry;
    }
} // namespace porting::iw3_iw4
