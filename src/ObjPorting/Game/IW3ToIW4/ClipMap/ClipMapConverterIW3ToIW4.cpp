#include "ClipMapConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/ClipMapTransfer.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW3IW4/WorldModelTransfer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr auto AXIAL_SIDES = 6u;

        template<typename T> bool Inside(const T* pointer, const T* array, const std::size_t count, const std::size_t extent = 1u)
        {
            if (!array || pointer < array)
                return false;

            const auto offset = static_cast<std::size_t>(pointer - array);
            return offset < count && extent <= count - offset;
        }

        void ConvertLeaf(const IW3::cLeaf_t& source, IW4::cLeaf_t& destination)
        {
            destination.firstCollAabbIndex = source.firstCollAabbIndex;
            destination.collAabbCount = source.collAabbCount;
            destination.brushContents = source.brushContents;
            destination.terrainContents = source.terrainContents;
            destination.bounds = EnclosingBounds(source.mins, source.maxs);
            destination.leafBrushNode = source.leafBrushNode;
        }

        bool Finite(const float* values, const std::size_t count)
        {
            return std::all_of(values,
                               values + count,
                               [](const float value)
                               {
                                   return std::isfinite(value);
                               });
        }

        std::optional<std::string> CheckDynamicEntity(const IW3::clipMap_t& cm, const unsigned list, const IW3::DynEntityDef& def)
        {
            if (def.type != IW3::DYNENT_TYPE_CLUTTER && def.type != IW3::DYNENT_TYPE_DESTRUCT)
                return std::format("its type {} is neither clutter (1) nor destructible (2)", static_cast<int>(def.type));
            if (!Finite(def.pose.quat, 4u) || !Finite(def.pose.origin, 3u))
                return "its placement is not finite";
            if (!Finite(&def.mass.centerOfMass[0], 3u) || !Finite(&def.mass.momentsOfInertia[0], 3u) || !Finite(&def.mass.productsOfInertia[0], 3u))
                return "its mass is not finite";
            if (list == 0u)
            {
                if (!def.xModel)
                    return "it is a model entity without a model";
                if (def.brushModel != 0u)
                    return std::format("it is a model entity with brush model {}", def.brushModel);
            }
            else
            {
                if (def.xModel)
                    return "it is a brush entity with a model";
                if (def.brushModel == 0u || def.brushModel >= cm.numSubModels)
                    return std::format("its brush model {} is not one of the {} brush models after the world",
                                       def.brushModel,
                                       cm.numSubModels > 0u ? cm.numSubModels - 1u : 0u);
            }
            if (def.physicsBrushModel != 0u)
                return std::format("its physics brush model {} has no established meaning in IW4, where no stock entity sets one", def.physicsBrushModel);
            if (def.destroyPieces)
            {
                return std::format(
                    R"(its destroy pieces "{}" have no IW4 counterpart: IW4's dynamic entity definition has no pieces, and its destroy path spawns none)",
                    def.destroyPieces->name ? def.destroyPieces->name : "");
            }
            if (!def.physPreset)
                return "it has no phys preset, from which both engines create its physics object";
            if (auto error = CheckContents(static_cast<std::uint32_t>(def.contents)))
                return error;
            return std::nullopt;
        }

        std::optional<std::string> ConvertDynamicEntities(const IW3::clipMap_t& cm,
                                                          IW4::clipMap_t& clipMap,
                                                          ConversionContext& conversion,
                                                          const PublicWorldNames& publicNames,
                                                          const WorldBrushPlan& plan,
                                                          GenericAssetRegistration& registration)
        {
            auto& memory = conversion.GetMemory();
            for (auto list = 0u; list < 2u; list++)
            {
                const auto count = cm.dynEntCount[list];
                clipMap.dynEntCount[list] = count;
                if (count == 0u)
                    continue;
                if (!cm.dynEntDefList[list])
                    return std::format("its dynamic entity list {} counts {} entities but has no definitions", list, count);

                auto* definitions = memory.Alloc<IW4::DynEntityDef>(count);
                for (auto i = 0u; i < count; i++)
                {
                    const auto& source = cm.dynEntDefList[list][i];
                    if (auto error = CheckDynamicEntity(cm, list, source))
                        return std::format("its dynamic entity {} of list {}: {}", i, list, *error);

                    auto& destination = definitions[i];
                    destination.type = static_cast<IW4::DynEntityType>(source.type);
                    std::memcpy(destination.pose.quat, source.pose.quat, sizeof(destination.pose.quat));
                    std::memcpy(destination.pose.origin, source.pose.origin, sizeof(destination.pose.origin));
                    if (source.xModel)
                    {
                        auto model = PortWorldModel(conversion, source.xModel, publicNames, registration);
                        if (!model)
                            return std::format("the model of its dynamic entity {} of list {} could not be ported: {}", i, list, model.error());
                        destination.xModel = *model;
                    }
                    if (source.brushModel != 0u)
                    {
                        const auto brushModel = plan.BrushModelOf(source.brushModel);
                        if (!brushModel)
                            return std::format(
                                "its dynamic entity {} of list {} names brush model {}, which has no planned IW4 brush model", i, list, source.brushModel);
                        destination.brushModel = static_cast<std::uint16_t>(*brushModel);
                    }
                    else
                        destination.brushModel = 0u;
                    destination.physicsBrushModel = source.physicsBrushModel;
                    auto effect = PortWorldEffect(conversion, source.destroyFx, publicNames, registration);
                    if (!effect)
                        return std::format("the destroy effect of its dynamic entity {} of list {} could not be ported: {}", i, list, effect.error());
                    destination.destroyFx = *effect;
                    auto preset = conversion.PortIsolatedDependency<IW3::AssetPhysPreset, IW4::AssetPhysPreset>(
                        source.physPreset, IsolationOf(PhysPresetNaming()), registration);
                    if (!preset)
                        return std::format("the phys preset of its dynamic entity {} of list {} could not be ported: {}", i, list, preset.error());
                    destination.physPreset = *preset;
                    destination.health = source.health;
                    std::memcpy(&destination.mass, &source.mass, sizeof(destination.mass));
                    destination.contents = source.contents;
                }
                clipMap.dynEntDefList[list] = definitions;
                clipMap.dynEntPoseList[list] = memory.Alloc<IW4::DynEntityPose>(count);
                clipMap.dynEntClientList[list] = memory.Alloc<IW4::DynEntityClient>(count);
                clipMap.dynEntCollList[list] = memory.Alloc<IW4::DynEntityColl>(count);
            }
            return std::nullopt;
        }

        const IW3::cbrush_t* BoxAdjacencyOf(const IW3::clipMap_t& cm)
        {
            for (auto i = 0u; i < cm.numBrushes; i++)
            {
                const auto& brush = cm.brushes[i];
                if (brush.numsides != 0u || !brush.baseAdjacentSide)
                    continue;
                auto box = true;
                for (auto side = 0u; side < AXIAL_SIDES; side++)
                    box = box && brush.edgeCount[side & 1u][side >> 1u] == 4;
                if (box)
                    return &brush;
            }
            return nullptr;
        }

        void AddCarePackage(const IW3::clipMap_t& cm,
                            IW4::clipMap_t& clipMap,
                            const unsigned brushModel,
                            const unsigned material,
                            const unsigned leafBrushNode,
                            MemoryManager& memory)
        {
            const auto brushIndex = cm.numBrushes;
            IW4::Bounds brushBounds{};
            IW4::Bounds leafBounds{};
            IW4::Bounds modelBounds{};
            for (auto a = 0; a < 3; a++)
            {
                brushBounds.midPoint.v[a] = leafBounds.midPoint.v[a] = modelBounds.midPoint.v[a] = CARE_PACKAGE_MIDPOINT[a];
                brushBounds.halfSize.v[a] = CARE_PACKAGE_HALF_SIZE[a];
                leafBounds.halfSize.v[a] = CARE_PACKAGE_HALF_SIZE[a] + 0.125f;
                modelBounds.halfSize.v[a] = CARE_PACKAGE_HALF_SIZE[a] + 1.0f;
            }

            auto& brush = clipMap.brushes[brushIndex];
            brush = {};
            const auto* adjacency = BoxAdjacencyOf(cm);
            if (adjacency)
                brush.baseAdjacentSide = clipMap.brushEdges + (adjacency->baseAdjacentSide - cm.brushEdges);
            for (auto a = 0; a < 2; a++)
            {
                for (auto b = 0; b < 3; b++)
                {
                    brush.axialMaterialNum[a][b] = static_cast<std::int16_t>(material);
                    if (adjacency)
                    {
                        brush.firstAdjacentSideOffsets[a][b] = static_cast<char>(static_cast<std::uint8_t>(adjacency->firstAdjacentSideOffsets[a][b]));
                        brush.edgeCount[a][b] = adjacency->edgeCount[a][b];
                    }
                }
            }
            clipMap.brushBounds[brushIndex] = brushBounds;
            clipMap.brushContents[brushIndex] = CARE_PACKAGE_CONTENTS;

            auto* brushes = memory.Alloc<IW4::LeafBrush>(1u);
            brushes[0] = static_cast<IW4::LeafBrush>(brushIndex);
            auto& node = clipMap.leafbrushNodes[leafBrushNode];
            node.axis = 0;
            node.leafBrushCount = 1;
            node.contents = CARE_PACKAGE_CONTENTS;
            node.data.leaf.brushes = brushes;

            auto& model = clipMap.cmodels[brushModel];
            model.bounds = modelBounds;
            auto radius = 0.0f;
            for (auto a = 0; a < 3; a++)
            {
                const auto extent = std::fabs(modelBounds.midPoint.v[a]) + modelBounds.halfSize.v[a];
                radius += extent * extent;
            }
            model.radius = std::sqrt(radius);
            model.leaf.firstCollAabbIndex = static_cast<std::uint16_t>(std::min(cm.aabbTreeCount, static_cast<int>(std::numeric_limits<std::uint16_t>::max())));
            model.leaf.collAabbCount = 0;
            model.leaf.brushContents = CARE_PACKAGE_CONTENTS;
            model.leaf.terrainContents = 0;
            model.leaf.bounds = leafBounds;
            model.leaf.leafBrushNode = static_cast<int>(leafBrushNode);
        }
    } // namespace

    bool ClipMapConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::expected<XAssetInfo<IW4::clipMap_t>*, std::string> ClipMapConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::clipMap_t>& sourceAsset,
                                                                                                   ConversionContext& conversion) const
    {
        const auto& cm = *sourceAsset.Asset();
        if (auto error = CheckCollision(cm))
            return std::unexpected(std::move(*error));

        std::optional<std::vector<MapEntity>> entities;
        if (cm.mapEnts)
        {
            auto parsed = SourceEntities(*cm.mapEnts);
            if (!parsed)
                return std::unexpected(std::format("its map entities can't be read: {}", parsed.error()));
            entities = std::move(*parsed);
        }
        const auto plan = WorldBrushPlan::Make(cm, entities ? &*entities : nullptr, FindSourceGfxWorld(conversion, sourceAsset.m_name));
        if (!plan)
            return std::unexpected(std::format("its brush models can't be planned: {}", plan.error()));

        AssetRegistration<IW4::AssetClipMapMp> registration(conversion.GetDestinationName());
        auto& memory = conversion.GetMemory();
        auto* clipMap = memory.Alloc<IW4::clipMap_t>();
        clipMap->name = memory.Dup(conversion.GetDestinationName().c_str());

        clipMap->planeCount = cm.planeCount;
        clipMap->planes = cm.planeCount ? memory.Alloc<IW4::cplane_s>(static_cast<std::size_t>(cm.planeCount)) : nullptr;
        for (auto i = 0; i < cm.planeCount; i++)
        {
            std::memcpy(clipMap->planes[i].normal, cm.planes[i].normal, sizeof(clipMap->planes[i].normal));
            clipMap->planes[i].dist = cm.planes[i].dist;
            clipMap->planes[i].type = cm.planes[i].type;
        }
        const auto planeOf = [&cm, clipMap](const IW3::cplane_s* plane)
        {
            return &clipMap->planes[plane - cm.planes];
        };

        clipMap->numStaticModels = cm.numStaticModels;
        const auto publicNames = PublicWorldNames(cm.mapEnts, conversion.SourceZones());
        clipMap->staticModelList = cm.numStaticModels ? memory.Alloc<IW4::cStaticModel_s>(cm.numStaticModels) : nullptr;
        std::vector<StaticModelBox> staticModelBoxes(cm.numStaticModels);
        for (auto i = 0u; i < cm.numStaticModels; i++)
        {
            const auto& source = cm.staticModelList[i];
            auto& destination = clipMap->staticModelList[i];
            auto model = PortWorldModel(conversion, source.xmodel, publicNames, registration);
            if (!model)
                return std::unexpected(std::format("the model of its static model {} could not be ported: {}", i, model.error()));
            destination.xmodel = *model;
            std::memcpy(destination.origin, source.origin, sizeof(destination.origin));
            std::memcpy(destination.invScaledAxis, source.invScaledAxis, sizeof(destination.invScaledAxis));
            destination.absBounds = EnclosingBounds(source.absmin, source.absmax);
            std::memcpy(staticModelBoxes[i].m_mins, source.absmin, sizeof(staticModelBoxes[i].m_mins));
            std::memcpy(staticModelBoxes[i].m_maxs, source.absmax, sizeof(staticModelBoxes[i].m_maxs));
        }

        const auto carePackage = plan->CarePackageModel();
        std::optional<unsigned> carePackageMaterial;
        if (carePackage)
        {
            for (auto i = 0u; i < cm.numMaterials && !carePackageMaterial; i++)
            {
                if (cm.materials[i].material && std::string_view(cm.materials[i].material) == CARE_PACKAGE_MATERIAL
                    && cm.materials[i].surfaceFlags == CARE_PACKAGE_SURFACE_FLAGS && cm.materials[i].contentFlags == CARE_PACKAGE_CONTENTS)
                    carePackageMaterial = i;
            }
        }
        if (carePackage && cm.numBrushes == std::numeric_limits<std::uint16_t>::max())
            return std::unexpected("it has no brush number left for the care package collision IW4's airdrop script clones");
        const auto appendMaterial = carePackage && !carePackageMaterial;
        if (appendMaterial)
            carePackageMaterial = cm.numMaterials;

        clipMap->numMaterials = cm.numMaterials + (appendMaterial ? 1u : 0u);
        clipMap->materials = clipMap->numMaterials ? memory.Alloc<IW4::ClipMaterial>(clipMap->numMaterials) : nullptr;
        for (auto i = 0u; i < cm.numMaterials; i++)
        {
            clipMap->materials[i].name = memory.Dup(cm.materials[i].material);
            clipMap->materials[i].surfaceFlags = cm.materials[i].surfaceFlags;
            clipMap->materials[i].contents = cm.materials[i].contentFlags;
        }
        if (appendMaterial)
        {
            clipMap->materials[cm.numMaterials].name = memory.Dup(CARE_PACKAGE_MATERIAL);
            clipMap->materials[cm.numMaterials].surfaceFlags = CARE_PACKAGE_SURFACE_FLAGS;
            clipMap->materials[cm.numMaterials].contents = CARE_PACKAGE_CONTENTS;
        }

        clipMap->numBrushSides = cm.numBrushSides;
        clipMap->brushsides = cm.numBrushSides ? memory.Alloc<IW4::cbrushside_t>(cm.numBrushSides) : nullptr;
        for (auto i = 0u; i < cm.numBrushSides; i++)
        {
            const auto& source = cm.brushsides[i];
            auto& destination = clipMap->brushsides[i];
            destination.plane = planeOf(source.plane);
            destination.materialNum = static_cast<std::uint16_t>(source.materialNum);
            destination.firstAdjacentSideOffset = static_cast<char>(static_cast<std::uint8_t>(source.firstAdjacentSideOffset));
            destination.edgeCount = source.edgeCount;
        }

        clipMap->numBrushEdges = cm.numBrushEdges;
        clipMap->brushEdges = cm.numBrushEdges ? memory.Alloc<IW4::cbrushedge_t>(cm.numBrushEdges) : nullptr;
        if (cm.numBrushEdges)
            std::memcpy(clipMap->brushEdges, cm.brushEdges, cm.numBrushEdges);

        clipMap->numNodes = cm.numNodes;
        clipMap->nodes = cm.numNodes ? memory.Alloc<IW4::cNode_t>(cm.numNodes) : nullptr;
        for (auto i = 0u; i < cm.numNodes; i++)
        {
            clipMap->nodes[i].plane = planeOf(cm.nodes[i].plane);
            clipMap->nodes[i].children[0] = cm.nodes[i].children[0];
            clipMap->nodes[i].children[1] = cm.nodes[i].children[1];
        }

        clipMap->numLeafs = cm.numLeafs;
        clipMap->leafs = cm.numLeafs ? memory.Alloc<IW4::cLeaf_t>(cm.numLeafs) : nullptr;
        for (auto i = 0u; i < cm.numLeafs; i++)
            ConvertLeaf(cm.leafs[i], clipMap->leafs[i]);

        clipMap->numLeafBrushes = cm.numLeafBrushes;
        clipMap->leafbrushes = cm.numLeafBrushes ? memory.Alloc<IW4::LeafBrush>(cm.numLeafBrushes) : nullptr;
        if (cm.numLeafBrushes)
            std::memcpy(clipMap->leafbrushes, cm.leafbrushes, sizeof(IW4::LeafBrush) * cm.numLeafBrushes);

        const auto leafBrushNodeCount = ConvertedLeafBrushNodeCount(cm);
        std::map<const IW3::LeafBrush*, std::size_t> separateBrushLists;
        for (auto i = 0u; i < leafBrushNodeCount; i++)
        {
            const auto& node = cm.leafbrushNodes[i];
            if (node.leafBrushCount <= 0 || Inside(node.data.leaf.brushes, cm.leafbrushes, cm.numLeafBrushes, static_cast<std::size_t>(node.leafBrushCount)))
                continue;
            auto& count = separateBrushLists[node.data.leaf.brushes];
            count = std::max(count, static_cast<std::size_t>(node.leafBrushCount));
        }
        std::map<const IW3::LeafBrush*, IW4::LeafBrush*> separateCopies;
        for (const auto& [list, count] : separateBrushLists)
        {
            auto* copy = memory.Alloc<IW4::LeafBrush>(count);
            std::memcpy(copy, list, sizeof(IW4::LeafBrush) * count);
            separateCopies.emplace(list, copy);
        }

        const auto destinationLeafBrushNodeCount = leafBrushNodeCount + (carePackage ? 1u : 0u);
        clipMap->leafbrushNodesCount = destinationLeafBrushNodeCount;
        clipMap->leafbrushNodes = destinationLeafBrushNodeCount ? memory.Alloc<IW4::cLeafBrushNode_s>(destinationLeafBrushNodeCount) : nullptr;
        for (auto i = 0u; i < leafBrushNodeCount; i++)
        {
            const auto& source = cm.leafbrushNodes[i];
            auto& destination = clipMap->leafbrushNodes[i];
            destination.axis = source.axis;
            destination.leafBrushCount = source.leafBrushCount;
            destination.contents = source.contents;
            if (source.leafBrushCount > 0)
            {
                const auto* brushes = source.data.leaf.brushes;
                if (Inside(brushes, cm.leafbrushes, cm.numLeafBrushes, static_cast<std::size_t>(source.leafBrushCount)))
                    destination.data.leaf.brushes = clipMap->leafbrushes + (brushes - cm.leafbrushes);
                else
                    destination.data.leaf.brushes = separateCopies.at(brushes);
            }
            else
            {
                destination.data.children.dist = source.data.children.dist;
                destination.data.children.range = source.data.children.range;
                destination.data.children.childOffset[0] = source.data.children.childOffset[0];
                destination.data.children.childOffset[1] = source.data.children.childOffset[1];
            }
        }

        clipMap->numLeafSurfaces = cm.numLeafSurfaces;
        clipMap->leafsurfaces = cm.numLeafSurfaces ? memory.Alloc<unsigned int>(cm.numLeafSurfaces) : nullptr;
        if (cm.numLeafSurfaces)
            std::memcpy(clipMap->leafsurfaces, cm.leafsurfaces, sizeof(unsigned int) * cm.numLeafSurfaces);

        clipMap->vertCount = cm.vertCount;
        clipMap->verts = cm.vertCount ? memory.Alloc<IW4::vec3_t>(cm.vertCount) : nullptr;
        if (cm.vertCount)
            std::memcpy(clipMap->verts, cm.verts, sizeof(IW4::vec3_t) * cm.vertCount);

        clipMap->triCount = cm.triCount;
        clipMap->triIndices = cm.triCount ? memory.Alloc<std::uint16_t>(static_cast<std::size_t>(cm.triCount) * 3u) : nullptr;
        if (cm.triCount)
            std::memcpy(clipMap->triIndices, cm.triIndices, sizeof(std::uint16_t) * 3u * static_cast<std::size_t>(cm.triCount));
        const auto walkableBytes = static_cast<std::size_t>((3 * cm.triCount + 31) / 32 * 4);
        clipMap->triEdgeIsWalkable = walkableBytes && cm.triEdgeIsWalkable ? memory.Alloc<char>(walkableBytes) : nullptr;
        if (clipMap->triEdgeIsWalkable)
            std::memcpy(clipMap->triEdgeIsWalkable, cm.triEdgeIsWalkable, walkableBytes);

        clipMap->borderCount = cm.borderCount;
        clipMap->borders = cm.borderCount ? memory.Alloc<IW4::CollisionBorder>(static_cast<std::size_t>(cm.borderCount)) : nullptr;
        if (cm.borderCount)
            std::memcpy(clipMap->borders, cm.borders, sizeof(IW4::CollisionBorder) * static_cast<std::size_t>(cm.borderCount));

        clipMap->partitionCount = cm.partitionCount;
        clipMap->partitions = cm.partitionCount ? memory.Alloc<IW4::CollisionPartition>(static_cast<std::size_t>(cm.partitionCount)) : nullptr;
        for (auto i = 0; i < cm.partitionCount; i++)
        {
            const auto& source = cm.partitions[i];
            auto& destination = clipMap->partitions[i];
            destination.triCount = static_cast<char>(source.triCount);
            destination.borderCount = static_cast<char>(source.borderCount);
            destination.firstVertSegment = 0;
            destination.firstTri = source.firstTri;
            destination.borders = source.borderCount ? clipMap->borders + (source.borders - cm.borders) : nullptr;
        }

        clipMap->aabbTreeCount = cm.aabbTreeCount;
        clipMap->aabbTrees = cm.aabbTreeCount ? memory.Alloc<IW4::CollisionAabbTree>(static_cast<std::size_t>(cm.aabbTreeCount)) : nullptr;
        for (auto i = 0; i < cm.aabbTreeCount; i++)
        {
            const auto& source = cm.aabbTrees[i];
            auto& destination = clipMap->aabbTrees[i];
            std::memcpy(destination.midPoint, source.origin, sizeof(destination.midPoint));
            std::memcpy(destination.halfSize, source.halfSize, sizeof(destination.halfSize));
            destination.materialIndex = source.materialIndex;
            destination.childCount = source.childCount;
            destination.u.firstChildIndex = source.u.firstChildIndex;
        }

        clipMap->numSubModels = plan->BrushModelCount();
        clipMap->cmodels = clipMap->numSubModels ? memory.Alloc<IW4::cmodel_t>(clipMap->numSubModels) : nullptr;
        for (auto i = 0u; i < clipMap->numSubModels; i++)
        {
            if (i == carePackage)
                continue;
            const auto& source = cm.cmodels[plan->SourceModelOf(i)];
            auto& destination = clipMap->cmodels[i];
            destination.bounds = EnclosingBounds(source.mins, source.maxs);
            destination.radius = source.radius;
            ConvertLeaf(source.leaf, destination.leaf);
        }

        clipMap->numBrushes = static_cast<std::uint16_t>(cm.numBrushes + (carePackage ? 1u : 0u));
        clipMap->brushes = clipMap->numBrushes ? memory.Alloc<IW4::cbrush_array_t>(clipMap->numBrushes) : nullptr;
        clipMap->brushBounds = clipMap->numBrushes ? memory.Alloc<IW4::BoundsArray>(clipMap->numBrushes) : nullptr;
        clipMap->brushContents = clipMap->numBrushes ? memory.Alloc<int>(clipMap->numBrushes) : nullptr;
        for (auto i = 0u; i < cm.numBrushes; i++)
        {
            const auto& source = cm.brushes[i];
            auto& destination = clipMap->brushes[i];
            destination.numsides = static_cast<std::uint16_t>(source.numsides);
            destination.glassPieceIndex = 0;
            destination.sides = source.numsides ? clipMap->brushsides + (source.sides - cm.brushsides) : nullptr;

            auto adjacencyUsed = false;
            for (auto side = 0u; side < AXIAL_SIDES; side++)
                adjacencyUsed = adjacencyUsed || source.edgeCount[side & 1u][side >> 1u] != 0;
            for (auto side = 0u; side < source.numsides; side++)
                adjacencyUsed = adjacencyUsed || source.sides[side].edgeCount != 0;
            destination.baseAdjacentSide = adjacencyUsed ? clipMap->brushEdges + (source.baseAdjacentSide - cm.brushEdges) : nullptr;

            for (auto a = 0; a < 2; a++)
            {
                for (auto b = 0; b < 3; b++)
                {
                    destination.axialMaterialNum[a][b] = source.axialMaterialNum[a][b];
                    destination.firstAdjacentSideOffsets[a][b] = static_cast<char>(static_cast<std::uint8_t>(source.firstAdjacentSideOffsets[a][b]));
                    destination.edgeCount[a][b] = source.edgeCount[a][b];
                }
            }

            clipMap->brushBounds[i] = EnclosingBounds(source.mins, source.maxs);
            clipMap->brushContents[i] = source.contents;
        }

        if (carePackage)
            AddCarePackage(cm, *clipMap, *carePackage, *carePackageMaterial, leafBrushNodeCount, memory);

        const auto staticModelNodes = BuildStaticModelTree(staticModelBoxes);
        clipMap->smodelNodeCount = static_cast<std::uint16_t>(staticModelNodes.size());
        clipMap->smodelNodes = memory.Alloc<IW4::SModelAabbNode>(staticModelNodes.size());
        std::memcpy(clipMap->smodelNodes, staticModelNodes.data(), sizeof(IW4::SModelAabbNode) * staticModelNodes.size());

        if (auto error = ConvertDynamicEntities(cm, *clipMap, conversion, publicNames, *plan, registration))
            return std::unexpected(std::move(*error));

        auto mapEnts = conversion.PortDependency<IW3::AssetMapEnts, IW4::AssetMapEnts>(cm.mapEnts, registration);
        if (!mapEnts)
            return std::unexpected(std::format("its map entities could not be ported: {}", mapEnts.error()));
        clipMap->mapEnts = *mapEnts;

        clipMap->checksum = cm.checksum;

        registration.SetAsset(clipMap);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> ClipMapConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_XMODEL)
            return {WorldModelIdentity(dependencyName, PublicNamesOf(query, sourceAsset.m_name))};
        if (dependencyType == IW3::ASSET_TYPE_FX)
            return {WorldEffectIdentity(dependencyName, PublicNamesOf(query, sourceAsset.m_name))};
        if (dependencyType == IW3::ASSET_TYPE_PHYSPRESET)
            return {Isolated(PhysPresetNaming())};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
