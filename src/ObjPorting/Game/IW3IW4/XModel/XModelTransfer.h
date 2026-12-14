#pragma once

#include "Asset/AssetRegistration.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/XAnimPartsTransfer.h"
#include "Game/IW4/IW4.h"
#include "Porting/ScriptStringTranslation.h"
#include "Utils/MemoryManager.h"
#include "XModel/CollisionTreeCreator.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <type_traits>

namespace porting::iw3_iw4
{
    constexpr size_t SKELETON_MATRIX_SIZE = 64u;
    constexpr uint16_t COLLISION_NODE_HAS_LEAFS = 0x8000u;
    constexpr uint16_t COLLISION_LEAF_TWO_TRIANGLES = 0x8000u;
    constexpr unsigned IW3_MAX_MODEL_BONES = 127u;

    template<size_t Words> bool HasBone(const int (&partBits)[Words], const unsigned bone)
    {
        return bone / 32u < Words && (static_cast<unsigned>(partBits[bone / 32u]) & (1u << (31u - bone % 32u))) != 0u;
    }

    template<size_t Words> std::optional<unsigned> HighestBone(const int (&partBits)[Words])
    {
        for (auto bone = Words * 32u; bone > 0u; bone--)
        {
            if (HasBone(partBits, static_cast<unsigned>(bone - 1u)))
                return static_cast<unsigned>(bone - 1u);
        }

        return std::nullopt;
    }

    template<size_t DestinationWords, size_t SourceWords>
    std::optional<std::string> CopyPartBits(int (&destination)[DestinationWords], const int (&source)[SourceWords])
    {
        for (auto word = DestinationWords; word < SourceWords; word++)
        {
            if (source[word] != 0)
                return std::format("its part bits name bone {}, which does not fit in {} bits", *HighestBone(source), DestinationWords * 32u);
        }

        std::memset(destination, 0, sizeof(destination));
        std::memcpy(destination, source, std::min(sizeof(destination), sizeof(source)));
        return std::nullopt;
    }

    template<size_t Words> void AddPartBits(int (&destination)[Words], const int (&source)[Words])
    {
        for (auto word = 0uz; word < Words; word++)
            destination[word] |= source[word];
    }

    inline void ToBounds(const float (&mins)[3], const float (&maxs)[3], IW4::Bounds& bounds)
    {
        const float midPoint[3]{
            (maxs[0] + mins[0]) * 0.5f,
            (maxs[1] + mins[1]) * 0.5f,
            (maxs[2] + mins[2]) * 0.5f,
        };

        bounds.midPoint.x = midPoint[0];
        bounds.midPoint.y = midPoint[1];
        bounds.midPoint.z = midPoint[2];
        bounds.halfSize.x = maxs[0] - midPoint[0];
        bounds.halfSize.y = maxs[1] - midPoint[1];
        bounds.halfSize.z = maxs[2] - midPoint[2];
    }

    inline void FromBounds(const IW4::Bounds& bounds, float (&mins)[3], float (&maxs)[3])
    {
        mins[0] = bounds.midPoint.x - bounds.halfSize.x;
        mins[1] = bounds.midPoint.y - bounds.halfSize.y;
        mins[2] = bounds.midPoint.z - bounds.halfSize.z;
        maxs[0] = bounds.midPoint.x + bounds.halfSize.x;
        maxs[1] = bounds.midPoint.y + bounds.halfSize.y;
        maxs[2] = bounds.midPoint.z + bounds.halfSize.z;
    }

    template<typename Surface_t> size_t BlendWordCount(const Surface_t& surface)
    {
        return static_cast<size_t>(surface.vertInfo.vertCount[0]) + 3u * static_cast<size_t>(surface.vertInfo.vertCount[1])
               + 5u * static_cast<size_t>(surface.vertInfo.vertCount[2]) + 7u * static_cast<size_t>(surface.vertInfo.vertCount[3]);
    }

    inline std::optional<std::string> ValidateBoneOffset(const unsigned offset, const unsigned numBones, const char* what)
    {
        if (offset % SKELETON_MATRIX_SIZE != 0u)
            return std::format("{} {} is not a multiple of {}", what, offset, SKELETON_MATRIX_SIZE);

        if (offset / SKELETON_MATRIX_SIZE >= numBones)
            return std::format("{} {} names bone {} but the model has {} bones", what, offset, offset / SKELETON_MATRIX_SIZE, numBones);

        return std::nullopt;
    }

