#pragma once

#pragma warning(push, 0)
#include <Eigen>
#pragma warning(pop)

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace xmodel
{
    struct CommonCollisionAabb
    {
        std::array<uint16_t, 3> mins;
        std::array<uint16_t, 3> maxs;
    };

    struct CommonCollisionNode
    {
        CommonCollisionAabb aabb;
        uint16_t childBeginIndex;
        uint16_t childCount : 15;
        uint16_t childrenAreLeafs : 1;
    };

    struct CommonCollisionLeaf
    {
        uint16_t triangleBeginIndex : 15;
        uint16_t twoTriangles : 1;
    };

    struct CommonCollisionTree
    {
        Eigen::Vector3f trans;
        Eigen::Vector3f scale;
        std::vector<CommonCollisionNode> nodes;
        std::vector<CommonCollisionLeaf> leafs;
    };

    class IRigidVertListAccessor
    {
    public:
        IRigidVertListAccessor() = default;
        virtual ~IRigidVertListAccessor() = default;
        IRigidVertListAccessor(const IRigidVertListAccessor& other) = default;
        IRigidVertListAccessor(IRigidVertListAccessor&& other) noexcept = default;
        IRigidVertListAccessor& operator=(const IRigidVertListAccessor& other) = default;
        IRigidVertListAccessor& operator=(IRigidVertListAccessor&& other) noexcept = default;

        [[nodiscard]] virtual size_t GetTriOffset() const = 0;
        [[nodiscard]] virtual size_t GetTriCount() const = 0;
        [[nodiscard]] virtual std::array<Eigen::Vector3f, 3> GetCoordinatesForTri(size_t triIndex) const = 0;
    };

    // Create the collision tree of a vertex list. Without split, the tree
    // is a single node with all of the leafs, which is what the linker ends
    // up with when it reads garbage while it looks for a split plane (see
    // the unsplitCollisionTrees of an IW3 model for details).
    //
    std::unique_ptr<CommonCollisionTree> CreateCollisionTree(const IRigidVertListAccessor& vertList, bool split = true);
} // namespace xmodel
