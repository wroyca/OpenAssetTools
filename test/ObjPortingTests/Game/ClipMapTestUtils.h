#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/ClipMapTransfer.h"
#include "Game/IW4/IW4.h"

#include <cmath>
#include <cstring>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace clipmap_test
{
    inline std::optional<std::string> CheckEnclosing(const IW4::Bounds& bounds, const float* mins, const float* maxs)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            const auto mid = bounds.midPoint.v[axis];
            const auto half = bounds.halfSize.v[axis];
            if (mid - half > mins[axis] || mid + half < maxs[axis])
                return std::format("bounds {}±{} don't enclose {}..{} on axis {}", mid, half, mins[axis], maxs[axis], axis);
            const auto tight = std::max(maxs[axis] - mid, mid - mins[axis]);
            if (half > std::nextafter(std::nextafter(tight, INFINITY), INFINITY))
                return std::format("bounds {}±{} are wider than {}..{} needs on axis {}", mid, half, mins[axis], maxs[axis], axis);
        }

        return std::nullopt;
    }

    inline std::optional<std::string> CompareLeaf(const IW3::cLeaf_t& source, const IW4::cLeaf_t& destination)
    {
        if (source.firstCollAabbIndex != destination.firstCollAabbIndex || source.collAabbCount != destination.collAabbCount
            || source.brushContents != destination.brushContents || source.terrainContents != destination.terrainContents
            || source.leafBrushNode != destination.leafBrushNode)
            return "fields differ";

        return CheckEnclosing(destination.bounds, source.mins, source.maxs);
    }

    inline std::optional<std::string>
        CheckStaticModelTree(const IW4::clipMap_t& destination, const std::vector<const float*>& mins, const std::vector<const float*>& maxs)
    {
        if (destination.smodelNodeCount == 0 || !destination.smodelNodes)
            return "it has no static model root node";

        std::vector<unsigned> seen(destination.numStaticModels);
        std::vector<unsigned> stack{0u};
        std::set<unsigned> visitedNodes;
        while (!stack.empty())
        {
            const auto index = stack.back();
            stack.pop_back();
            if (index >= destination.smodelNodeCount)
                return std::format("static model node {} is outside its {} nodes", index, destination.smodelNodeCount);
            if (!visitedNodes.emplace(index).second)
                return std::format("static model node {} is reached twice", index);

            const auto& node = destination.smodelNodes[index];
            const auto first = static_cast<unsigned>(node.firstChild);
            if (first >= destination.numStaticModels)
            {
                for (auto child = first - destination.numStaticModels; child < first - destination.numStaticModels + node.childCount; child++)
                {
                    if (child >= destination.smodelNodeCount)
                        return std::format("static model node {} has child node {} outside its nodes", index, child);
                    stack.emplace_back(child);
                }
                continue;
            }

            for (auto model = first; model < first + node.childCount; model++)
            {
                if (model >= destination.numStaticModels)
                    return std::format("static model node {} has child model {} outside its models", index, model);
                seen[model]++;
            }
        }

        for (auto index : visitedNodes)
        {
            const auto& node = destination.smodelNodes[index];
            std::vector<unsigned> models;
            std::vector<unsigned> pending{index};
            while (!pending.empty())
            {
                const auto& current = destination.smodelNodes[pending.back()];
                pending.pop_back();
                if (current.firstChild >= destination.numStaticModels)
                {
                    for (auto child = current.firstChild - destination.numStaticModels;
                         child < current.firstChild - destination.numStaticModels + current.childCount;
                         child++)
                        pending.emplace_back(child);
                }
                else
                {
                    for (auto model = static_cast<unsigned>(current.firstChild); model < current.firstChild + current.childCount; model++)
                        models.emplace_back(model);
                }
            }
            for (const auto model : models)
            {
                for (auto axis = 0; axis < 3; axis++)
                {
                    if (node.bounds.midPoint.v[axis] - node.bounds.halfSize.v[axis] > mins[model][axis]
                        || node.bounds.midPoint.v[axis] + node.bounds.halfSize.v[axis] < maxs[model][axis])
                        return std::format("static model node {} doesn't enclose static model {}", index, model);
                }
            }
        }

        for (auto model = 0u; model < destination.numStaticModels; model++)
        {
            if (seen[model] != 1u)
                return std::format("static model {} is reached {} times", model, seen[model]);
        }

        return std::nullopt;
    }

    inline std::optional<std::string> CompareClipMaps(const IW3::clipMap_t& source, const IW4::clipMap_t& destination)
    {
        if (source.planeCount != destination.planeCount || source.numStaticModels != destination.numStaticModels
            || source.numMaterials != destination.numMaterials || source.numBrushSides != destination.numBrushSides
            || source.numBrushEdges != destination.numBrushEdges || source.numNodes != destination.numNodes || source.numLeafs != destination.numLeafs
            || porting::iw3_iw4::ConvertedLeafBrushNodeCount(source) != destination.leafbrushNodesCount || source.numLeafBrushes != destination.numLeafBrushes
            || source.numLeafSurfaces != destination.numLeafSurfaces || source.vertCount != destination.vertCount || source.triCount != destination.triCount
            || source.borderCount != destination.borderCount || source.partitionCount != destination.partitionCount
            || source.aabbTreeCount != destination.aabbTreeCount || source.numSubModels != destination.numSubModels
            || source.numBrushes != destination.numBrushes)
            return "element counts differ";
        if (destination.dynEntCount[0] || destination.dynEntCount[1])
            return "it has dynamic entities";
        if (source.checksum != destination.checksum)
            return "checksums differ";

        for (auto i = 0; i < source.planeCount; i++)
        {
            const auto& s = source.planes[i];
            const auto& d = destination.planes[i];
            if (std::memcmp(s.normal, d.normal, sizeof(s.normal)) != 0 || s.dist != d.dist || s.type != d.type)
                return std::format("plane {} differs", i);
        }
        for (auto i = 0u; i < source.numMaterials; i++)
        {
            const auto& s = source.materials[i];
            const auto& d = destination.materials[i];
            if (std::strcmp(s.material, d.name) != 0 || s.surfaceFlags != d.surfaceFlags || s.contentFlags != d.contents)
                return std::format("collision material {} differs", i);
        }
        for (auto i = 0u; i < source.numBrushSides; i++)
        {
            const auto& s = source.brushsides[i];
            const auto& d = destination.brushsides[i];
            if (s.plane - source.planes != d.plane - destination.planes || s.materialNum != d.materialNum
                || s.firstAdjacentSideOffset != static_cast<unsigned char>(d.firstAdjacentSideOffset) || s.edgeCount != d.edgeCount)
                return std::format("brush side {} differs", i);
        }
        if (source.numBrushEdges && std::memcmp(source.brushEdges, destination.brushEdges, source.numBrushEdges) != 0)
            return "brush edges differ";
        for (auto i = 0u; i < source.numNodes; i++)
        {
            const auto& s = source.nodes[i];
            const auto& d = destination.nodes[i];
            if (s.plane - source.planes != d.plane - destination.planes || s.children[0] != d.children[0] || s.children[1] != d.children[1])
                return std::format("node {} differs", i);
        }
        for (auto i = 0u; i < source.numLeafs; i++)
        {
            if (auto error = CompareLeaf(source.leafs[i], destination.leafs[i]))
                return std::format("leaf {}: {}", i, *error);
        }
        if (source.numLeafBrushes && std::memcmp(source.leafbrushes, destination.leafbrushes, sizeof(IW3::LeafBrush) * source.numLeafBrushes) != 0)
            return "leaf brushes differ";
        for (auto i = 0u; i < destination.leafbrushNodesCount; i++)
        {
            const auto& s = source.leafbrushNodes[i];
            const auto& d = destination.leafbrushNodes[i];
            if (s.axis != d.axis || s.leafBrushCount != d.leafBrushCount || s.contents != d.contents)
                return std::format("leaf brush node {} differs", i);
            if (s.leafBrushCount > 0)
            {
                if (std::memcmp(s.data.leaf.brushes, d.data.leaf.brushes, sizeof(IW3::LeafBrush) * static_cast<std::size_t>(s.leafBrushCount)) != 0)
                    return std::format("the brushes of leaf brush node {} differ", i);
                const auto sourceInside = s.data.leaf.brushes >= source.leafbrushes && s.data.leaf.brushes < source.leafbrushes + source.numLeafBrushes;
                const auto destinationInside =
                    d.data.leaf.brushes >= destination.leafbrushes && d.data.leaf.brushes < destination.leafbrushes + destination.numLeafBrushes;
                if (sourceInside != destinationInside
                    || (sourceInside && s.data.leaf.brushes - source.leafbrushes != d.data.leaf.brushes - destination.leafbrushes))
                    return std::format("the brush list of leaf brush node {} is not shared the same way", i);
            }
            else if (s.data.children.dist != d.data.children.dist || s.data.children.range != d.data.children.range
                     || s.data.children.childOffset[0] != d.data.children.childOffset[0] || s.data.children.childOffset[1] != d.data.children.childOffset[1])
                return std::format("the children of leaf brush node {} differ", i);
        }
        if (source.vertCount && std::memcmp(source.verts, destination.verts, sizeof(IW3::vec3_t) * source.vertCount) != 0)
            return "vertices differ";
        if (source.triCount
            && std::memcmp(source.triIndices, destination.triIndices, sizeof(std::uint16_t) * 3u * static_cast<std::size_t>(source.triCount)) != 0)
            return "triangles differ";
        const auto walkableBytes = static_cast<std::size_t>((3 * source.triCount + 31) / 32 * 4);
        if (walkableBytes && std::memcmp(source.triEdgeIsWalkable, destination.triEdgeIsWalkable, walkableBytes) != 0)
            return "walkable edges differ";
        if (source.borderCount
            && std::memcmp(source.borders, destination.borders, sizeof(IW3::CollisionBorder) * static_cast<std::size_t>(source.borderCount)) != 0)
            return "borders differ";
        for (auto i = 0; i < source.partitionCount; i++)
        {
            const auto& s = source.partitions[i];
            const auto& d = destination.partitions[i];
            if (s.triCount != static_cast<unsigned char>(d.triCount) || s.borderCount != static_cast<unsigned char>(d.borderCount) || d.firstVertSegment != 0
                || s.firstTri != d.firstTri || (s.borderCount && s.borders - source.borders != d.borders - destination.borders))
                return std::format("partition {} differs", i);
        }
        for (auto i = 0; i < source.aabbTreeCount; i++)
        {
            const auto& s = source.aabbTrees[i];
            const auto& d = destination.aabbTrees[i];
            if (std::memcmp(s.origin, d.midPoint, sizeof(s.origin)) != 0 || std::memcmp(s.halfSize, d.halfSize, sizeof(s.halfSize)) != 0
                || s.materialIndex != d.materialIndex || s.childCount != d.childCount || s.u.firstChildIndex != d.u.firstChildIndex)
                return std::format("collision AABB tree {} differs", i);
        }
        for (auto i = 0u; i < source.numSubModels; i++)
        {
            const auto& s = source.cmodels[i];
            const auto& d = destination.cmodels[i];
            if (s.radius != d.radius)
                return std::format("brush model {} radius differs", i);
            if (auto error = CheckEnclosing(d.bounds, s.mins, s.maxs))
                return std::format("brush model {}: {}", i, *error);
            if (auto error = CompareLeaf(s.leaf, d.leaf))
                return std::format("brush model {} leaf: {}", i, *error);
        }
        for (auto i = 0u; i < source.numBrushes; i++)
        {
            const auto& s = source.brushes[i];
            const auto& d = destination.brushes[i];
            if (s.numsides != d.numsides || d.glassPieceIndex != 0 || s.contents != destination.brushContents[i]
                || (s.numsides && s.sides - source.brushsides != d.sides - destination.brushsides))
                return std::format("brush {} differs", i);
            auto usesEdges = false;
            for (auto a = 0; a < 2; a++)
            {
                for (auto b = 0; b < 3; b++)
                {
                    if (s.axialMaterialNum[a][b] != d.axialMaterialNum[a][b]
                        || s.firstAdjacentSideOffsets[a][b] != static_cast<unsigned char>(d.firstAdjacentSideOffsets[a][b])
                        || s.edgeCount[a][b] != d.edgeCount[a][b])
                        return std::format("the axial sides of brush {} differ", i);
                    usesEdges = usesEdges || s.edgeCount[a][b];
                }
            }
            for (auto side = 0u; side < s.numsides; side++)
                usesEdges = usesEdges || s.sides[side].edgeCount;
            if (usesEdges && s.baseAdjacentSide - source.brushEdges != d.baseAdjacentSide - destination.brushEdges)
                return std::format("the adjacency of brush {} differs", i);
            if (auto error = CheckEnclosing(destination.brushBounds[i], s.mins, s.maxs))
                return std::format("brush {}: {}", i, *error);
        }

        std::vector<const float*> mins, maxs;
        for (auto i = 0u; i < source.numStaticModels; i++)
        {
            const auto& s = source.staticModelList[i];
            const auto& d = destination.staticModelList[i];
            if (!d.xmodel || std::memcmp(s.origin, d.origin, sizeof(s.origin)) != 0
                || std::memcmp(s.invScaledAxis, d.invScaledAxis, sizeof(s.invScaledAxis)) != 0)
                return std::format("static model {} differs", i);
            if (std::strcmp(s.xmodel->name, d.xmodel->name) != 0)
                return std::format("the model of static model {} is {} instead of {}", i, d.xmodel->name, s.xmodel->name);
            if (auto error = CheckEnclosing(d.absBounds, s.absmin, s.absmax))
                return std::format("static model {}: {}", i, *error);
            mins.emplace_back(s.absmin);
            maxs.emplace_back(s.absmax);
        }

        return CheckStaticModelTree(destination, mins, maxs);
    }
} // namespace clipmap_test