    template<typename Tree_t> std::optional<std::string> ValidateCollisionTree(const Tree_t& tree, const unsigned triOffset, const unsigned triCount)
    {
        if (tree.nodeCount > 0u && !tree.nodes)
            return std::format("its collision tree has {} nodes but no node array", tree.nodeCount);

        if (tree.leafCount > 0u && !tree.leafs)
            return std::format("its collision tree has {} leafs but no leaf array", tree.leafCount);

        for (auto i = 0u; i < tree.nodeCount; i++)
        {
            const auto& node = tree.nodes[i];
            const auto childCount = static_cast<unsigned>(node.childCount & ~COLLISION_NODE_HAS_LEAFS);
            const auto limit = (node.childCount & COLLISION_NODE_HAS_LEAFS) ? tree.leafCount : tree.nodeCount;
            if (static_cast<unsigned>(node.childBeginIndex) + childCount > limit)
                return std::format("collision tree node {} refers past the end of its children", i);
        }

        for (auto i = 0u; i < tree.leafCount; i++)
        {
            const auto leaf = tree.leafs[i].triangleBeginIndex;
            const auto begin = static_cast<unsigned>(leaf & ~COLLISION_LEAF_TWO_TRIANGLES);
            const auto count = (leaf & COLLISION_LEAF_TWO_TRIANGLES) ? 2u : 1u;
            if (begin < triOffset || begin + count > triOffset + triCount)
                return std::format("collision tree leaf {} refers outside its triangles", i);
        }

        return std::nullopt;
    }

    template<typename Surface_t> std::optional<std::string> ValidateSurface(const Surface_t& surface, const unsigned numBones)
    {
        if (surface.triCount > 0u && !surface.triIndices)
            return std::format("it has {} triangles but no index array", surface.triCount);

        if (surface.vertCount > 0u && !surface.verts0)
            return std::format("it has {} vertices but no vertex array", surface.vertCount);

        for (auto tri = 0u; tri < surface.triCount; tri++)
        {
            for (const auto index : surface.triIndices[tri].i)
            {
                if (index >= surface.vertCount)
                    return std::format("triangle {} uses vertex {} but the surface has {} vertices", tri, index, surface.vertCount);
            }
        }

        auto blendedVertices = 0uz;
        for (const auto count : surface.vertInfo.vertCount)
        {
            if (count < 0)
                return std::format("it has a negative blend vertex count {}", count);
            blendedVertices += static_cast<size_t>(count);
        }

        if (blendedVertices > surface.vertCount)
            return std::format("it blends {} vertices but has {} vertices", blendedVertices, surface.vertCount);

        const auto blendWords = BlendWordCount(surface);
        if (blendWords > 0u && !surface.vertInfo.vertsBlend)
            return std::format("it blends {} vertices but has no blend array", blendedVertices);

        auto word = 0uz;
        for (auto influences = 0u; influences < 4u; influences++)
        {
            for (auto vertex = 0; vertex < surface.vertInfo.vertCount[influences]; vertex++)
            {
                for (auto bone = 0u; bone <= influences; bone++)
                {
                    if (auto error = ValidateBoneOffset(surface.vertInfo.vertsBlend[word], numBones, "blend bone offset"))
                        return error;
                    word += bone == 0u ? 1u : 2u;
                }
            }
        }

        if (surface.vertListCount > 0u && !surface.vertList)
            return std::format("it has {} rigid vertex lists but no list array", surface.vertListCount);

        auto rigidVertices = 0uz;
        for (auto i = 0u; i < surface.vertListCount; i++)
        {
            const auto& list = surface.vertList[i];
            if (auto error = ValidateBoneOffset(list.boneOffset, numBones, "rigid vertex list bone offset"))
                return std::format("rigid vertex list {}: {}", i, *error);

            if (static_cast<unsigned>(list.triOffset) + list.triCount > surface.triCount)
                return std::format("rigid vertex list {} refers past the end of the triangles", i);

            rigidVertices += list.vertCount;
            if (list.collisionTree)
            {
                if (auto error = ValidateCollisionTree(*list.collisionTree, list.triOffset, list.triCount))
                    return std::format("rigid vertex list {}: {}", i, *error);
            }
        }

        if (rigidVertices > surface.vertCount)
            return std::format("its rigid vertex lists cover {} vertices but it has {} vertices", rigidVertices, surface.vertCount);

        if (const auto highest = HighestBone(surface.partBits); highest && *highest >= numBones)
            return std::format("its part bits name bone {} but the model has {} bones", *highest, numBones);

        return std::nullopt;
    }

