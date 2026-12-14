#include "PhysicsTransfer.h"

#include "XModelTransfer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <optional>

namespace
{
    using namespace porting::iw3_iw4;

    static_assert(sizeof(IW3::cplane_s) == sizeof(IW4::cplane_s));
    static_assert(sizeof(IW3::PhysMass) == sizeof(IW4::PhysMass));
    static_assert(sizeof(IW3::cbrushedge_t) == sizeof(IW4::cbrushedge_t));

    template<typename Plane_t, typename Side_t> std::optional<std::string> CheckSidePlane(const Side_t& side, const Plane_t* planes, const unsigned sideIndex)
    {
        if (side.plane != &planes[sideIndex])
            return std::format("side {} does not use plane {}", sideIndex, sideIndex);

        return std::nullopt;
    }

    std::expected<IW4::BrushWrapper*, std::string> ConvertBrush(MemoryManager& memory, const IW3::BrushWrapper& source)
    {
        if (source.contents != 0)
            return std::unexpected(std::format("its contents {:#x} have no place in IW4", source.contents));

        if (source.numsides > std::numeric_limits<uint16_t>::max())
            return std::unexpected(std::format("it has {} sides", source.numsides));

        if (source.numsides > 0u && (!source.sides || !source.planes))
            return std::unexpected(std::format("it has {} sides but no side or plane array", source.numsides));

        if (source.totalEdgeCount < 0 || (source.totalEdgeCount > 0 && !source.baseAdjacentSide))
            return std::unexpected(std::format("it has {} edges but no edge array", source.totalEdgeCount));

        auto* brush = memory.Alloc<IW4::BrushWrapper>();
        ToBounds(source.mins, source.maxs, brush->bounds);
        brush->brush.numsides = static_cast<uint16_t>(source.numsides);
        brush->brush.glassPieceIndex = 0u;

        for (auto i = 0u; i < 2u; i++)
        {
            for (auto axis = 0u; axis < 3u; axis++)
            {
                const auto offset = source.firstAdjacentSideOffsets[i][axis];
                if (offset < 0 || offset > std::numeric_limits<unsigned char>::max())
                    return std::unexpected(std::format("its axial side offset {} does not fit in a byte", offset));

                brush->brush.axialMaterialNum[i][axis] = source.axialMaterialNum[i][axis];
                brush->brush.firstAdjacentSideOffsets[i][axis] = static_cast<unsigned char>(offset);
                brush->brush.edgeCount[i][axis] = static_cast<unsigned char>(source.edgeCount[i][axis]);
            }
        }

        if (source.numsides > 0u)
        {
            brush->planes = memory.Alloc<IW4::cplane_s>(source.numsides);
            std::memcpy(brush->planes, source.planes, sizeof(IW4::cplane_s) * source.numsides);

            brush->brush.sides = memory.Alloc<IW4::cbrushside_t>(source.numsides);
            for (auto i = 0u; i < source.numsides; i++)
            {
                const auto& sourceSide = source.sides[i];
                if (auto error = CheckSidePlane(sourceSide, source.planes, i))
                    return std::unexpected(std::move(*error));

                if (sourceSide.materialNum > std::numeric_limits<uint16_t>::max())
                    return std::unexpected(std::format("side {} has material {}", i, sourceSide.materialNum));

                if (sourceSide.firstAdjacentSideOffset < 0 || sourceSide.firstAdjacentSideOffset > std::numeric_limits<signed char>::max())
                    return std::unexpected(
                        std::format("side {} has the edge offset {}, which does not fit in a signed byte", i, sourceSide.firstAdjacentSideOffset));

                auto& side = brush->brush.sides[i];
                side.plane = &brush->planes[i];
                side.materialNum = static_cast<uint16_t>(sourceSide.materialNum);
                side.firstAdjacentSideOffset = static_cast<char>(sourceSide.firstAdjacentSideOffset);
                side.edgeCount = sourceSide.edgeCount;
            }
        }

        brush->totalEdgeCount = source.totalEdgeCount;
        if (source.totalEdgeCount > 0)
        {
            brush->brush.baseAdjacentSide = memory.Alloc<IW4::cbrushedge_t>(static_cast<size_t>(source.totalEdgeCount));
            std::memcpy(brush->brush.baseAdjacentSide, source.baseAdjacentSide, sizeof(IW4::cbrushedge_t) * static_cast<size_t>(source.totalEdgeCount));
        }

        return brush;
    }

