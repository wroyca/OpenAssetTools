#include "ClipMapTransfer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr auto AXIAL_SIDES = 6u;
        constexpr auto MAX_ADJACENT_OFFSET = std::numeric_limits<std::uint8_t>::max();

        template<typename T> bool Inside(const T* pointer, const T* array, const std::size_t count, const std::size_t extent = 1u)
        {
            if (!array || pointer < array)
                return false;

            const auto offset = static_cast<std::size_t>(pointer - array);
            return offset < count && extent <= count - offset;
        }

        std::optional<std::string> CheckLeaf(const IW3::clipMap_t& cm, const IW3::cLeaf_t& leaf)
        {
            const auto nodeCount = ConvertedLeafBrushNodeCount(cm);
            if (auto error = CheckBounds(leaf.mins, leaf.maxs))
                return error;
            if (auto error = CheckContents(static_cast<std::uint32_t>(leaf.brushContents)))
                return std::format("its brush {}", *error);
            if (auto error = CheckContents(static_cast<std::uint32_t>(leaf.terrainContents)))
                return std::format("its terrain {}", *error);
            if (leaf.leafBrushNode < 0 || (nodeCount > 0 && static_cast<unsigned>(leaf.leafBrushNode) >= nodeCount)
                || (nodeCount == 0 && leaf.leafBrushNode != 0))
                return std::format("its leaf brush node {} is outside the {} leaf brush nodes it keeps", leaf.leafBrushNode, nodeCount);
            if (leaf.collAabbCount && leaf.firstCollAabbIndex + leaf.collAabbCount > cm.aabbTreeCount)
            {
                return std::format("its collision AABB trees {}..{} are outside the {} trees",
                                   leaf.firstCollAabbIndex,
                                   leaf.firstCollAabbIndex + leaf.collAabbCount - 1,
                                   cm.aabbTreeCount);
            }

            return std::nullopt;
        }

        std::optional<std::string> CheckVisibility(const IW3::clipMap_t& cm)
        {
            if (cm.numClusters <= 0 || cm.clusterBytes <= 0)
                return std::nullopt;
            if (!cm.visibility)
                return "it has clusters but no visibility";

            const auto rows = cm.vised ? cm.numClusters : 1;
            for (auto i = 0; i < rows * cm.clusterBytes; i++)
            {
                if (static_cast<unsigned char>(cm.visibility[i]) != 0xFFu)
                {
                    return "its cluster visibility hides clusters from each other, and IW4 keeps no cluster visibility in its clip map; only the "
                           "visibility where every cluster sees every other, which every stock IW3 multiplayer map has, is dropped";
                }
            }

            return std::nullopt;
        }

        std::optional<std::string> CheckBrushAdjacency(const IW3::clipMap_t& cm, const IW3::cbrush_t& brush)
        {
            const auto sideCount = AXIAL_SIDES + brush.numsides;
            const auto checkSide = [&](const int offset, const unsigned edgeCount, const unsigned side) -> std::optional<std::string>
            {
                if (offset < 0 || offset > static_cast<int>(MAX_ADJACENT_OFFSET))
                    return std::format("the adjacency offset {} of its side {} is outside the {} IW4 can store", offset, side, MAX_ADJACENT_OFFSET);
                if (!edgeCount)
                    return std::nullopt;
                if (!Inside(brush.baseAdjacentSide + offset, cm.brushEdges, cm.numBrushEdges, edgeCount))
                    return std::format("the {} adjacent sides of its side {} are outside the {} brush edges", edgeCount, side, cm.numBrushEdges);
                for (auto i = 0u; i < edgeCount; i++)
                {
                    const auto adjacent = static_cast<unsigned char>(brush.baseAdjacentSide[offset + i]);
                    if (adjacent >= sideCount)
                        return std::format("its side {} is adjacent to side {}, and it has {} sides", side, adjacent, sideCount);
                }

                return std::nullopt;
            };

            for (auto side = 0u; side < AXIAL_SIDES; side++)
            {
                if (auto error = checkSide(
                        brush.firstAdjacentSideOffsets[side & 1u][side >> 1u], static_cast<unsigned char>(brush.edgeCount[side & 1u][side >> 1u]), side))
                    return error;
            }
            for (auto i = 0u; i < brush.numsides; i++)
            {
                const auto& side = brush.sides[i];
                if (auto error = checkSide(side.firstAdjacentSideOffset, static_cast<unsigned char>(side.edgeCount), AXIAL_SIDES + i))
                    return error;
            }

            return std::nullopt;
        }

        std::optional<std::string> CheckAll(const IW3::clipMap_t& cm)
        {
            if (auto error = CheckVisibility(cm))
                return error;

            if (cm.planeCount < 0 || cm.triCount < 0 || cm.borderCount < 0 || cm.partitionCount < 0 || cm.aabbTreeCount < 0)
                return "it has a negative element count";

            for (auto i = 0; i < cm.planeCount; i++)
            {
                const auto& plane = cm.planes[i];
                const auto type = static_cast<unsigned char>(plane.type);
                if (type > 3)
                    return std::format("its plane {} has type {}", i, type);
                unsigned signBits = 0;
                for (auto axis = 0; axis < 3; axis++)
                {
                    if (plane.normal[axis] < 0)
                        signBits |= 1u << axis;
                }
                if (signBits != static_cast<unsigned char>(plane.signbits))
                    return std::format(
                        "the sign bits {} of its plane {} don't follow its normal, and IW4 keeps no sign bits", static_cast<unsigned char>(plane.signbits), i);
            }

            for (auto i = 0u; i < cm.numMaterials; i++)
            {
                const auto& material = cm.materials[i];
                if (!std::memchr(material.material, 0, sizeof(material.material)))
                    return std::format("the name of its collision material {} is not terminated", i);
                if (auto error = CheckContents(static_cast<std::uint32_t>(material.contentFlags)))
                    return std::format(R"(its collision material "{}": {})", material.material, *error);
                if (auto error = CheckSurfaceFlags(static_cast<std::uint32_t>(material.surfaceFlags)))
                    return std::format(R"(its collision material "{}": {})", material.material, *error);
            }

            for (auto i = 0u; i < cm.numBrushSides; i++)
            {
                const auto& side = cm.brushsides[i];
                if (!Inside(side.plane, cm.planes, static_cast<std::size_t>(cm.planeCount)))
                    return std::format("its brush side {} refers to a plane outside its {} planes", i, cm.planeCount);
                if (side.materialNum >= cm.numMaterials)
                    return std::format("its brush side {} refers to collision material {}, and it has {}", i, side.materialNum, cm.numMaterials);
            }

            for (auto i = 0u; i < cm.numNodes; i++)
            {
                const auto& node = cm.nodes[i];
                if (!Inside(node.plane, cm.planes, static_cast<std::size_t>(cm.planeCount)))
                    return std::format("its node {} refers to a plane outside its {} planes", i, cm.planeCount);
                for (const auto child : node.children)
                {
                    if (child >= 0 && static_cast<unsigned>(child) >= cm.numNodes)
                        return std::format("its node {} has child node {}, and it has {} nodes", i, child, cm.numNodes);
                    if (child < 0 && static_cast<unsigned>(~child) >= cm.numLeafs)
                        return std::format("its node {} has child leaf {}, and it has {} leafs", i, ~child, cm.numLeafs);
                }
            }

            for (auto i = 0u; i < cm.numLeafs; i++)
            {
                if (auto error = CheckLeaf(cm, cm.leafs[i]))
                    return std::format("its leaf {}: {}", i, *error);
            }

            for (auto i = 0u; i < cm.numLeafBrushes; i++)
            {
                if (cm.leafbrushes[i] >= cm.numBrushes)
                    return std::format("its leaf brush {} refers to brush {}, and it has {} brushes", i, cm.leafbrushes[i], cm.numBrushes);
            }

            const auto nodeCount = ConvertedLeafBrushNodeCount(cm);
            for (auto i = 0u; i < nodeCount; i++)
            {
                const auto& node = cm.leafbrushNodes[i];
                if (static_cast<unsigned char>(node.axis) > 2)
                    return std::format("its leaf brush node {} has axis {}", i, static_cast<unsigned char>(node.axis));
                if (auto error = CheckContents(static_cast<std::uint32_t>(node.contents)))
                    return std::format("its leaf brush node {}: {}", i, *error);
                if (node.leafBrushCount > 0)
                {
                    const auto* brushes = node.data.leaf.brushes;
                    if (!brushes)
                        return std::format("its leaf brush node {} has {} brushes and no brush list", i, node.leafBrushCount);
                    for (auto j = 0; j < node.leafBrushCount; j++)
                    {
                        if (brushes[j] >= cm.numBrushes)
                            return std::format("its leaf brush node {} refers to brush {}, and it has {} brushes", i, brushes[j], cm.numBrushes);
                    }
                    continue;
                }
                if (node.leafBrushCount < 0 && i + 1 >= nodeCount)
                    return std::format("its leaf brush node {} continues past its {} leaf brush nodes", i, nodeCount);
                for (const auto offset : node.data.children.childOffset)
                {
                    if (i + offset >= nodeCount)
                        return std::format("its leaf brush node {} has a child {} nodes on, and it keeps {} leaf brush nodes", i, offset, nodeCount);
                }
            }

            for (auto i = 0; i < cm.triCount * 3; i++)
            {
                if (cm.triIndices[i] >= cm.vertCount)
                    return std::format("its triangle {} refers to vertex {}, and it has {} vertices", i / 3, cm.triIndices[i], cm.vertCount);
            }

            for (auto i = 0; i < cm.partitionCount; i++)
            {
                const auto& partition = cm.partitions[i];
                if (partition.firstTri < 0 || partition.firstTri + partition.triCount > cm.triCount)
                    return std::format("its collision partition {} has triangles outside its {} triangles", i, cm.triCount);
                if (partition.borderCount && !Inside(partition.borders, cm.borders, static_cast<std::size_t>(cm.borderCount), partition.borderCount))
                    return std::format("its collision partition {} has borders outside its {} borders", i, cm.borderCount);
            }

            for (auto i = 0; i < cm.aabbTreeCount; i++)
            {
                const auto& tree = cm.aabbTrees[i];
                if (tree.materialIndex >= cm.numMaterials)
                    return std::format("its collision AABB tree {} refers to collision material {}, and it has {}", i, tree.materialIndex, cm.numMaterials);
                if (tree.childCount)
                {
                    if (tree.u.firstChildIndex < 0 || tree.u.firstChildIndex + tree.childCount > cm.aabbTreeCount)
                        return std::format("its collision AABB tree {} has children outside its {} trees", i, cm.aabbTreeCount);
                }
                else if (tree.u.partitionIndex < 0 || tree.u.partitionIndex >= cm.partitionCount)
                    return std::format("its collision AABB tree {} refers to partition {}, and it has {}", i, tree.u.partitionIndex, cm.partitionCount);
            }

            for (auto i = 0u; i < cm.numSubModels; i++)
            {
                const auto& model = cm.cmodels[i];
                if (auto error = CheckBounds(model.mins, model.maxs))
                    return std::format("its brush model {}: {}", i, *error);
                if (auto error = CheckLeaf(cm, model.leaf))
                    return std::format("the leaf of its brush model {}: {}", i, *error);
            }

            for (auto i = 0u; i < cm.numBrushes; i++)
            {
                const auto& brush = cm.brushes[i];
                if (brush.numsides > std::numeric_limits<std::uint16_t>::max())
                    return std::format("its brush {} has {} sides", i, brush.numsides);
                if (brush.numsides && !Inside(brush.sides, cm.brushsides, cm.numBrushSides, brush.numsides))
                    return std::format("its brush {} has sides outside its {} brush sides", i, cm.numBrushSides);
                if (auto error = CheckBounds(brush.mins, brush.maxs))
                    return std::format("its brush {}: {}", i, *error);
                if (auto error = CheckContents(static_cast<std::uint32_t>(brush.contents)))
                    return std::format("its brush {}: {}", i, *error);
                for (const auto& materials : brush.axialMaterialNum)
                {
                    for (const auto material : materials)
                    {
                        if (material < 0 || static_cast<unsigned>(material) >= cm.numMaterials)
                            return std::format("its brush {} has an axial side with collision material {}, and it has {}", i, material, cm.numMaterials);
                    }
                }
                if (auto error = CheckBrushAdjacency(cm, brush))
                    return std::format("its brush {}: {}", i, *error);
            }

            for (auto i = 0u; i < cm.numStaticModels; i++)
            {
                const auto& model = cm.staticModelList[i];
                if (!model.xmodel)
                    return std::format("its static model {} has no model", i);
                if (auto error = CheckBounds(model.absmin, model.absmax))
                    return std::format("its static model {}: {}", i, *error);
            }

            return CheckStaticModelTree(cm.numStaticModels);
        }

    } // namespace

    bool HasBoxLeafBrushNode(const IW3::clipMap_t& cm)
    {
        if (cm.leafbrushNodesCount == 0 || cm.box_model.leaf.leafBrushNode != static_cast<int>(cm.leafbrushNodesCount - 1))
            return false;

        const auto& node = cm.leafbrushNodes[cm.leafbrushNodesCount - 1];
        return node.leafBrushCount == 1 && node.data.leaf.brushes && node.data.leaf.brushes[0] == cm.numBrushes;
    }

    unsigned ConvertedLeafBrushNodeCount(const IW3::clipMap_t& cm)
    {
        return cm.leafbrushNodesCount - (HasBoxLeafBrushNode(cm) ? 1u : 0u);
    }

    std::optional<std::string> CheckCollision(const IW3::clipMap_t& cm)
    {
        return CheckAll(cm);
    }

    std::optional<std::string> CheckContents(const std::uint32_t contents)
    {
        if (const auto unknown = contents & ~SHARED_CONTENTS)
            return std::format("its contents 0x{:08x} have bits 0x{:08x} whose meaning IW3 and IW4 don't share", contents, unknown);

        return std::nullopt;
    }

    std::optional<std::string> CheckSurfaceFlags(const std::uint32_t surfaceFlags)
    {
        if (const auto unknown = surfaceFlags & ~(SHARED_SURFACE_FLAGS | SURFACE_TYPE_MASK))
            return std::format("its surface flags 0x{:08x} have bits 0x{:08x} whose meaning IW3 and IW4 don't share", surfaceFlags, unknown);

        if (const auto surfaceType = (surfaceFlags & SURFACE_TYPE_MASK) >> SURFACE_TYPE_SHIFT; surfaceType > LAST_SHARED_SURFACE_TYPE)
            return std::format("its surface type {} is not one IW3 defines", surfaceType);

        return std::nullopt;
    }

    std::optional<std::string> CheckBounds(const float* mins, const float* maxs)
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            if (!std::isfinite(mins[axis]) || !std::isfinite(maxs[axis]))
                return std::format("its bounds are not finite on axis {}", axis);
            if (mins[axis] > maxs[axis])
                return std::format("its bounds are inverted on axis {} ({} > {})", axis, mins[axis], maxs[axis]);
        }

        return std::nullopt;
    }

    IW4::Bounds EnclosingBounds(const float* mins, const float* maxs)
    {
        IW4::Bounds bounds{};
        for (auto axis = 0; axis < 3; axis++)
        {
            const float mid = (mins[axis] + maxs[axis]) * 0.5f;
            float half = std::max(maxs[axis] - mid, mid - mins[axis]);
            while (mid - half > mins[axis] || mid + half < maxs[axis])
                half = std::nextafter(half, std::numeric_limits<float>::infinity());

            bounds.midPoint.v[axis] = mid;
            bounds.halfSize.v[axis] = half;
        }

        return bounds;
    }

    namespace
    {
        struct PendingNode
        {
            std::size_t m_first_child;
            std::size_t m_child_count;
            StaticModelBox m_box;
        };

        StaticModelBox Union(const StaticModelBox& first, const StaticModelBox& second)
        {
            StaticModelBox box{};
            for (auto axis = 0; axis < 3; axis++)
            {
                box.m_mins[axis] = std::min(first.m_mins[axis], second.m_mins[axis]);
                box.m_maxs[axis] = std::max(first.m_maxs[axis], second.m_maxs[axis]);
            }

            return box;
        }

        std::vector<std::vector<PendingNode>> BuildLevels(const std::vector<StaticModelBox>& models)
        {
            std::vector<std::vector<PendingNode>> levels(1);
            for (auto first = 0uz; first < models.size(); first += STATIC_MODEL_NODE_CHILDREN)
            {
                const auto count = std::min<std::size_t>(STATIC_MODEL_NODE_CHILDREN, models.size() - first);
                auto box = models[first];
                for (auto i = first + 1; i < first + count; i++)
                    box = Union(box, models[i]);
                levels.back().emplace_back(PendingNode{first, count, box});
            }

            if (levels.back().empty())
                levels.back().emplace_back(PendingNode{0u, 0u, StaticModelBox{}});

            while (levels.back().size() > 1)
            {
                const auto& children = levels.back();
                std::vector<PendingNode> parents;
                for (auto first = 0uz; first < children.size(); first += STATIC_MODEL_NODE_CHILDREN)
                {
                    const auto count = std::min<std::size_t>(STATIC_MODEL_NODE_CHILDREN, children.size() - first);
                    auto box = children[first].m_box;
                    for (auto i = first + 1; i < first + count; i++)
                        box = Union(box, children[i].m_box);
                    parents.emplace_back(PendingNode{first, count, box});
                }
                levels.emplace_back(std::move(parents));
            }

            return levels;
        }
    } // namespace

    std::optional<std::string> CheckStaticModelTree(const std::size_t modelCount)
    {
        auto nodeCount = 0uz;
        auto levelSize = std::max<std::size_t>(1u, (modelCount + STATIC_MODEL_NODE_CHILDREN - 1) / STATIC_MODEL_NODE_CHILDREN);
        nodeCount += levelSize;
        while (levelSize > 1)
        {
            levelSize = (levelSize + STATIC_MODEL_NODE_CHILDREN - 1) / STATIC_MODEL_NODE_CHILDREN;
            nodeCount += levelSize;
        }

        if (modelCount + nodeCount > std::numeric_limits<std::uint16_t>::max())
        {
            return std::format("its {} static models need {} static model nodes, more than the {} static models and nodes IW4 can number",
                               modelCount,
                               nodeCount,
                               std::numeric_limits<std::uint16_t>::max());
        }

        return std::nullopt;
    }

    std::vector<IW4::SModelAabbNode> BuildStaticModelTree(const std::vector<StaticModelBox>& models)
    {
        const auto levels = BuildLevels(models);

        std::vector<std::size_t> levelStart(levels.size());
        auto nodeCount = 0uz;
        for (auto level = levels.size(); level-- > 0;)
        {
            levelStart[level] = nodeCount;
            nodeCount += levels[level].size();
        }

        std::vector<IW4::SModelAabbNode> nodes(nodeCount);
        for (auto level = 0uz; level < levels.size(); level++)
        {
            for (auto i = 0uz; i < levels[level].size(); i++)
            {
                const auto& pending = levels[level][i];
                auto& node = nodes[levelStart[level] + i];
                node.bounds = EnclosingBounds(pending.m_box.m_mins, pending.m_box.m_maxs);
                node.childCount = static_cast<std::uint16_t>(pending.m_child_count);
                if (level == 0)
                    node.firstChild = static_cast<std::uint16_t>(pending.m_first_child);
                else
                    node.firstChild = static_cast<std::uint16_t>(models.size() + levelStart[level - 1] + pending.m_first_child);
            }
        }

        return nodes;
    }
} // namespace porting::iw3_iw4