    template<typename Model_t> std::optional<std::string> ValidateSkeleton(const Model_t& model)
    {
        if (model.numRootBones > model.numBones)
            return std::format("it has {} root bones but {} bones", model.numRootBones, model.numBones);

        if (model.numBones > 0u && !model.boneNames)
            return std::format("it has {} bones but no bone names", model.numBones);

        if (model.numBones > 0u && !model.baseMat)
            return std::format("it has {} bones but no base pose", model.numBones);

        const auto nonRootBones = static_cast<unsigned>(model.numBones - model.numRootBones);
        if (nonRootBones > 0u && (!model.parentList || !model.quats || !model.trans))
            return std::format("it has {} non-root bones but no parent list, rotations or translations", nonRootBones);

        for (auto i = 0u; i < nonRootBones; i++)
        {
            const auto bone = model.numRootBones + i;
            if (model.parentList[i] == 0u || model.parentList[i] > bone)
                return std::format("bone {} has an invalid parent offset {}", bone, model.parentList[i]);
        }

        return std::nullopt;
    }

    template<typename Destination_t, typename Source_t>
    std::expected<Destination_t*, std::string>
        TranslateBoneNames(const Source_t* names, const unsigned count, const Zone& sourceZone, Zone& destinationZone, GenericAssetRegistration& registration)
    {
        if (count == 0u)
            return nullptr;

        const ScriptStringTranslation scriptStrings(sourceZone, destinationZone);
        auto* result = destinationZone.Memory().Alloc<Destination_t>(count);
        for (auto i = 0u; i < count; i++)
        {
            const auto name = scriptStrings.Translate(names[i]);
            if (!name)
                return std::unexpected(std::format("bone {}: {}", i, name.error()));

            result[i] = static_cast<Destination_t>(*name);
            registration.AddScriptString(*name);
        }

        return result;
    }

    template<typename Surface_t> class RigidVertListTriangles final : public xmodel::IRigidVertListAccessor
    {
    public:
        RigidVertListTriangles(const Surface_t& surface, const unsigned triOffset, const unsigned triCount)
            : m_surface(surface),
              m_tri_offset(triOffset),
              m_tri_count(triCount)
        {
        }

        [[nodiscard]] size_t GetTriOffset() const override
        {
            return m_tri_offset;
        }

        [[nodiscard]] size_t GetTriCount() const override
        {
            return m_tri_count;
        }

        [[nodiscard]] std::array<Eigen::Vector3f, 3> GetCoordinatesForTri(const size_t triIndex) const override
        {
            const auto& tri = m_surface.triIndices[triIndex];
            return {
                Position(tri.i[0]),
                Position(tri.i[1]),
                Position(tri.i[2]),
            };
        }

    private:
        [[nodiscard]] Eigen::Vector3f Position(const size_t vertex) const
        {
            const auto& xyz = m_surface.verts0[vertex].xyz;
            return {xyz.x, xyz.y, xyz.z};
        }

        const Surface_t& m_surface;
        unsigned m_tri_offset;
        unsigned m_tri_count;
    };

    template<typename Tree_t> Tree_t* CopyCollisionTree(MemoryManager& memory, const Tree_t& source)
    {
        auto* tree = memory.Alloc<Tree_t>();
        *tree = source;
        tree->nodes = nullptr;
        tree->leafs = nullptr;

        if (source.nodeCount > 0u)
        {
            tree->nodes = memory.Alloc<std::remove_pointer_t<decltype(tree->nodes)>>(source.nodeCount);
            std::memcpy(tree->nodes, source.nodes, sizeof(*tree->nodes) * source.nodeCount);
        }

        if (source.leafCount > 0u)
        {
            tree->leafs = memory.Alloc<std::remove_pointer_t<decltype(tree->leafs)>>(source.leafCount);
            std::memcpy(tree->leafs, source.leafs, sizeof(*tree->leafs) * source.leafCount);
        }

        return tree;
    }