    std::expected<IW3::BrushWrapper*, std::string> ConvertBrush(MemoryManager& memory, const IW4::BrushWrapper& source)
    {
        const auto numsides = static_cast<unsigned>(source.brush.numsides);
        if (source.brush.glassPieceIndex != 0u)
            return std::unexpected(std::format("it belongs to glass piece {}", source.brush.glassPieceIndex));

        if (numsides > 0u && (!source.brush.sides || !source.planes))
            return std::unexpected(std::format("it has {} sides but no side or plane array", numsides));

        if (source.totalEdgeCount < 0 || (source.totalEdgeCount > 0 && !source.brush.baseAdjacentSide))
            return std::unexpected(std::format("it has {} edges but no edge array", source.totalEdgeCount));

        auto* brush = memory.Alloc<IW3::BrushWrapper>();
        FromBounds(source.bounds, brush->mins, brush->maxs);
        brush->contents = 0;
        brush->numsides = numsides;

        for (auto i = 0u; i < 2u; i++)
        {
            for (auto axis = 0u; axis < 3u; axis++)
            {
                brush->axialMaterialNum[i][axis] = source.brush.axialMaterialNum[i][axis];
                brush->firstAdjacentSideOffsets[i][axis] = static_cast<int16_t>(source.brush.firstAdjacentSideOffsets[i][axis]);
                brush->edgeCount[i][axis] = static_cast<char>(source.brush.edgeCount[i][axis]);
            }
        }

        if (numsides > 0u)
        {
            brush->planes = memory.Alloc<IW3::cplane_s>(numsides);
            std::memcpy(brush->planes, source.planes, sizeof(IW3::cplane_s) * numsides);

            brush->sides = memory.Alloc<IW3::cbrushside_t>(numsides);
            for (auto i = 0u; i < numsides; i++)
            {
                const auto& sourceSide = source.brush.sides[i];
                if (auto error = CheckSidePlane(sourceSide, source.planes, i))
                    return std::unexpected(std::move(*error));

                if (sourceSide.firstAdjacentSideOffset < 0)
                    return std::unexpected(std::format("side {} has the negative edge offset {}", i, static_cast<int>(sourceSide.firstAdjacentSideOffset)));

                auto& side = brush->sides[i];
                side.plane = &brush->planes[i];
                side.materialNum = sourceSide.materialNum;
                side.firstAdjacentSideOffset = static_cast<int16_t>(sourceSide.firstAdjacentSideOffset);
                side.edgeCount = sourceSide.edgeCount;
            }
        }

        brush->totalEdgeCount = source.totalEdgeCount;
        if (source.totalEdgeCount > 0)
        {
            brush->baseAdjacentSide = memory.Alloc<IW3::cbrushedge_t>(static_cast<size_t>(source.totalEdgeCount));
            std::memcpy(brush->baseAdjacentSide, source.brush.baseAdjacentSide, sizeof(IW3::cbrushedge_t) * static_cast<size_t>(source.totalEdgeCount));
        }

        return brush;
    }

    struct WorldBox
    {
        double mins[3];
        double maxs[3];
    };

    WorldBox GeomWorldBox(const IW4::PhysGeomInfo& geom)
    {
        double center[3]{geom.bounds.midPoint.x, geom.bounds.midPoint.y, geom.bounds.midPoint.z};
        double half[3]{};

        switch (geom.type)
        {
        case IW4_PHYS_GEOM_BOX:
            for (auto axis = 0u; axis < 3u; axis++)
            {
                for (auto row = 0u; row < 3u; row++)
                    half[axis] += std::fabs(static_cast<double>(geom.orientation[row][axis])) * geom.bounds.halfSize.v[row];
            }
            break;

        case IW4_PHYS_GEOM_CYLINDER:
            for (auto axis = 0u; axis < 3u; axis++)
            {
                const auto direction = static_cast<double>(geom.orientation[0][axis]);
                half[axis] = std::fabs(direction) * geom.bounds.halfSize.z + geom.bounds.halfSize.x * std::sqrt(std::max(0.0, 1.0 - direction * direction));
            }
            break;

        default:
            center[0] = geom.brushWrapper->bounds.midPoint.x;
            center[1] = geom.brushWrapper->bounds.midPoint.y;
            center[2] = geom.brushWrapper->bounds.midPoint.z;
            half[0] = geom.brushWrapper->bounds.halfSize.x;
            half[1] = geom.brushWrapper->bounds.halfSize.y;
            half[2] = geom.brushWrapper->bounds.halfSize.z;
            break;
        }

        WorldBox box{};
        for (auto axis = 0u; axis < 3u; axis++)
        {
            box.mins[axis] = center[axis] - half[axis];
            box.maxs[axis] = center[axis] + half[axis];
        }

        return box;
    }
} // namespace

