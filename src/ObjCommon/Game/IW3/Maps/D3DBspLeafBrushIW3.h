#pragma once

#include "Game/IW3/IW3.h"

#include <algorithm>
#include <expected>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace IW3::d3dbsp
{
    inline void InitLeafBrushNode(cLeafBrushNode_s& node)
    {
        node.axis = 0;
        node.leafBrushCount = 0;
        node.contents = 0;
        node.data.leaf.brushes = nullptr;
        node.data.children.dist = -std::numeric_limits<float>::max();
        node.data.children.range = 0.0f;
        node.data.children.childOffset[0] = 0u;
        node.data.children.childOffset[1] = 0u;
    }

    [[nodiscard]] inline size_t AllocLeafBrushNode(std::vector<cLeafBrushNode_s>& nodes)
    {
        const auto index = nodes.size();
        auto& node = nodes.emplace_back();
        node = {};
        InitLeafBrushNode(node);
        return index;
    }

    [[nodiscard]] inline float LeafBrushPartitionScore(const clipMap_t& clipMap,
                                                       const LeafBrush* leafBrushes,
                                                       const int leafBrushCount,
                                                       const int axis,
                                                       const float (&mins)[3],
                                                       const float (&maxs)[3],
                                                       float& dist)
    {
        auto rightBrushCount = -1;
        auto leftBrushCount = -1;
        auto min = -std::numeric_limits<float>::max();
        auto max = std::numeric_limits<float>::max();

        for (auto brushOffset = 0; brushOffset < leafBrushCount; brushOffset++)
        {
            const auto brushIndex = leafBrushes[brushOffset];
            const auto& brush = clipMap.brushes[brushIndex];
            if (dist > brush.mins[axis])
            {
                if (dist >= brush.maxs[axis])
                {
                    leftBrushCount++;
                    min = std::max(min, brush.maxs[axis]);
                }
            }
            else
            {
                rightBrushCount++;
                max = std::min(max, brush.mins[axis]);
            }
        }

        const auto scoreBrushCount = std::min(rightBrushCount, leftBrushCount);
        dist = (min + max) * 0.5f;
        if (scoreBrushCount <= 0)
            return 0.0f;

        return static_cast<float>(scoreBrushCount) * std::min(max - mins[axis], maxs[axis] - min);
    }

    [[nodiscard]] inline std::expected<size_t, std::string> PartitionLeafBrushes_r(const clipMap_t& clipMap,
                                                                                   std::vector<cLeafBrushNode_s>& nodes,
                                                                                   LeafBrush* leafBrushes,
                                                                                   const int leafBrushCount,
                                                                                   const float (&mins)[3],
                                                                                   const float (&maxs)[3])
    {
        if (leafBrushCount <= 0)
            return std::unexpected("cannot partition an empty leafbrush range");

        const auto nodeIndex = AllocLeafBrushNode(nodes);
        auto bestScore = 0.0f;
        auto axis = -1;
        auto dist = 0.0f;

        for (auto testAxis = 0; testAxis < 3; testAxis++)
        {
            for (auto brushOffset = 0; brushOffset < leafBrushCount; brushOffset++)
            {
                const auto brushIndex = leafBrushes[brushOffset];
                const auto& brush = clipMap.brushes[brushIndex];

                auto testDist = brush.mins[testAxis];
                auto score = LeafBrushPartitionScore(clipMap, leafBrushes, leafBrushCount, testAxis, mins, maxs, testDist);
                if (bestScore < score)
                {
                    bestScore = score;
                    axis = testAxis;
                    dist = testDist;
                }

                testDist = brush.maxs[testAxis];
                score = LeafBrushPartitionScore(clipMap, leafBrushes, leafBrushCount, testAxis, mins, maxs, testDist);
                if (bestScore < score)
                {
                    bestScore = score;
                    axis = testAxis;
                    dist = testDist;
                }
            }
        }

        if (axis >= 0)
        {
            std::vector<LeafBrush> leafBrushesCopy(leafBrushes, leafBrushes + leafBrushCount);
            auto* childLeafBrushes = leafBrushes;
            auto centerBrushCount = 0;
            for (const auto brushIndex : leafBrushesCopy)
            {
                const auto& brush = clipMap.brushes[brushIndex];
                if (dist > brush.mins[axis] && dist < brush.maxs[axis])
                    childLeafBrushes[centerBrushCount++] = brushIndex;
            }

            if (centerBrushCount > 0)
            {
                const auto childNodeIndex = PartitionLeafBrushes_r(clipMap, nodes, childLeafBrushes, centerBrushCount, mins, maxs);
                if (!childNodeIndex)
                    return std::unexpected(std::move(childNodeIndex.error()));

                nodes[nodeIndex].leafBrushCount = -1;
                nodes[nodeIndex].contents = nodes[*childNodeIndex].contents;
                childLeafBrushes += centerBrushCount;
            }

            auto range = std::numeric_limits<float>::max();
            nodes[nodeIndex].axis = static_cast<char>(axis);
            nodes[nodeIndex].data.children.dist = dist;

            for (auto side = 0; side < 2; side++)
            {
                auto childBrushCount = 0;
                for (const auto brushIndex : leafBrushesCopy)
                {
                    const auto& brush = clipMap.brushes[brushIndex];
                    if (side != 0)
                    {
                        if (dist < brush.maxs[axis])
                            continue;

                        range = std::min(range, dist - brush.maxs[axis]);
                    }
                    else
                    {
                        if (dist > brush.mins[axis])
                            continue;

                        range = std::min(range, brush.mins[axis] - dist);
                    }

                    childLeafBrushes[childBrushCount++] = brushIndex;
                }

                if (childBrushCount <= 0)
                    return std::unexpected("leafbrush partition produced an empty child");

                float childMins[3]{mins[0], mins[1], mins[2]};
                float childMaxs[3]{maxs[0], maxs[1], maxs[2]};
                if (side != 0)
                    childMaxs[axis] = dist - range;
                else
                    childMins[axis] = dist + range;

                const auto childNodeIndex = PartitionLeafBrushes_r(clipMap, nodes, childLeafBrushes, childBrushCount, childMins, childMaxs);
                if (!childNodeIndex)
                    return std::unexpected(std::move(childNodeIndex.error()));

                const auto childOffset = *childNodeIndex - nodeIndex;
                if (childOffset > std::numeric_limits<uint16_t>::max())
                    return std::unexpected("leafbrush partition child offset exceeded uint16 range");

                nodes[nodeIndex].data.children.childOffset[side] = static_cast<uint16_t>(childOffset);
                nodes[nodeIndex].contents |= nodes[*childNodeIndex].contents;
                childLeafBrushes += childBrushCount;
            }

            nodes[nodeIndex].data.children.range = range;
            return nodeIndex;
        }

        if (leafBrushCount > std::numeric_limits<int16_t>::max())
            return std::unexpected("leafbrush partition leaf count exceeded int16 range");

        nodes[nodeIndex].leafBrushCount = static_cast<int16_t>(leafBrushCount);
        for (auto brushOffset = 0; brushOffset < leafBrushCount; brushOffset++)
        {
            const auto brushIndex = leafBrushes[brushOffset];
            nodes[nodeIndex].contents |= clipMap.brushes[brushIndex].contents;
        }

        if (nodes[nodeIndex].contents == 0)
            return std::unexpected("leafbrush partition produced a leaf with no contents");

        nodes[nodeIndex].data.leaf.brushes = leafBrushes;
        return nodeIndex;
    }
} // namespace IW3::d3dbsp