    template<typename Tree_t, typename Surface_t>
    Tree_t* CreateCollisionTree(MemoryManager& memory, const Surface_t& surface, const unsigned triOffset, const unsigned triCount)
    {
        const RigidVertListTriangles triangles(surface, triOffset, triCount);
        auto staleCoplanar = false;
        const auto common = xmodel::CreateCollisionTree(triangles, staleCoplanar);

        auto* tree = memory.Alloc<Tree_t>();
        tree->trans.x = common->trans.x();
        tree->trans.y = common->trans.y();
        tree->trans.z = common->trans.z();
        tree->scale.x = common->scale.x();
        tree->scale.y = common->scale.y();
        tree->scale.z = common->scale.z();

        tree->nodeCount = static_cast<unsigned>(common->nodes.size());
        tree->nodes = memory.Alloc<std::remove_pointer_t<decltype(tree->nodes)>>(tree->nodeCount);
        for (auto i = 0u; i < tree->nodeCount; i++)
        {
            const auto& commonNode = common->nodes[i];
            auto& node = tree->nodes[i];
            for (auto axis = 0u; axis < 3u; axis++)
            {
                node.aabb.mins[axis] = commonNode.aabb.mins[axis];
                node.aabb.maxs[axis] = commonNode.aabb.maxs[axis];
            }
            node.childBeginIndex = commonNode.childBeginIndex;
            node.childCount = static_cast<uint16_t>(commonNode.childCount | (commonNode.childrenAreLeafs ? COLLISION_NODE_HAS_LEAFS : 0u));
        }

        tree->leafCount = static_cast<unsigned>(common->leafs.size());
        tree->leafs = memory.Alloc<std::remove_pointer_t<decltype(tree->leafs)>>(tree->leafCount);
        for (auto i = 0u; i < tree->leafCount; i++)
        {
            const auto& commonLeaf = common->leafs[i];
            tree->leafs[i].triangleBeginIndex =
                static_cast<uint16_t>(commonLeaf.triangleBeginIndex | (commonLeaf.twoTriangles ? COLLISION_LEAF_TWO_TRIANGLES : 0u));
        }

        return tree;
    }

    enum class MissingCollisionTrees : std::uint8_t
    {
        KEEP,
        CREATE
    };

    template<typename Destination_t, typename Source_t>
    std::optional<std::string> CopySurface(MemoryManager& memory, Destination_t& destination, const Source_t& source, const MissingCollisionTrees missingTrees)
    {
        static_assert(sizeof(*destination.triIndices) == sizeof(*source.triIndices));
        static_assert(sizeof(*destination.verts0) == sizeof(*source.verts0));
        static_assert(sizeof(*destination.vertList) == sizeof(*source.vertList));

        destination.tileMode = source.tileMode;
        destination.deformed = source.deformed;
        destination.vertCount = source.vertCount;
        destination.triCount = source.triCount;
        destination.zoneHandle = source.zoneHandle;
        destination.baseTriIndex = source.baseTriIndex;
        destination.baseVertIndex = source.baseVertIndex;

        if (auto error = CopyPartBits(destination.partBits, source.partBits))
            return error;

        if (source.triCount > 0u)
        {
            destination.triIndices = memory.Alloc<std::remove_pointer_t<decltype(destination.triIndices)>>(source.triCount);
            std::memcpy(destination.triIndices, source.triIndices, sizeof(*source.triIndices) * source.triCount);
        }

        if (source.vertCount > 0u)
        {
            destination.verts0 = memory.Alloc<std::remove_pointer_t<decltype(destination.verts0)>>(source.vertCount);
            std::memcpy(destination.verts0, source.verts0, sizeof(*source.verts0) * source.vertCount);
        }

        std::memcpy(destination.vertInfo.vertCount, source.vertInfo.vertCount, sizeof(destination.vertInfo.vertCount));
        if (const auto blendWords = BlendWordCount(source); blendWords > 0u)
        {
            destination.vertInfo.vertsBlend = memory.Alloc<uint16_t>(blendWords);
            std::memcpy(destination.vertInfo.vertsBlend, source.vertInfo.vertsBlend, sizeof(uint16_t) * blendWords);
        }

        destination.vertListCount = source.vertListCount;
        if (source.vertListCount > 0u)
        {
            using DestinationList = std::remove_pointer_t<decltype(destination.vertList)>;
            using DestinationTree = std::remove_pointer_t<decltype(DestinationList::collisionTree)>;

            destination.vertList = memory.Alloc<DestinationList>(source.vertListCount);
            for (auto i = 0u; i < source.vertListCount; i++)
            {
                const auto& sourceList = source.vertList[i];
                auto& list = destination.vertList[i];
                list.boneOffset = sourceList.boneOffset;
                list.vertCount = sourceList.vertCount;
                list.triOffset = sourceList.triOffset;
                list.triCount = sourceList.triCount;

                if (sourceList.collisionTree)
                {
                    static_assert(sizeof(DestinationTree) == sizeof(*sourceList.collisionTree));
                    list.collisionTree = CopyCollisionTree(memory, *reinterpret_cast<const DestinationTree*>(sourceList.collisionTree));
                }
                else if (missingTrees == MissingCollisionTrees::CREATE && sourceList.triCount > 0u)
                    list.collisionTree = CreateCollisionTree<DestinationTree>(memory, source, sourceList.triOffset, sourceList.triCount);
            }
        }

        return std::nullopt;
    }
} // namespace porting::iw3_iw4
