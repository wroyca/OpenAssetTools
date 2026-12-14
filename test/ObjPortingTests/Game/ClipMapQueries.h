#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace clipmap_query
{
    constexpr float SURFACE_CLIP_EPSILON = 0.125f;

    enum class HitKind : std::uint8_t
    {
        NONE,
        BRUSH,
        TERRAIN,
        STATIC_MODEL
    };

    inline float Ulp(const float value)
    {
        const auto magnitude = std::fabs(value);
        return std::nextafter(magnitude, std::numeric_limits<float>::infinity()) - magnitude;
    }

    inline float FractionTolerance(const float magnitude, const float* start, const float* end, const float* normal)
    {
        const auto across = std::fabs(normal[0] * (end[0] - start[0]) + normal[1] * (end[1] - start[1]) + normal[2] * (end[2] - start[2]));
        if (across == 0.0f)
            return 0.0f;

        const auto distanceError = 5.0f * Ulp(magnitude);
        return 3.0f * distanceError / across + 3.0f * Ulp(1.0f);
    }

    struct TraceResult
    {
        float m_fraction = 1.0f;
        float m_normal[3]{};
        int m_contents = 0;
        int m_surface_flags = 0;
        bool m_start_solid = false;
        bool m_all_solid = false;
        HitKind m_kind = HitKind::NONE;
        unsigned m_index = std::numeric_limits<unsigned>::max();
        double m_local_across = 0.0;
        float m_local_magnitude = 0.0f;
    };

    inline float StaticModelFractionTolerance(const TraceResult& expected)
    {
        if (expected.m_local_across == 0.0)
            return 0.0f;

        return static_cast<float>(2.0 * Ulp(expected.m_local_magnitude) / expected.m_local_across) + 3.0f * Ulp(1.0f);
    }

    inline bool SameTrace(const TraceResult& expected, const TraceResult& actual, const float tolerance)
    {
        return std::fabs(expected.m_fraction - actual.m_fraction) <= tolerance && expected.m_contents == actual.m_contents
               && expected.m_surface_flags == actual.m_surface_flags && expected.m_start_solid == actual.m_start_solid
               && expected.m_all_solid == actual.m_all_solid && expected.m_kind == actual.m_kind && expected.m_index == actual.m_index
               && expected.m_normal[0] == actual.m_normal[0] && expected.m_normal[1] == actual.m_normal[1] && expected.m_normal[2] == actual.m_normal[2];
    }

    struct Work
    {
        float m_start[3];
        float m_end[3];
        float m_mid[3];
        float m_half_delta[3];
        float m_half_delta_abs[3];
        float m_inv_delta_abs[3];
        float m_delta[3];
        float m_half[3];
        float m_radius;
        float m_offset_z;
        float m_size[3];
        float m_sweep_mins[3];
        float m_sweep_maxs[3];
        int m_contents;
    };

    inline Work MakeWork(const float* start, const float* end, const float* half, const int contents)
    {
        Work work{};
        for (auto axis = 0; axis < 3; axis++)
        {
            work.m_start[axis] = start[axis];
            work.m_end[axis] = end[axis];
            work.m_half[axis] = half[axis];
            const float delta = end[axis] - start[axis];
            work.m_delta[axis] = delta;
            if (delta == 0.0f)
            {
                work.m_mid[axis] = start[axis];
                work.m_half_delta[axis] = 0.0f;
                work.m_half_delta_abs[axis] = 0.0f;
                work.m_inv_delta_abs[axis] = 0.0f;
                continue;
            }

            const float halfDelta = delta * 0.5f;
            work.m_half_delta[axis] = halfDelta;
            work.m_mid[axis] = halfDelta + start[axis];
            work.m_half_delta_abs[axis] = std::fabs(halfDelta);
            const float deltaAbs = std::fabs(delta);
            float inverse = 1.0f / deltaAbs;
            if (static_cast<double>(deltaAbs) * static_cast<double>(inverse) > 1.0)
                inverse = std::bit_cast<float>(std::bit_cast<std::uint32_t>(inverse) - 1u);
            work.m_inv_delta_abs[axis] = inverse;
        }

        work.m_radius = std::min(half[0], half[1]);
        work.m_offset_z = half[2] - work.m_radius;
        work.m_size[0] = work.m_radius;
        work.m_size[1] = work.m_radius;
        work.m_size[2] = work.m_offset_z + work.m_radius;
        for (auto axis = 0; axis < 3; axis++)
        {
            work.m_sweep_mins[axis] = std::min(start[axis], end[axis]) - half[axis] - 1.0f;
            work.m_sweep_maxs[axis] = std::max(start[axis], end[axis]) + half[axis] + 1.0f;
        }
        work.m_contents = contents;
        return work;
    }

    struct Face
    {
        float m_normal[3];
        float m_dist;
        int m_material;
    };

    struct BrushTraceState
    {
        float m_enter;
        float m_leave;
        bool m_all_solid;
        bool m_clipped;
        float m_clip_normal[3];
        int m_clip_material;
    };

    inline float SideDistance(const Work& work, const Face& face)
    {
        return std::fabs(face.m_normal[2] * work.m_offset_z) + (work.m_radius + face.m_dist);
    }

    inline bool ClipAgainstPlane(const Work& work, const Face& face, BrushTraceState& state)
    {
        const float dist = SideDistance(work, face);
        const float d1 = face.m_normal[0] * work.m_start[0] + face.m_normal[1] * work.m_start[1] + face.m_normal[2] * work.m_start[2] - dist;
        const float d2 = face.m_normal[0] * work.m_end[0] + face.m_normal[1] * work.m_end[1] + face.m_normal[2] * work.m_end[2] - dist;
        if (d1 > 0.0f)
        {
            if (d2 >= std::min(d1, SURFACE_CLIP_EPSILON))
                return false;
            if (d2 > 0.0f)
                state.m_all_solid = false;
            const float across = d1 - d2;
            const float enter = d1 - SURFACE_CLIP_EPSILON;
            if (enter > across * state.m_enter)
            {
                state.m_enter = enter / across;
                if (state.m_enter >= state.m_leave)
                    return false;
                state.m_clipped = true;
                std::copy_n(face.m_normal, 3, state.m_clip_normal);
                state.m_clip_material = face.m_material;
            }
            else if (!state.m_clipped)
            {
                state.m_clipped = true;
                std::copy_n(face.m_normal, 3, state.m_clip_normal);
                state.m_clip_material = face.m_material;
            }
        }
        else if (d2 > 0.0f)
        {
            const float across = d1 - d2;
            if (d1 > across * state.m_leave)
            {
                state.m_leave = d1 / across;
                if (state.m_enter >= state.m_leave)
                    return false;
            }
            state.m_all_solid = false;
        }

        return true;
    }

    inline void FinishBrush(const BrushTraceState& state, const int contents, const int surfaceFlags, const unsigned index, TraceResult& trace)
    {
        if (!state.m_clipped)
        {
            trace.m_start_solid = true;
            trace.m_contents = contents;
            trace.m_kind = HitKind::BRUSH;
            trace.m_index = index;
            if (state.m_all_solid)
            {
                trace.m_all_solid = true;
                trace.m_fraction = 0.0f;
            }
            return;
        }

        if (state.m_enter < trace.m_fraction)
        {
            trace.m_fraction = state.m_enter;
            std::copy_n(state.m_clip_normal, 3, trace.m_normal);
            trace.m_contents = contents;
            trace.m_surface_flags = surfaceFlags;
            trace.m_kind = HitKind::BRUSH;
            trace.m_index = index;
        }
    }

    struct IW3World
    {
        const IW3::clipMap_t& m_cm;
    };

    struct IW4World
    {
        const IW4::clipMap_t& m_cm;
    };

    inline const IW3::clipMap_t& Map(const IW3World& world)
    {
        return world.m_cm;
    }

    inline const IW4::clipMap_t& Map(const IW4World& world)
    {
        return world.m_cm;
    }

    inline void TraceBrush(const IW3World& world, const Work& work, const unsigned index, TraceResult& trace)
    {
        const auto& cm = world.m_cm;
        const auto& brush = cm.brushes[index];
        if (!(work.m_contents & brush.contents))
            return;

        BrushTraceState state{0.0f, trace.m_fraction, true, false, {}, 0};
        for (auto side = 0; side < 2; side++)
        {
            const float* bound = side == 0 ? brush.mins : brush.maxs;
            const float scale = side == 0 ? -1.0f : 1.0f;
            for (auto axis = 0; axis < 3; axis++)
            {
                const float d1 = (work.m_start[axis] - bound[axis]) * scale - work.m_size[axis];
                const float d2 = (work.m_end[axis] - bound[axis]) * scale - work.m_size[axis];
                Face face{};
                face.m_normal[axis] = scale;
                face.m_material = brush.axialMaterialNum[side][axis];
                if (d1 > 0.0f)
                {
                    if (d2 >= std::min(d1, SURFACE_CLIP_EPSILON))
                        return;
                    if (d2 > 0.0f)
                        state.m_all_solid = false;
                    const float across = d1 - d2;
                    const float enter = d1 - SURFACE_CLIP_EPSILON;
                    if (enter > across * state.m_enter)
                    {
                        state.m_enter = enter / across;
                        if (state.m_enter >= state.m_leave)
                            return;
                        state.m_clipped = true;
                        std::copy_n(face.m_normal, 3, state.m_clip_normal);
                        state.m_clip_material = face.m_material;
                    }
                    else if (!state.m_clipped)
                    {
                        state.m_clipped = true;
                        std::copy_n(face.m_normal, 3, state.m_clip_normal);
                        state.m_clip_material = face.m_material;
                    }
                }
                else if (d2 > 0.0f)
                {
                    const float across = d1 - d2;
                    if (d1 > across * state.m_leave)
                    {
                        state.m_leave = d1 / across;
                        if (state.m_enter >= state.m_leave)
                            return;
                    }
                    state.m_all_solid = false;
                }
            }
        }

        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto& side = brush.sides[i];
            Face face{
                {side.plane->normal[0], side.plane->normal[1], side.plane->normal[2]},
                side.plane->dist, static_cast<int>(side.materialNum)
            };
            if (!ClipAgainstPlane(work, face, state))
                return;
        }

        FinishBrush(state, brush.contents, state.m_clipped ? cm.materials[state.m_clip_material].surfaceFlags : 0, index, trace);
    }

    inline void TraceBrush(const IW4World& world, const Work& work, const unsigned index, TraceResult& trace)
    {
        const auto& cm = world.m_cm;
        const auto contents = cm.brushContents[index];
        if (!(work.m_contents & contents))
            return;

        const auto& brush = cm.brushes[index];
        const auto& bounds = cm.brushBounds[index];
        BrushTraceState state{0.0f, trace.m_fraction, true, false, {}, 0};
        for (auto axis = 0; axis < 3; axis++)
        {
            const float sign = work.m_delta[axis] >= 0.0f ? 1.0f : -1.0f;
            const float startSide = (work.m_mid[axis] - bounds.midPoint.v[axis]) * sign;
            const float extent = work.m_half_delta_abs[axis] - work.m_size[axis] - bounds.halfSize.v[axis];
            const float beyondEnd = extent + startSide;
            if (beyondEnd > 0.0f)
            {
                const float leave = (work.m_half_delta_abs[axis] + work.m_half_delta_abs[axis] - beyondEnd) * work.m_inv_delta_abs[axis];
                if (state.m_enter >= leave)
                    return;
                state.m_all_solid = false;
                state.m_leave = std::min(state.m_leave, leave);
            }
            const float beforeStart = extent - startSide;
            if (beforeStart > 0.0f)
            {
                const float enterDistance = beforeStart + -SURFACE_CLIP_EPSILON;
                if (enterDistance >= (work.m_half_delta_abs[axis] + work.m_half_delta_abs[axis]) * state.m_leave)
                    return;
                const float enter = enterDistance * work.m_inv_delta_abs[axis];
                if (enter > state.m_enter || !state.m_clipped)
                {
                    if (enter > state.m_enter)
                        state.m_enter = enter;
                    state.m_clipped = true;
                    state.m_clip_normal[0] = state.m_clip_normal[1] = state.m_clip_normal[2] = 0.0f;
                    state.m_clip_normal[axis] = -sign;
                    state.m_clip_material = brush.axialMaterialNum[sign < 0.0f ? 1 : 0][axis];
                }
            }
        }

        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto& side = brush.sides[i];
            Face face{
                {side.plane->normal[0], side.plane->normal[1], side.plane->normal[2]},
                side.plane->dist, static_cast<int>(side.materialNum)
            };
            if (!ClipAgainstPlane(work, face, state))
                return;
        }

        FinishBrush(state, contents, state.m_clipped ? cm.materials[state.m_clip_material].surfaceFlags : 0, index, trace);
    }

    inline bool BrushContainsPoint(const IW3World& world, const unsigned index, const float* point)
    {
        const auto& brush = world.m_cm.brushes[index];
        for (auto axis = 0; axis < 3; axis++)
        {
            if (!(brush.mins[axis] <= point[axis]) || !(point[axis] <= brush.maxs[axis]))
                return false;
        }
        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto* plane = brush.sides[i].plane;
            const float dot = plane->normal[1] * point[1] + point[0] * plane->normal[0] + plane->normal[2] * point[2];
            if (dot > plane->dist)
                return false;
        }

        return true;
    }

    inline bool BrushContainsPoint(const IW4World& world, const unsigned index, const float* point)
    {
        const auto& cm = world.m_cm;
        const auto& bounds = cm.brushBounds[index];
        for (auto axis = 0; axis < 3; axis++)
        {
            if (std::fabs(point[axis] - bounds.midPoint.v[axis]) > bounds.halfSize.v[axis])
                return false;
        }
        const auto& brush = cm.brushes[index];
        for (auto i = 0u; i < brush.numsides; i++)
        {
            const auto* plane = brush.sides[i].plane;
            const float dot = point[1] * plane->normal[1] + point[0] * plane->normal[0] + point[2] * plane->normal[2];
            if (dot > plane->dist)
                return false;
        }

        return true;
    }

    inline int BrushContents(const IW3World& world, const unsigned index)
    {
        return world.m_cm.brushes[index].contents;
    }

    inline int BrushContents(const IW4World& world, const unsigned index)
    {
        return world.m_cm.brushContents[index];
    }

    inline bool BrushTouchesSweep(const IW3World& world, const unsigned index, const Work& work)
    {
        const auto& brush = world.m_cm.brushes[index];
        for (auto axis = 0; axis < 3; axis++)
        {
            if (brush.maxs[axis] < work.m_sweep_mins[axis] || brush.mins[axis] > work.m_sweep_maxs[axis])
                return false;
        }

        return true;
    }

    inline bool BrushTouchesSweep(const IW4World& world, const unsigned index, const Work& work)
    {
        const auto& bounds = world.m_cm.brushBounds[index];
        for (auto axis = 0; axis < 3; axis++)
        {
            const float mid = (work.m_sweep_mins[axis] + work.m_sweep_maxs[axis]) * 0.5f;
            const float half = (work.m_sweep_maxs[axis] - work.m_sweep_mins[axis]) * 0.5f;
            if (std::fabs(bounds.midPoint.v[axis] - mid) > bounds.halfSize.v[axis] + half)
                return false;
        }

        return true;
    }

    template<typename World_t> int LeafBrushNodePointContents(const World_t& world, unsigned nodeIndex, const float* point)
    {
        const auto& cm = Map(world);
        auto contents = 0;
        while (true)
        {
            const auto& node = cm.leafbrushNodes[nodeIndex];
            if (node.leafBrushCount > 0)
            {
                for (auto i = 0; i < node.leafBrushCount; i++)
                {
                    const auto brush = node.data.leaf.brushes[i];
                    if (BrushContainsPoint(world, brush, point))
                        contents |= BrushContents(world, brush);
                }
                return contents;
            }
            if (node.leafBrushCount < 0)
                contents |= LeafBrushNodePointContents(world, nodeIndex + 1u, point);
            const auto axis = static_cast<unsigned char>(node.axis);
            nodeIndex += node.data.children.dist >= point[axis] ? node.data.children.childOffset[1] : node.data.children.childOffset[0];
        }
    }

    template<typename World_t> void CollectLeafBrushes(const World_t& world, const unsigned nodeIndex, std::vector<unsigned>& brushes)
    {
        const auto& node = Map(world).leafbrushNodes[nodeIndex];
        if (node.leafBrushCount > 0)
        {
            for (auto i = 0; i < node.leafBrushCount; i++)
                brushes.emplace_back(node.data.leaf.brushes[i]);
            return;
        }
        if (node.leafBrushCount < 0)
            CollectLeafBrushes(world, nodeIndex + 1u, brushes);
        CollectLeafBrushes(world, nodeIndex + node.data.children.childOffset[0], brushes);
        CollectLeafBrushes(world, nodeIndex + node.data.children.childOffset[1], brushes);
    }

    template<typename World_t> int PointLeaf(const World_t& world, const float* point)
    {
        const auto& cm = Map(world);
        auto node = 0;
        while (node >= 0)
        {
            const auto& current = cm.nodes[node];
            const auto* plane = current.plane;
            const float distance = static_cast<unsigned char>(plane->type) < 3
                                       ? point[static_cast<unsigned char>(plane->type)] - plane->dist
                                       : plane->normal[0] * point[0] + plane->normal[1] * point[1] + plane->normal[2] * point[2] - plane->dist;
            node = current.children[distance >= 0.0f ? 0 : 1];
        }

        return ~node;
    }

    template<typename World_t> int PointContents(const World_t& world, const float* point)
    {
        const auto& cm = Map(world);
        const auto& leaf = cm.leafs[PointLeaf(world, point)];
        if (!leaf.brushContents)
            return 0;

        return LeafBrushNodePointContents(world, static_cast<unsigned>(leaf.leafBrushNode), point);
    }

    template<typename World_t> int ModelPointContents(const World_t& world, const unsigned model, const float* point)
    {
        const auto& leaf = Map(world).cmodels[model].leaf;
        if (!leaf.brushContents)
            return 0;

        return LeafBrushNodePointContents(world, static_cast<unsigned>(leaf.leafBrushNode), point);
    }

    struct Triangle
    {
        const float* m_vertices[3];
    };

    inline void TraceTriangle(const Work& work, const Triangle& triangle, const int contents, const int surfaceFlags, const unsigned index, TraceResult& trace)
    {
        const auto* a = triangle.m_vertices[0];
        const auto* b = triangle.m_vertices[1];
        const auto* c = triangle.m_vertices[2];
        const double ab[3]{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const double ac[3]{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        double normal[3]{ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]};
        const double length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
        if (length == 0.0)
            return;
        for (auto& component : normal)
            component /= length;

        const double support = std::fabs(normal[0]) * work.m_half[0] + std::fabs(normal[1]) * work.m_half[1] + std::fabs(normal[2]) * work.m_half[2];
        const double dist = normal[0] * a[0] + normal[1] * a[1] + normal[2] * a[2] + support;
        const double d1 = normal[0] * work.m_start[0] + normal[1] * work.m_start[1] + normal[2] * work.m_start[2] - dist;
        const double d2 = normal[0] * work.m_end[0] + normal[1] * work.m_end[1] + normal[2] * work.m_end[2] - dist;
        if (d1 < 0.0 || d2 >= 0.0)
            return;

        const double t = d1 / (d1 - d2);
        const double point[3]{work.m_start[0] + (work.m_end[0] - work.m_start[0]) * t - normal[0] * support,
                              work.m_start[1] + (work.m_end[1] - work.m_start[1]) * t - normal[1] * support,
                              work.m_start[2] + (work.m_end[2] - work.m_start[2]) * t - normal[2] * support};
        const auto edgeSide = [&normal, &point](const float* from, const float* to)
        {
            const double edge[3]{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
            const double toPoint[3]{point[0] - from[0], point[1] - from[1], point[2] - from[2]};
            const double cross[3]{
                edge[1] * toPoint[2] - edge[2] * toPoint[1], edge[2] * toPoint[0] - edge[0] * toPoint[2], edge[0] * toPoint[1] - edge[1] * toPoint[0]};
            return cross[0] * normal[0] + cross[1] * normal[1] + cross[2] * normal[2];
        };
        if (edgeSide(a, b) < 0.0 || edgeSide(b, c) < 0.0 || edgeSide(c, a) < 0.0)
            return;

        const auto fraction = static_cast<float>(std::max(0.0, (d1 - SURFACE_CLIP_EPSILON) / (d1 - d2)));
        if (fraction < trace.m_fraction)
        {
            trace.m_fraction = fraction;
            for (auto axis = 0; axis < 3; axis++)
                trace.m_normal[axis] = static_cast<float>(normal[axis]);
            trace.m_contents = contents;
            trace.m_surface_flags = surfaceFlags;
            trace.m_kind = HitKind::TERRAIN;
            trace.m_index = index;
        }
    }

    inline bool AabbTouchesSweep(const float* mid, const float* half, const Work& work)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            if (mid[axis] + half[axis] < work.m_sweep_mins[axis] || mid[axis] - half[axis] > work.m_sweep_maxs[axis])
                return false;
        }

        return true;
    }

    inline void TracePartition(const IW3World& world, const Work& work, const unsigned partitionIndex, const int material, TraceResult& trace)
    {
        const auto& cm = world.m_cm;
        const auto& partition = cm.partitions[partitionIndex];
        for (auto i = 0; i < partition.triCount; i++)
        {
            const auto tri = static_cast<unsigned>(partition.firstTri + i);
            const auto* indices = cm.triIndices + tri * 3u;
            const Triangle triangle{
                {cm.verts[indices[0]].v, cm.verts[indices[1]].v, cm.verts[indices[2]].v}
            };
            TraceTriangle(work, triangle, cm.materials[material].contentFlags, cm.materials[material].surfaceFlags, tri, trace);
        }
    }

    inline void TracePartition(const IW4World& world, const Work& work, const unsigned partitionIndex, const int material, TraceResult& trace)
    {
        const auto& cm = world.m_cm;
        const auto& partition = cm.partitions[partitionIndex];
        const auto* segment = cm.verts + static_cast<std::size_t>(static_cast<unsigned char>(partition.firstVertSegment)) * 1024u;
        for (auto i = 0; i < static_cast<unsigned char>(partition.triCount); i++)
        {
            const auto tri = static_cast<unsigned>(partition.firstTri + i);
            const auto* indices = cm.triIndices + tri * 3u;
            const Triangle triangle{
                {segment[indices[0]].v, segment[indices[1]].v, segment[indices[2]].v}
            };
            TraceTriangle(work, triangle, cm.materials[material].contents, cm.materials[material].surfaceFlags, tri, trace);
        }
    }

    inline void TraceAabbTree(const IW3World& world, const Work& work, const unsigned treeIndex, TraceResult& trace)
    {
        const auto& tree = world.m_cm.aabbTrees[treeIndex];
        if (!AabbTouchesSweep(tree.origin, tree.halfSize, work))
            return;
        if (tree.childCount)
        {
            for (auto i = 0u; i < tree.childCount; i++)
                TraceAabbTree(world, work, static_cast<unsigned>(tree.u.firstChildIndex) + i, trace);
            return;
        }

        TracePartition(world, work, static_cast<unsigned>(tree.u.partitionIndex), tree.materialIndex, trace);
    }

    inline void TraceAabbTree(const IW4World& world, const Work& work, const unsigned treeIndex, TraceResult& trace)
    {
        const auto& cm = world.m_cm;
        std::vector<std::pair<unsigned, unsigned>> stack{
            {treeIndex, treeIndex + 1u}
        };
        while (!stack.empty())
        {
            auto [first, end] = stack.back();
            stack.pop_back();
            for (auto i = first; i < end; i++)
            {
                const auto& tree = cm.aabbTrees[i];
                if (!AabbTouchesSweep(tree.midPoint, tree.halfSize, work))
                    continue;
                if (tree.childCount)
                {
                    stack.emplace_back(static_cast<unsigned>(tree.u.firstChildIndex), static_cast<unsigned>(tree.u.firstChildIndex) + tree.childCount);
                    continue;
                }
                TracePartition(world, work, static_cast<unsigned>(tree.u.partitionIndex), tree.materialIndex, trace);
            }
        }
    }

    template<typename World_t, typename Leaf_t> void TraceLeaf(const World_t& world, const Work& work, const Leaf_t& leaf, TraceResult& trace)
    {
        if (leaf.brushContents & work.m_contents)
        {
            std::vector<unsigned> brushes;
            CollectLeafBrushes(world, static_cast<unsigned>(leaf.leafBrushNode), brushes);
            for (const auto brush : brushes)
            {
                if (BrushTouchesSweep(world, brush, work))
                    TraceBrush(world, work, brush, trace);
            }
        }

        if (leaf.terrainContents & work.m_contents)
        {
            for (auto i = 0u; i < leaf.collAabbCount; i++)
                TraceAabbTree(world, work, leaf.firstCollAabbIndex + i, trace);
        }
    }

    template<typename World_t> void TraceTree(const World_t& world, const Work& work, const int nodeIndex, TraceResult& trace)
    {
        const auto& cm = Map(world);
        if (nodeIndex < 0)
        {
            TraceLeaf(world, work, cm.leafs[~nodeIndex], trace);
            return;
        }

        const auto& node = cm.nodes[nodeIndex];
        const auto* plane = node.plane;
        const float offset = std::sqrt(work.m_half[0] * work.m_half[0] + work.m_half[1] * work.m_half[1] + work.m_half[2] * work.m_half[2]) + 1.0f;
        float d1, d2;
        if (static_cast<unsigned char>(plane->type) < 3)
        {
            d1 = work.m_start[static_cast<unsigned char>(plane->type)] - plane->dist;
            d2 = work.m_end[static_cast<unsigned char>(plane->type)] - plane->dist;
        }
        else
        {
            d1 = plane->normal[0] * work.m_start[0] + plane->normal[1] * work.m_start[1] + plane->normal[2] * work.m_start[2] - plane->dist;
            d2 = plane->normal[0] * work.m_end[0] + plane->normal[1] * work.m_end[1] + plane->normal[2] * work.m_end[2] - plane->dist;
        }

        if (d1 >= offset && d2 >= offset)
        {
            TraceTree(world, work, node.children[0], trace);
            return;
        }
        if (d1 < -offset && d2 < -offset)
        {
            TraceTree(world, work, node.children[1], trace);
            return;
        }
        TraceTree(world, work, node.children[0], trace);
        TraceTree(world, work, node.children[1], trace);
    }

    template<typename World_t> TraceResult Trace(const World_t& world, const float* start, const float* end, const float* half, const int contents)
    {
        const auto work = MakeWork(start, end, half, contents);
        TraceResult trace;
        TraceTree(world, work, 0, trace);
        return trace;
    }

    template<typename World_t>
    TraceResult TraceModel(const World_t& world, const unsigned model, const float* start, const float* end, const float* half, const int contents)
    {
        const auto work = MakeWork(start, end, half, contents);
        TraceResult trace;
        TraceLeaf(world, work, Map(world).cmodels[model].leaf, trace);
        return trace;
    }

    inline void LocalPoint(const float* origin, const float (&axis)[3][3], const float* point, double* local)
    {
        const double offset[3]{point[0] - origin[0], point[1] - origin[1], point[2] - origin[2]};
        for (auto row = 0; row < 3; row++)
            local[row] = axis[row][0] * offset[0] + axis[row][1] * offset[1] + axis[row][2] * offset[2];
    }

    template<typename Bound_t>
    bool SegmentBox(const double* start, const double* end, const Bound_t* mins, const Bound_t* maxs, double& fraction, int& enterAxis)
    {
        double enter = 0.0, leave = 1.0;
        enterAxis = -1;
        for (auto axis = 0; axis < 3; axis++)
        {
            const double delta = end[axis] - start[axis];
            if (delta == 0.0)
            {
                if (start[axis] < mins[axis] || start[axis] > maxs[axis])
                    return false;
                continue;
            }
            double t1 = (mins[axis] - start[axis]) / delta;
            double t2 = (maxs[axis] - start[axis]) / delta;
            if (t1 > t2)
                std::swap(t1, t2);
            if (t1 > enter)
            {
                enter = t1;
                enterAxis = axis;
            }
            leave = std::min(leave, t2);
            if (enter > leave)
                return false;
        }

        fraction = enter;
        return true;
    }

    inline void TraceStaticModel(const float* origin,
                                 const float (&axis)[3][3],
                                 const float* mins,
                                 const float* maxs,
                                 const int contents,
                                 const unsigned index,
                                 const Work& work,
                                 TraceResult& trace)
    {
        double start[3], end[3];
        LocalPoint(origin, axis, work.m_start, start);
        LocalPoint(origin, axis, work.m_end, end);
        double fraction;
        int enterAxis;
        if (!SegmentBox(start, end, mins, maxs, fraction, enterAxis))
            return;
        if (static_cast<float>(fraction) < trace.m_fraction)
        {
            trace.m_fraction = static_cast<float>(fraction);
            trace.m_contents = contents;
            trace.m_kind = HitKind::STATIC_MODEL;
            trace.m_index = index;
            trace.m_local_across = enterAxis >= 0 ? std::fabs(end[enterAxis] - start[enterAxis]) : 0.0;
            trace.m_local_magnitude = enterAxis >= 0 ? std::max(std::fabs(mins[enterAxis]), std::fabs(maxs[enterAxis])) : 0.0f;
        }
    }

    inline bool SegmentTouchesStaticModel(const IW3::cStaticModel_s& model, const Work& work)
    {
        const double start[3]{work.m_start[0], work.m_start[1], work.m_start[2]};
        const double end[3]{work.m_end[0], work.m_end[1], work.m_end[2]};
        double fraction;
        int enterAxis;
        return SegmentBox(start, end, model.absmin, model.absmax, fraction, enterAxis);
    }

    inline TraceResult TraceStaticModels(const IW3World& world, const float* start, const float* end, const int contents)
    {
        constexpr float point[3]{};
        const auto work = MakeWork(start, end, point, contents);
        TraceResult trace;
        const auto& cm = world.m_cm;
        for (auto i = 0u; i < cm.numStaticModels; i++)
        {
            const auto& model = cm.staticModelList[i];
            if (!(model.xmodel->contents & contents))
                continue;
            if (!SegmentTouchesStaticModel(model, work))
                continue;
            for (auto surf = 0; surf < model.xmodel->numCollSurfs; surf++)
            {
                const auto& collSurf = model.xmodel->collSurfs[surf];
                TraceStaticModel(model.origin, model.invScaledAxis, collSurf.mins, collSurf.maxs, collSurf.contents, i, work, trace);
            }
        }

        return trace;
    }

    inline bool BoundsMissSegment(const IW4::Bounds& bounds, const Work& work)
    {
        const double start[3]{work.m_start[0], work.m_start[1], work.m_start[2]};
        const double end[3]{work.m_end[0], work.m_end[1], work.m_end[2]};
        double mins[3], maxs[3];
        for (auto axis = 0; axis < 3; axis++)
        {
            const double reach = static_cast<double>(bounds.halfSize.v[axis]) + work.m_half[axis];
            mins[axis] = bounds.midPoint.v[axis] - reach;
            maxs[axis] = bounds.midPoint.v[axis] + reach;
        }
        double fraction;
        int enterAxis;
        return !SegmentBox(start, end, mins, maxs, fraction, enterAxis);
    }

    inline void TraceStaticModelNode(const IW4::clipMap_t& cm, const unsigned nodeIndex, const Work& work, TraceResult& trace)
    {
        const auto& node = cm.smodelNodes[nodeIndex];
        if (node.firstChild >= cm.numStaticModels)
        {
            for (auto child = node.firstChild - cm.numStaticModels; child < node.firstChild - cm.numStaticModels + node.childCount; child++)
            {
                if (!BoundsMissSegment(cm.smodelNodes[child].bounds, work))
                    TraceStaticModelNode(cm, static_cast<unsigned>(child), work, trace);
            }
            return;
        }

        for (auto i = static_cast<unsigned>(node.firstChild); i < node.firstChild + node.childCount; i++)
        {
            const auto& model = cm.staticModelList[i];
            if (!(model.xmodel->contents & work.m_contents) || BoundsMissSegment(model.absBounds, work))
                continue;
            for (auto surf = 0; surf < model.xmodel->numCollSurfs; surf++)
            {
                const auto& collSurf = model.xmodel->collSurfs[surf];
                float mins[3], maxs[3];
                for (auto axis = 0; axis < 3; axis++)
                {
                    mins[axis] = collSurf.bounds.midPoint.v[axis] - collSurf.bounds.halfSize.v[axis];
                    maxs[axis] = collSurf.bounds.midPoint.v[axis] + collSurf.bounds.halfSize.v[axis];
                }
                TraceStaticModel(model.origin, model.invScaledAxis, mins, maxs, collSurf.contents, i, work, trace);
            }
        }
    }

    inline TraceResult TraceStaticModels(const IW4World& world, const float* start, const float* end, const int contents)
    {
        constexpr float point[3]{};
        const auto work = MakeWork(start, end, point, contents);
        TraceResult trace;
        TraceStaticModelNode(world.m_cm, 0u, work, trace);
        return trace;
    }
} // namespace clipmap_query
