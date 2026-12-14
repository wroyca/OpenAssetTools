#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace trigger_query
{
    inline float Dot(const float* a, const float* b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    inline bool IW3BrushContainsPoint(const IW3::cbrush_t& brush, const float* point)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            if (!(brush.mins[axis] <= point[axis]) || !(point[axis] <= brush.maxs[axis]))
                return false;
        }
        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto* plane = brush.sides[i].plane;
            if (Dot(plane->normal, point) > plane->dist)
                return false;
        }
        return true;
    }

    inline float IW3BrushBoundaryDistance(const IW3::cbrush_t& brush, const float* point)
    {
        auto distance = std::numeric_limits<float>::infinity();
        for (auto axis = 0; axis < 3; axis++)
        {
            distance = std::min(distance, std::fabs(point[axis] - brush.mins[axis]));
            distance = std::min(distance, std::fabs(point[axis] - brush.maxs[axis]));
        }
        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto* plane = brush.sides[i].plane;
            distance = std::min(distance, std::fabs(Dot(plane->normal, point) - plane->dist));
        }
        return distance;
    }

    inline bool IW3BoxOverlapsBrushFaces(const IW3::cbrush_t& brush, const float* center, const float* half)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            if (center[axis] + half[axis] < brush.mins[axis] || center[axis] - half[axis] > brush.maxs[axis])
                return false;
        }
        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto* plane = brush.sides[i].plane;
            const auto support = std::fabs(plane->normal[0]) * half[0] + std::fabs(plane->normal[1]) * half[1] + std::fabs(plane->normal[2]) * half[2];
            if (Dot(plane->normal, center) - support > plane->dist)
                return false;
        }
        return true;
    }

    inline bool IW4HullContainsPoint(const IW4::MapTriggers& triggers, const IW4::TriggerHull& hull, const float* point)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            if (!(std::fabs(point[axis] - hull.bounds.midPoint.v[axis]) < hull.bounds.halfSize.v[axis]))
                return false;
        }
        for (auto i = 0u; i < hull.slabCount; i++)
        {
            const auto& slab = triggers.slabs[hull.firstSlab + i];
            if (!(std::fabs(Dot(slab.dir, point) - slab.midPoint) < slab.halfSize))
                return false;
        }
        return true;
    }

    inline bool IW4TriggerContainsPoint(const IW4::MapTriggers& triggers, const unsigned model, const float* point)
    {
        const auto& triggerModel = triggers.models[model];
        for (auto i = 0u; i < triggerModel.hullCount; i++)
        {
            if (IW4HullContainsPoint(triggers, triggers.hulls[triggerModel.firstHull + i], point))
                return true;
        }
        return false;
    }

    inline bool
        IW4HullTouchesCapsule(const IW4::MapTriggers& triggers, const IW4::TriggerHull& hull, const float* center, const float radius, const float halfHeight)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            const auto reach = hull.bounds.halfSize.v[axis] + radius + (axis == 2 ? halfHeight : 0.0f);
            if (!(std::fabs(center[axis] - hull.bounds.midPoint.v[axis]) < reach))
                return false;
        }
        for (auto i = 0u; i < hull.slabCount; i++)
        {
            const auto& slab = triggers.slabs[hull.firstSlab + i];
            const auto reach = slab.halfSize + radius + std::fabs(slab.dir[2]) * halfHeight;
            if (!(std::fabs(Dot(slab.dir, center) - slab.midPoint) < reach))
                return false;
        }
        return true;
    }

    inline bool
        IW4TriggerTouchesCapsule(const IW4::MapTriggers& triggers, const unsigned model, const float* center, const float radius, const float halfHeight)
    {
        const auto& triggerModel = triggers.models[model];
        for (auto i = 0u; i < triggerModel.hullCount; i++)
        {
            if (IW4HullTouchesCapsule(triggers, triggers.hulls[triggerModel.firstHull + i], center, radius, halfHeight))
                return true;
        }
        return false;
    }

    struct Comparison
    {
        unsigned m_points = 0u;
        unsigned m_inside = 0u;
        unsigned m_boundary_mismatches = 0u;
        unsigned m_point_mismatches = 0u;
        unsigned m_capsules = 0u;
        unsigned m_capsule_contacts = 0u;
        unsigned m_capsule_misses = 0u;
        unsigned m_capsule_excess = 0u;
        std::string m_first_failure;
    };

    inline void Compare(const std::vector<const IW3::cbrush_t*>& brushes,
                        const IW4::MapTriggers& triggers,
                        const unsigned model,
                        const unsigned samples,
                        const unsigned seed,
                        Comparison& comparison)
    {
        constexpr auto BOUNDARY = 1.0f / 64.0f;
        constexpr auto ROUNDING = 1.0f / 256.0f;
        constexpr auto RADIUS = 15.0f;
        constexpr auto HALF_HEIGHT = 20.0f;

        float low[3], high[3];
        for (auto axis = 0; axis < 3; axis++)
        {
            low[axis] = std::numeric_limits<float>::infinity();
            high[axis] = -std::numeric_limits<float>::infinity();
            for (const auto* brush : brushes)
            {
                low[axis] = std::min(low[axis], brush->mins[axis]);
                high[axis] = std::max(high[axis], brush->maxs[axis]);
            }
        }

        std::mt19937 random(seed);
        for (auto sample = 0u; sample < samples; sample++)
        {
            float point[3];
            for (auto axis = 0; axis < 3; axis++)
            {
                const auto margin = (axis == 2 ? RADIUS + HALF_HEIGHT : RADIUS) + 8.0f;
                std::uniform_real_distribution<float> distribution(low[axis] - margin, high[axis] + margin);
                point[axis] = distribution(random);
            }

            auto iw3Inside = false;
            auto boundary = std::numeric_limits<float>::infinity();
            for (const auto* brush : brushes)
            {
                iw3Inside = iw3Inside || IW3BrushContainsPoint(*brush, point);
                boundary = std::min(boundary, IW3BrushBoundaryDistance(*brush, point));
            }
            const auto iw4Inside = IW4TriggerContainsPoint(triggers, model, point);
            comparison.m_points++;
            comparison.m_inside += iw3Inside ? 1u : 0u;
            if (iw3Inside != iw4Inside)
            {
                if (boundary <= BOUNDARY)
                    comparison.m_boundary_mismatches++;
                else
                {
                    comparison.m_point_mismatches++;
                    if (comparison.m_first_failure.empty())
                        comparison.m_first_failure = std::format("point {} {} {}: IW3 {} IW4 {}", point[0], point[1], point[2], iw3Inside, iw4Inside);
                }
            }

            auto core = false;
            for (auto step = 0; step <= 16 && !core; step++)
            {
                const float onSegment[3]{point[0], point[1], point[2] - HALF_HEIGHT + 2.0f * HALF_HEIGHT * static_cast<float>(step) / 16.0f};
                for (const auto* brush : brushes)
                    core = core || IW3BrushContainsPoint(*brush, onSegment);
            }
            const float enclosing[3]{RADIUS + ROUNDING, RADIUS + ROUNDING, RADIUS + HALF_HEIGHT + ROUNDING};
            auto boxOverlap = false;
            for (const auto* brush : brushes)
                boxOverlap = boxOverlap || IW3BoxOverlapsBrushFaces(*brush, point, enclosing);
            const auto contact = IW4TriggerTouchesCapsule(triggers, model, point, RADIUS, HALF_HEIGHT);
            comparison.m_capsules++;
            comparison.m_capsule_contacts += contact ? 1u : 0u;
            if (core && !contact)
            {
                comparison.m_capsule_misses++;
                if (comparison.m_first_failure.empty())
                    comparison.m_first_failure =
                        std::format("capsule at {} {} {}: its core is inside the IW3 brush and IW4 reports no contact", point[0], point[1], point[2]);
            }
            if (contact && !boxOverlap)
            {
                comparison.m_capsule_excess++;
                if (comparison.m_first_failure.empty())
                    comparison.m_first_failure =
                        std::format("capsule at {} {} {}: IW4 reports contact outside the enclosing box's reach", point[0], point[1], point[2]);
            }
        }
    }
} // namespace trigger_query