namespace porting::iw3_iw4
{
    std::expected<IW4::PhysCollmap*, std::string> CreatePhysCollmap(MemoryManager& memory, const IW3::PhysGeomList& source, const std::string& name)
    {
        if (source.count == 0u)
            return std::unexpected("its physics geometry list is empty");

        if (!source.geoms)
            return std::unexpected(std::format("its physics geometry list has {} geometries but no geometry array", source.count));

        auto* collmap = memory.Alloc<IW4::PhysCollmap>();
        collmap->name = memory.Dup(name.c_str());
        collmap->count = source.count;
        collmap->geoms = memory.Alloc<IW4::PhysGeomInfo>(source.count);
        std::memcpy(&collmap->mass, &source.mass, sizeof(collmap->mass));

        WorldBox all{
            .mins = {std::numeric_limits<double>::max(),    std::numeric_limits<double>::max(),    std::numeric_limits<double>::max()   },
            .maxs = {std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()},
        };

        for (auto i = 0u; i < source.count; i++)
        {
            const auto& sourceGeom = source.geoms[i];
            auto& geom = collmap->geoms[i];
            std::memcpy(geom.orientation, sourceGeom.orientation, sizeof(geom.orientation));

            if ((sourceGeom.type == IW3_PHYS_GEOM_BRUSH) != (sourceGeom.brush != nullptr))
                return std::unexpected(std::format("physics geometry {} of type {} {} a brush", i, sourceGeom.type, sourceGeom.brush ? "has" : "lacks"));

            switch (sourceGeom.type)
            {
            case IW3_PHYS_GEOM_BRUSH:
            {
                auto brush = ConvertBrush(memory, *sourceGeom.brush);
                if (!brush)
                    return std::unexpected(std::format("the brush of physics geometry {} can't be converted: {}", i, brush.error()));

                geom.type = IW4_PHYS_GEOM_BRUSH;
                geom.brushWrapper = *brush;
                geom.bounds.midPoint.x = sourceGeom.offset[0];
                geom.bounds.midPoint.y = sourceGeom.offset[1];
                geom.bounds.midPoint.z = sourceGeom.offset[2];
                geom.bounds.halfSize.x = sourceGeom.halfLengths[0];
                geom.bounds.halfSize.y = sourceGeom.halfLengths[1];
                geom.bounds.halfSize.z = sourceGeom.halfLengths[2];
                break;
            }

            case IW3_PHYS_GEOM_BOX:
                geom.type = IW4_PHYS_GEOM_BOX;
                geom.bounds.midPoint.x = sourceGeom.offset[0];
                geom.bounds.midPoint.y = sourceGeom.offset[1];
                geom.bounds.midPoint.z = sourceGeom.offset[2];
                geom.bounds.halfSize.x = sourceGeom.halfLengths[0];
                geom.bounds.halfSize.y = sourceGeom.halfLengths[1];
                geom.bounds.halfSize.z = sourceGeom.halfLengths[2];
                break;

            case IW3_PHYS_GEOM_CYLINDER:
                if (sourceGeom.halfLengths[2] != 0.0f)
                    return std::unexpected(std::format("physics cylinder {} has a third half length {}", i, sourceGeom.halfLengths[2]));

                geom.type = IW4_PHYS_GEOM_CYLINDER;
                geom.bounds.midPoint.x = sourceGeom.offset[0];
                geom.bounds.midPoint.y = sourceGeom.offset[1];
                geom.bounds.midPoint.z = sourceGeom.offset[2];
                geom.bounds.halfSize.x = sourceGeom.halfLengths[1];
                geom.bounds.halfSize.y = sourceGeom.halfLengths[1];
                geom.bounds.halfSize.z = sourceGeom.halfLengths[0];
                break;

            default:
                return std::unexpected(std::format("physics geometry {} has the type {}, which has no IW4 counterpart", i, sourceGeom.type));
            }

            const auto box = GeomWorldBox(geom);
            for (auto axis = 0u; axis < 3u; axis++)
            {
                all.mins[axis] = std::min(all.mins[axis], box.mins[axis]);
                all.maxs[axis] = std::max(all.maxs[axis], box.maxs[axis]);
            }
        }

        collmap->bounds.midPoint.x = static_cast<float>((all.maxs[0] + all.mins[0]) * 0.5);
        collmap->bounds.midPoint.y = static_cast<float>((all.maxs[1] + all.mins[1]) * 0.5);
        collmap->bounds.midPoint.z = static_cast<float>((all.maxs[2] + all.mins[2]) * 0.5);
        collmap->bounds.halfSize.x = static_cast<float>((all.maxs[0] - all.mins[0]) * 0.5);
        collmap->bounds.halfSize.y = static_cast<float>((all.maxs[1] - all.mins[1]) * 0.5);
        collmap->bounds.halfSize.z = static_cast<float>((all.maxs[2] - all.mins[2]) * 0.5);

        return collmap;
    }

    std::expected<IW3::PhysGeomList*, std::string> CreatePhysGeomList(MemoryManager& memory, const IW4::PhysCollmap& source)
    {
        if (source.count == 0u)
            return std::unexpected("its phys collmap is empty");

        if (!source.geoms)
            return std::unexpected(std::format("its phys collmap has {} geometries but no geometry array", source.count));

        auto* list = memory.Alloc<IW3::PhysGeomList>();
        list->count = source.count;
        list->geoms = memory.Alloc<IW3::PhysGeomInfo>(source.count);
        std::memcpy(&list->mass, &source.mass, sizeof(list->mass));

        for (auto i = 0u; i < source.count; i++)
        {
            const auto& sourceGeom = source.geoms[i];
            auto& geom = list->geoms[i];
            std::memcpy(geom.orientation, sourceGeom.orientation, sizeof(geom.orientation));

            if ((sourceGeom.type == IW4_PHYS_GEOM_BRUSH) != (sourceGeom.brushWrapper != nullptr))
                return std::unexpected(std::format("physics geometry {} of type {} {} a brush", i, sourceGeom.type, sourceGeom.brushWrapper ? "has" : "lacks"));

            switch (sourceGeom.type)
            {
            case IW4_PHYS_GEOM_BRUSH:
            {
                auto brush = ConvertBrush(memory, *sourceGeom.brushWrapper);
                if (!brush)
                    return std::unexpected(std::format("the brush of physics geometry {} can't be converted: {}", i, brush.error()));

                geom.type = IW3_PHYS_GEOM_BRUSH;
                geom.brush = *brush;
                geom.offset[0] = sourceGeom.bounds.midPoint.x;
                geom.offset[1] = sourceGeom.bounds.midPoint.y;
                geom.offset[2] = sourceGeom.bounds.midPoint.z;
                geom.halfLengths[0] = sourceGeom.bounds.halfSize.x;
                geom.halfLengths[1] = sourceGeom.bounds.halfSize.y;
                geom.halfLengths[2] = sourceGeom.bounds.halfSize.z;
                break;
            }

            case IW4_PHYS_GEOM_BOX:
                geom.type = IW3_PHYS_GEOM_BOX;
                geom.offset[0] = sourceGeom.bounds.midPoint.x;
                geom.offset[1] = sourceGeom.bounds.midPoint.y;
                geom.offset[2] = sourceGeom.bounds.midPoint.z;
                geom.halfLengths[0] = sourceGeom.bounds.halfSize.x;
                geom.halfLengths[1] = sourceGeom.bounds.halfSize.y;
                geom.halfLengths[2] = sourceGeom.bounds.halfSize.z;
                break;

            case IW4_PHYS_GEOM_CYLINDER:
                if (sourceGeom.bounds.halfSize.x != sourceGeom.bounds.halfSize.y)
                    return std::unexpected(
                        std::format("physics cylinder {} has two radii {} and {}", i, sourceGeom.bounds.halfSize.x, sourceGeom.bounds.halfSize.y));

                geom.type = IW3_PHYS_GEOM_CYLINDER;
                geom.offset[0] = sourceGeom.bounds.midPoint.x;
                geom.offset[1] = sourceGeom.bounds.midPoint.y;
                geom.offset[2] = sourceGeom.bounds.midPoint.z;
                geom.halfLengths[0] = sourceGeom.bounds.halfSize.z;
                geom.halfLengths[1] = sourceGeom.bounds.halfSize.x;
                geom.halfLengths[2] = 0.0f;
                break;

            default:
                return std::unexpected(std::format("physics geometry {} has the type {}, which has no IW3 counterpart", i, sourceGeom.type));
            }
        }

        return list;
    }
} // namespace porting::iw3_iw4
