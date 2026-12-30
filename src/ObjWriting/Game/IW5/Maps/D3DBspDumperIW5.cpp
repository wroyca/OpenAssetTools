#include "D3DBspDumperIW5.h"

#include "Dumping/ReferencedAssetName.h"
#include "Game/IW5/Maps/D3DBspCommonIW5.h"
#include "Maps/MapEntsCommon.h"
#include "Utils/Logging/Log.h"
#include "Utils/StreamUtils.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace IW5;
using namespace IW5::d3dbsp;

namespace
{
    static_assert(sizeof(cLeaf_t) == 40);
    static_assert(sizeof(CollisionBorder) == 28);
    static_assert(sizeof(CollisionAabbTree) == 32);
    static_assert(sizeof(cmodel_t) == 80);
    static_assert(sizeof(Bounds) == 24);
    static_assert(sizeof(SModelAabbNode) == 28);
    static_assert(sizeof(FxGlassInitPieceState) == 52);
    static_assert(sizeof(FxGlassGeometryData) == 4);
    static_assert(sizeof(G_GlassPiece) == 12);
    static_assert(sizeof(pathlink_s) == 12);
    static_assert(sizeof(VehicleTrackObstacle) == 12);
    static_assert(sizeof(GfxWorldVertex) == 44);
    static_assert(sizeof(GfxLightGridEntry) == 4);
    static_assert(sizeof(GfxLightGridColors) == 168);
    static_assert(sizeof(GfxLightRegionAxis) == 20);
    static_assert(sizeof(GfxStaticModelInst) == 36);
    static_assert(sizeof(GfxSurfaceBounds) == 24);
    static_assert(sizeof(GfxHeroOnlyLight) == 68);
    static_assert(sizeof(ClientTriggerAabbNode) == 28);
    static_assert(sizeof(TriggerModel) == 8);
    static_assert(sizeof(TriggerHull) == 32);
    static_assert(sizeof(TriggerSlab) == 20);

    class StringTable
    {
    public:
        [[nodiscard]] uint32_t AddExact(const std::string& value)
        {
            const auto existing = m_offsets.find(value);
            if (existing != m_offsets.end())
                return existing->second;

            const auto offset = static_cast<uint32_t>(m_data.size());
            m_data.insert(m_data.end(), reinterpret_cast<const std::byte*>(value.data()), reinterpret_cast<const std::byte*>(value.data()) + value.size());
            m_data.emplace_back(std::byte{0});
            m_offsets.emplace(value, offset);

            return offset;
        }

        [[nodiscard]] uint32_t AddOptional(const char* value)
        {
            if (!value || !value[0])
                return NO_STRING;

            return AddExact(value);
        }

        [[nodiscard]] uint32_t AddReference(const char* assetName)
        {
            return AddOptional(dumping::ReferencedAssetName(assetName));
        }

        std::vector<std::byte> m_data;

    private:
        std::unordered_map<std::string, uint32_t> m_offsets;
    };

    template<typename T> [[nodiscard]] int32_t IndexInto(const T* pointer, const T* arrayBase)
    {
        if (!pointer || !arrayBase)
            return NO_INDEX;

        const auto distance = reinterpret_cast<std::intptr_t>(pointer) - reinterpret_cast<std::intptr_t>(arrayBase);
        if (distance % static_cast<std::intptr_t>(sizeof(T)) != 0)
            return NO_INDEX;

        return static_cast<int32_t>(distance / static_cast<std::intptr_t>(sizeof(T)));
    }

    [[nodiscard]] size_t Positive(const int value)
    {
        return value > 0 ? static_cast<size_t>(value) : 0uz;
    }

    [[nodiscard]] unsigned char PlaneTypeForNormal(const float (&normal)[3])
    {
        for (auto axis = 0; axis < 3; axis++)
        {
            if (normal[axis] == 1.0f)
                return static_cast<unsigned char>(axis);
        }

        return 3;
    }

    [[nodiscard]] DiskBounds ToDisk(const Bounds& bounds)
    {
        DiskBounds out{};
        std::memcpy(out.midPoint, bounds.midPoint.v, sizeof(out.midPoint));
        std::memcpy(out.halfSize, bounds.halfSize.v, sizeof(out.halfSize));
        return out;
    }

    class BspWriter
    {
    public:
        explicit BspWriter(const Zone& zone)
            : m_zone(zone)
        {
        }

        void Add(const LumpType id, std::vector<std::byte>&& data)
        {
            if (!data.empty())
                m_lumps.emplace_back(id, std::move(data));
        }

        template<typename T> void AddRecords(const LumpType id, const std::vector<T>& records)
        {
            AddArray(id, records.data(), records.size());
        }

        template<typename T> void AddArray(const LumpType id, const T* data, const size_t count)
        {
            if (!data || count == 0uz)
                return;

            const auto* bytes = reinterpret_cast<const std::byte*>(data);
            Add(id, std::vector(bytes, bytes + count * sizeof(T)));
        }

        template<typename T> void AddRecord(const LumpType id, const T& record)
        {
            AddArray(id, &record, 1uz);
        }

        void AddPlanes(const LumpType planesId, const LumpType typesId, const cplane_s* planes, const size_t count)
        {
            if (!planes)
                return;

            std::vector<DiskPlane> records(count);
            std::vector<unsigned char> types(count);
            auto derivable = true;
            for (auto i = 0uz; i < count; i++)
            {
                std::memcpy(records[i].normal, planes[i].normal, sizeof(records[i].normal));
                records[i].dist = planes[i].dist;
                types[i] = planes[i].type;
                derivable = derivable && PlaneTypeForNormal(planes[i].normal) == planes[i].type;
            }

            AddRecords(planesId, records);
            if (!derivable)
                AddRecords(typesId, types);
        }

        bool AddClipInfo(const ClipInfo& info, const char* ownerName)
        {
            const auto materialCount = info.materials ? info.numMaterials : 0u;
            std::vector<DiskMaterial> materials(materialCount);
            for (auto i = 0u; i < materialCount; i++)
            {
                const auto* name = info.materials[i].name;
                if (name && std::strlen(name) >= sizeof(materials[i].name))
                {
                    con::error("Clip material name \"{}\" of {} does not fit a d3dbsp material", name, ownerName);
                    return false;
                }

                if (name)
                    std::strcpy(materials[i].name, name);
                materials[i].surfaceFlags = info.materials[i].surfaceFlags;
                materials[i].contents = info.materials[i].contents;
            }
            AddRecords(LumpType::LUMP_MATERIALS, materials);

            AddPlanes(LumpType::LUMP_PLANES, LumpType::LUMP_PLANE_TYPES, info.planes, Positive(info.planeCount));

            const auto brushSideCount = info.brushsides ? info.numBrushSides : 0u;
            std::vector<DiskBrushSide> brushSides(brushSideCount);
            for (auto i = 0u; i < brushSideCount; i++)
            {
                const auto& side = info.brushsides[i];
                brushSides[i].plane = IndexInto(side.plane, info.planes);
                brushSides[i].materialNum = side.materialNum;
                brushSides[i].firstAdjacentSideOffset = side.firstAdjacentSideOffset;
                brushSides[i].edgeCount = side.edgeCount;
            }
            AddRecords(LumpType::LUMP_CLIP_BRUSHSIDES, brushSides);

            AddArray(LumpType::LUMP_CLIP_BRUSHEDGES, info.brushEdges, info.numBrushEdges);

            const auto leafBrushNodeCount = info.leafbrushNodes ? info.leafbrushNodesCount : 0u;
            std::vector<DiskLeafBrushNode> leafBrushNodes(leafBrushNodeCount);
            std::vector<LeafBrush> leafBrushNodeBrushes;
            for (auto i = 0u; i < leafBrushNodeCount; i++)
            {
                const auto& node = info.leafbrushNodes[i];
                auto& record = leafBrushNodes[i];
                record.axis = node.axis;
                record.leafBrushCount = node.leafBrushCount;
                record.contents = node.contents;

                if (node.leafBrushCount <= 0)
                {
                    record.kind = LeafBrushNodeKind::CHILDREN;
                    std::memcpy(&record.first, &node.data.children.dist, sizeof(record.first));
                    std::memcpy(&record.second, &node.data.children.range, sizeof(record.second));
                    record.childOffset[0] = node.data.children.childOffset[0];
                    record.childOffset[1] = node.data.children.childOffset[1];
                    continue;
                }

                const auto count = static_cast<unsigned>(node.leafBrushCount);
                const auto index = IndexInto(node.data.leaf.brushes, info.leafbrushes);
                if (index >= 0 && static_cast<unsigned>(index) + count <= info.numLeafBrushes)
                {
                    record.kind = LeafBrushNodeKind::LEAF_BRUSHES;
                    record.first = static_cast<uint32_t>(index);
                }
                else if (node.data.leaf.brushes)
                {
                    record.kind = LeafBrushNodeKind::OWN_BRUSHES;
                    record.first = static_cast<uint32_t>(leafBrushNodeBrushes.size());
                    leafBrushNodeBrushes.insert(leafBrushNodeBrushes.end(), node.data.leaf.brushes, node.data.leaf.brushes + count);
                }
                else
                {
                    record.kind = LeafBrushNodeKind::NO_BRUSHES;
                }
            }
            AddRecords(LumpType::LUMP_CLIP_LEAFBRUSH_NODES, leafBrushNodes);
            AddRecords(LumpType::LUMP_CLIP_LEAFBRUSH_NODE_BRUSHES, leafBrushNodeBrushes);

            AddArray(LumpType::LUMP_CLIP_LEAFBRUSHES, info.leafbrushes, info.numLeafBrushes);

            const auto brushCount = info.brushes ? info.numBrushes : 0u;
            std::vector<DiskBrush> brushes(brushCount);
            for (auto i = 0u; i < brushCount; i++)
            {
                const auto& brush = info.brushes[i];
                auto& record = brushes[i];
                record.numsides = brush.numsides;
                record.glassPieceIndex = brush.glassPieceIndex;
                record.firstSide = IndexInto(brush.sides, info.brushsides);
                record.baseAdjacentSide = IndexInto(brush.baseAdjacentSide, info.brushEdges);
                std::memcpy(record.axialMaterialNum, brush.axialMaterialNum, sizeof(record.axialMaterialNum));
                std::memcpy(record.firstAdjacentSideOffsets, brush.firstAdjacentSideOffsets, sizeof(record.firstAdjacentSideOffsets));
                std::memcpy(record.edgeCount, brush.edgeCount, sizeof(record.edgeCount));
            }
            AddRecords(LumpType::LUMP_CLIP_BRUSHES, brushes);
            AddArray(LumpType::LUMP_CLIP_BRUSH_BOUNDS, static_cast<const Bounds*>(info.brushBounds), info.brushBounds ? info.numBrushes : 0u);
            AddArray(LumpType::LUMP_CLIP_BRUSH_CONTENTS, info.brushContents, info.numBrushes);

            return true;
        }

        [[nodiscard]] static bool SubModelToDisk(const cmodel_t& model, const ClipInfo* info, DiskSubModel& record, const char* ownerName)
        {
            if (model.info && model.info != info)
            {
                con::error("A submodel of {} has clip info of its own", ownerName);
                return false;
            }

            record.bounds = ToDisk(model.bounds);
            record.radius = model.radius;
            record.hasInfo = model.info ? 1u : 0u;
            record.firstCollAabbIndex = model.leaf.firstCollAabbIndex;
            record.collAabbCount = model.leaf.collAabbCount;
            record.brushContents = model.leaf.brushContents;
            record.terrainContents = model.leaf.terrainContents;
            record.leafBounds = ToDisk(model.leaf.bounds);
            record.leafBrushNode = model.leaf.leafBrushNode;

            return true;
        }

        void AddTriggers(const MapTriggers& trigger, const LumpType modelsId, const LumpType hullsId, const LumpType slabsId)
        {
            AddArray(modelsId, trigger.models, trigger.count);
            AddArray(hullsId, trigger.hulls, trigger.hullCount);
            AddArray(slabsId, trigger.slabs, trigger.slabCount);
        }

        bool AddClipMap(const clipMap_t& clipMap)
        {
            const auto stageTriggerShared = clipMap.mapEnts && std::memcmp(&clipMap.stageTrigger, &clipMap.mapEnts->trigger, sizeof(MapTriggers)) == 0;
            if (clipMap.pInfo && std::memcmp(clipMap.pInfo, &clipMap.info, sizeof(ClipInfo)) != 0)
            {
                con::error("The clip info pointer of {} differs from its clip info", clipMap.name);
                return false;
            }

            DiskClipHeader header{};
            header.isInUse = clipMap.isInUse;
            header.checksum = clipMap.checksum;
            header.mapEnts = clipMap.mapEnts ? m_strings.AddReference(clipMap.mapEnts->name) : NO_STRING;
            header.triCount = clipMap.triCount;
            header.hasPInfo = clipMap.pInfo ? 1u : 0u;
            header.stageTriggerShared = stageTriggerShared ? 1u : 0u;
            std::memcpy(header.padding, clipMap.padding, sizeof(header.padding));
            AddRecord(LumpType::LUMP_CLIP_HEADER, header);

            if (!AddClipInfo(clipMap.info, clipMap.name))
                return false;

            const auto staticModelCount = clipMap.staticModelList ? clipMap.numStaticModels : 0u;
            std::vector<DiskStaticModel> staticModels(staticModelCount);
            for (auto i = 0u; i < staticModelCount; i++)
            {
                const auto& model = clipMap.staticModelList[i];
                auto& record = staticModels[i];
                record.xmodel = model.xmodel ? m_strings.AddReference(model.xmodel->name) : NO_STRING;
                std::memcpy(record.origin, model.origin, sizeof(record.origin));
                std::memcpy(record.invScaledAxis, model.invScaledAxis, sizeof(record.invScaledAxis));
                record.absBounds = ToDisk(model.absBounds);
            }
            AddRecords(LumpType::LUMP_CLIP_STATIC_MODELS, staticModels);

            const auto nodeCount = clipMap.nodes ? clipMap.numNodes : 0u;
            std::vector<DiskNode> nodes(nodeCount);
            for (auto i = 0u; i < nodeCount; i++)
            {
                nodes[i].plane = IndexInto(clipMap.nodes[i].plane, clipMap.info.planes);
                nodes[i].children[0] = clipMap.nodes[i].children[0];
                nodes[i].children[1] = clipMap.nodes[i].children[1];
            }
            AddRecords(LumpType::LUMP_CLIP_NODES, nodes);

            AddArray(LumpType::LUMP_CLIP_LEAFS, clipMap.leafs, clipMap.numLeafs);

            AddArray(LumpType::LUMP_COLLISIONVERTS, clipMap.verts, clipMap.vertCount);
            AddArray(LumpType::LUMP_COLLISIONTRIS, clipMap.triIndices, Positive(clipMap.triCount) * 3uz);
            AddArray(LumpType::LUMP_COLLISION_EDGE_WALKABLE, clipMap.triEdgeIsWalkable, Positive((3 * clipMap.triCount + 31) / 32) * 4uz);
            AddArray(LumpType::LUMP_COLLISIONBORDERS, clipMap.borders, Positive(clipMap.borderCount));

            const auto partitionCount = clipMap.partitions ? Positive(clipMap.partitionCount) : 0uz;
            std::vector<DiskPartition> partitions(partitionCount);
            for (auto i = 0uz; i < partitionCount; i++)
            {
                const auto& partition = clipMap.partitions[i];
                const auto firstBorder = IndexInto(partition.borders, clipMap.borders);
                partitions[i].triCount = partition.triCount;
                partitions[i].borderCount = partition.borderCount;
                partitions[i].firstVertSegment = partition.firstVertSegment;
                partitions[i].firstTri = partition.firstTri;
                partitions[i].firstBorder = partition.borders && firstBorder <= clipMap.borderCount ? firstBorder : NO_INDEX;
            }
            AddRecords(LumpType::LUMP_CLIP_PARTITIONS, partitions);

            AddArray(LumpType::LUMP_CLIP_AABB_TREES, clipMap.aabbTrees, Positive(clipMap.aabbTreeCount));

            const auto subModelCount = clipMap.cmodels ? clipMap.numSubModels : 0u;
            std::vector<DiskSubModel> subModels(subModelCount);
            for (auto i = 0u; i < subModelCount; i++)
            {
                if (!SubModelToDisk(clipMap.cmodels[i], clipMap.pInfo, subModels[i], clipMap.name))
                    return false;
            }
            AddRecords(LumpType::LUMP_CLIP_SUBMODELS, subModels);

            AddArray(LumpType::LUMP_CLIP_SMODEL_NODES, clipMap.smodelNodes, clipMap.smodelNodeCount);

            const auto stageCount = clipMap.stages ? clipMap.stageCount : 0u;
            std::vector<DiskStage> stages(stageCount);
            for (auto i = 0u; i < stageCount; i++)
            {
                const auto& stage = clipMap.stages[i];
                stages[i].name = m_strings.AddOptional(stage.name);
                std::memcpy(stages[i].origin, stage.origin, sizeof(stages[i].origin));
                stages[i].triggerIndex = stage.triggerIndex;
                stages[i].sunPrimaryLightIndex = stage.sunPrimaryLightIndex;
            }
            AddRecords(LumpType::LUMP_CLIP_STAGES, stages);

            if (!stageTriggerShared)
                AddTriggers(clipMap.stageTrigger, LumpType::LUMP_STAGE_TRIGGER_MODELS, LumpType::LUMP_STAGE_TRIGGER_HULLS, LumpType::LUMP_STAGE_TRIGGER_SLABS);

            std::vector<DiskDynEntity> dynEntities;
            std::vector<DynEntityHingeDef> hinges;
            std::vector<const DynEntityHingeDef*> hingeOwners;
            for (auto list = 0u; list < std::extent_v<decltype(clipMap.dynEntDefList)>; list++)
            {
                if (!clipMap.dynEntDefList[list])
                    continue;

                for (auto i = 0u; i < clipMap.dynEntCount[list]; i++)
                {
                    const auto& def = clipMap.dynEntDefList[list][i];
                    auto& record = dynEntities.emplace_back();
                    record.list = list;
                    record.type = static_cast<int32_t>(def.type);
                    std::memcpy(record.quat, def.pose.quat, sizeof(record.quat));
                    std::memcpy(record.origin, def.pose.origin, sizeof(record.origin));
                    record.xModel = def.xModel ? m_strings.AddReference(def.xModel->name) : NO_STRING;
                    record.brushModel = def.brushModel;
                    record.physicsBrushModel = def.physicsBrushModel;
                    record.destroyFx = def.destroyFx ? m_strings.AddReference(def.destroyFx->name) : NO_STRING;
                    record.physPreset = def.physPreset ? m_strings.AddReference(def.physPreset->name) : NO_STRING;
                    record.health = def.health;
                    record.hinge = NO_INDEX;
                    if (def.hinge)
                    {
                        const auto existing = std::ranges::find(hingeOwners, def.hinge);
                        record.hinge = static_cast<int32_t>(existing - hingeOwners.begin());
                        if (existing == hingeOwners.end())
                        {
                            hingeOwners.emplace_back(def.hinge);
                            hinges.emplace_back(*def.hinge);
                        }
                    }
                    std::memcpy(record.centerOfMass, def.mass.centerOfMass, sizeof(record.centerOfMass));
                    std::memcpy(record.momentsOfInertia, def.mass.momentsOfInertia, sizeof(record.momentsOfInertia));
                    std::memcpy(record.productsOfInertia, def.mass.productsOfInertia, sizeof(record.productsOfInertia));
                    record.contents = def.contents;
                }
            }
            AddRecords(LumpType::LUMP_CLIP_DYN_ENTS, dynEntities);
            AddRecords(LumpType::LUMP_CLIP_DYN_ENT_HINGES, hinges);

            return true;
        }

        void AddComWorld(const ComWorld& comWorld)
        {
            AddRecord(LumpType::LUMP_COM_HEADER, DiskComHeader{.isInUse = comWorld.isInUse});

            const auto lightCount = comWorld.primaryLights ? comWorld.primaryLightCount : 0u;
            std::vector<DiskPrimaryLight> lights(lightCount);
            for (auto i = 0u; i < lightCount; i++)
            {
                const auto& light = comWorld.primaryLights[i];
                auto& record = lights[i];
                record.type = light.type;
                record.canUseShadowMap = light.canUseShadowMap;
                record.exponent = light.exponent;
                record.unused = light.unused;
                std::memcpy(record.color, light.color, sizeof(record.color));
                std::memcpy(record.dir, light.dir, sizeof(record.dir));
                std::memcpy(record.up, light.up, sizeof(record.up));
                std::memcpy(record.origin, light.origin, sizeof(record.origin));
                record.radius = light.radius;
                record.cosHalfFovOuter = light.cosHalfFovOuter;
                record.cosHalfFovInner = light.cosHalfFovInner;
                record.cosHalfFovExpanded = light.cosHalfFovExpanded;
                record.rotationLimit = light.rotationLimit;
                record.translationLimit = light.translationLimit;
                record.defName = m_strings.AddOptional(light.defName);
            }
            AddRecords(LumpType::LUMP_COM_PRIMARY_LIGHTS, lights);
        }

        void AddFxWorld(const FxWorld& fxWorld)
        {
            const auto& glass = fxWorld.glassSys;

            AddRecord(LumpType::LUMP_GLASS_SYSTEM,
                      DiskGlassSystem{
                          .time = glass.time,
                          .prevTime = glass.prevTime,
                          .pieceLimit = glass.pieceLimit,
                          .pieceWordCount = glass.pieceWordCount,
                          .cellCount = glass.cellCount,
                          .activePieceCount = glass.activePieceCount,
                          .firstFreePiece = glass.firstFreePiece,
                          .geoDataLimit = glass.geoDataLimit,
                          .geoDataCount = glass.geoDataCount,
                          .needToCompactData = glass.needToCompactData ? 1u : 0u,
                          .initCount = glass.initCount,
                          .effectChanceAccum = glass.effectChanceAccum,
                          .lastPieceDeletionTime = glass.lastPieceDeletionTime,
                      });

            const auto defCount = glass.defs ? glass.defCount : 0u;
            std::vector<DiskGlassDef> defs(defCount);
            for (auto i = 0u; i < defCount; i++)
            {
                const auto& def = glass.defs[i];
                auto& record = defs[i];
                record.halfThickness = def.halfThickness;
                std::memcpy(record.texVecs, def.texVecs, sizeof(record.texVecs));
                record.color = def.color.packed;
                record.material = def.material ? m_strings.AddReference(def.material->info.name) : NO_STRING;
                record.materialShattered = def.materialShattered ? m_strings.AddReference(def.materialShattered->info.name) : NO_STRING;
                record.physPreset = def.physPreset ? m_strings.AddReference(def.physPreset->name) : NO_STRING;
            }
            AddRecords(LumpType::LUMP_GLASS_DEFS, defs);

            AddArray(LumpType::LUMP_GLASS_INIT_PIECES, glass.initPieceStates, glass.initPieceCount);
            AddArray(LumpType::LUMP_GLASS_LIGHTING_HANDLES, glass.lightingHandles, glass.initPieceCount);
            AddArray(LumpType::LUMP_GLASS_INIT_GEO_DATA, glass.initGeoData, glass.initGeoDataCount);
        }

        void AddGlassData(const G_GlassData& glass)
        {
            DiskGlassData data{};
            data.damageToWeaken = glass.damageToWeaken;
            data.damageToDestroy = glass.damageToDestroy;
            std::memcpy(data.pad, glass.pad, sizeof(data.pad));
            AddRecord(LumpType::LUMP_GAME_GLASS_DATA, data);

            AddArray(LumpType::LUMP_GAME_GLASS_PIECES, glass.glassPieces, glass.pieceCount);

            const auto nameCount = glass.glassNames ? glass.glassNameCount : 0u;
            std::vector<DiskGlassName> names(nameCount);
            std::vector<uint16_t> pieceIndices;
            for (auto i = 0u; i < nameCount; i++)
            {
                const auto& name = glass.glassNames[i];
                auto& record = names[i];
                record.nameStr = m_strings.AddOptional(name.nameStr);
                record.name = name.name;
                record.pieceCount = name.pieceIndices ? name.pieceCount : 0u;
                record.firstPieceIndex = static_cast<uint32_t>(pieceIndices.size());
                if (name.pieceIndices)
                    pieceIndices.insert(pieceIndices.end(), name.pieceIndices, name.pieceIndices + name.pieceCount);
            }
            AddRecords(LumpType::LUMP_GAME_GLASS_NAMES, names);
            AddRecords(LumpType::LUMP_GAME_GLASS_NAME_PIECES, pieceIndices);
        }

        [[nodiscard]] uint32_t ScriptStringName(const ScriptString value)
        {
            if (value == 0)
                return NO_STRING;

            return m_strings.AddExact(m_zone.m_script_strings[value]);
        }

        void AddPathData(const PathData& path)
        {
            AddRecord(LumpType::LUMP_PATH_HEADER,
                      DiskPathHeader{
                          .chainNodeCount = path.chainNodeCount,
                          .visBytes = path.visBytes,
                          .nodeTreeCount = path.nodeTreeCount,
                      });

            const auto nodeCount = path.nodes ? path.nodeCount : 0u;
            std::vector<DiskPathNode> nodes(nodeCount);
            std::vector<pathlink_s> links;
            for (auto i = 0u; i < nodeCount; i++)
            {
                const auto& c = path.nodes[i].constant;
                const auto& d = path.nodes[i].dynamic;
                auto& record = nodes[i];

                record.type = static_cast<int32_t>(c.type);
                record.spawnflags = c.spawnflags;
                record.targetname = ScriptStringName(c.targetname);
                record.script_linkName = ScriptStringName(c.script_linkName);
                record.script_noteworthy = ScriptStringName(c.script_noteworthy);
                record.target = ScriptStringName(c.target);
                record.animscript = ScriptStringName(c.animscript);
                record.animscriptfunc = c.animscriptfunc;
                std::memcpy(record.vOrigin, c.vOrigin, sizeof(record.vOrigin));
                record.fAngle = c.fAngle;
                std::memcpy(record.forward, c.forward, sizeof(record.forward));
                std::memcpy(&record.minUseDistSq, &c.minUseDistSq, sizeof(record.minUseDistSq));
                record.error = static_cast<int32_t>(c.error);
                record.wOverlapNode[0] = c.wOverlapNode[0];
                record.wOverlapNode[1] = c.wOverlapNode[1];
                record.firstLink = static_cast<uint32_t>(links.size());
                record.linkCount = c.Links ? c.totalLinkCount : 0u;
                if (c.Links)
                    links.insert(links.end(), c.Links, c.Links + c.totalLinkCount);

                record.iFreeTime = d.iFreeTime;
                std::memcpy(record.iValidTime, d.iValidTime, sizeof(record.iValidTime));
                std::memcpy(record.dangerousNodeTime, d.dangerousNodeTime, sizeof(record.dangerousNodeTime));
                record.inPlayerLOSTime = d.inPlayerLOSTime;
                record.wLinkCount = d.wLinkCount;
                record.wOverlapCount = d.wOverlapCount;
                record.turretEntNumber = d.turretEntNumber;
                record.userCount = d.userCount;
                record.hasBadPlaceLink = d.hasBadPlaceLink ? 1u : 0u;
            }
            AddRecords(LumpType::LUMP_PATH_NODES, nodes);
            AddRecords(LumpType::LUMP_PATH_LINKS, links);

            AddArray(LumpType::LUMP_PATH_CHAIN_NODE_FOR_NODE, path.chainNodeForNode, path.nodeCount);
            AddArray(LumpType::LUMP_PATH_NODE_FOR_CHAIN_NODE, path.nodeForChainNode, path.nodeCount);
            AddArray(LumpType::LUMP_PATH_VIS, path.pathVis, Positive(path.visBytes));

            const auto treeCount = path.nodeTree ? Positive(path.nodeTreeCount) : 0uz;
            std::vector<DiskPathNodeTree> trees(treeCount);
            std::vector<uint16_t> treeNodes;
            for (auto i = 0uz; i < treeCount; i++)
                WriteNodeTree(path.nodeTree[i], path, i, trees, treeNodes);
            AddRecords(LumpType::LUMP_PATH_NODE_TREES, trees);
            AddRecords(LumpType::LUMP_PATH_NODE_TREE_NODES, treeNodes);
        }

        static void WriteNodeTree(
            const pathnode_tree_t& tree, const PathData& path, const size_t recordIndex, std::vector<DiskPathNodeTree>& trees, std::vector<uint16_t>& treeNodes)
        {
            DiskPathNodeTree record{};
            record.axis = tree.axis;
            record.dist = tree.dist;

            if (tree.axis >= 0)
            {
                int32_t children[2];
                for (auto i = 0u; i < 2u; i++)
                {
                    const auto* child = tree.u.child[i];
                    if (!child)
                        children[i] = NO_INDEX;
                    else if (path.nodeTree && child >= path.nodeTree && child < path.nodeTree + path.nodeTreeCount)
                        children[i] = static_cast<int32_t>(child - path.nodeTree);
                    else
                    {
                        children[i] = static_cast<int32_t>(trees.size());
                        trees.emplace_back();
                        WriteNodeTree(*child, path, trees.size() - 1uz, trees, treeNodes);
                    }
                }

                record.first = children[0];
                record.second = children[1];
            }
            else
            {
                record.first = tree.u.s.nodes ? tree.u.s.nodeCount : 0;
                record.second = static_cast<int32_t>(treeNodes.size());
                if (tree.u.s.nodes && tree.u.s.nodeCount > 0)
                    treeNodes.insert(treeNodes.end(), tree.u.s.nodes, tree.u.s.nodes + tree.u.s.nodeCount);
            }

            trees[recordIndex] = record;
        }

        void AddVehicleTrack(const VehicleTrack& track)
        {
            const auto segmentCount = track.segments ? track.segmentCount : 0u;
            std::vector<DiskVehicleSegment> segments(segmentCount);
            std::vector<DiskVehicleSector> sectors;
            std::vector<VehicleTrackObstacle> obstacles;
            std::vector<int32_t> branches;

            const auto addBranches = [&track, &branches](VehicleTrackSegment** segmentBranches, const unsigned count)
            {
                if (!segmentBranches)
                    return 0u;

                for (auto i = 0u; i < count; i++)
                    branches.emplace_back(segmentBranches[i] ? static_cast<int32_t>(segmentBranches[i] - track.segments) : NO_INDEX);

                return count;
            };

            for (auto i = 0u; i < segmentCount; i++)
            {
                const auto& segment = track.segments[i];
                auto& record = segments[i];

                record.targetName = m_strings.AddOptional(segment.targetName);
                record.firstSector = static_cast<uint32_t>(sectors.size());
                record.sectorCount = segment.sectors ? segment.sectorCount : 0u;
                for (auto sectorIndex = 0u; sectorIndex < record.sectorCount; sectorIndex++)
                {
                    const auto& sector = segment.sectors[sectorIndex];
                    auto& sectorRecord = sectors.emplace_back();
                    std::memcpy(sectorRecord.startEdgeDir, sector.startEdgeDir, sizeof(sectorRecord.startEdgeDir));
                    sectorRecord.startEdgeDist = sector.startEdgeDist;
                    std::memcpy(sectorRecord.leftEdgeDir, sector.leftEdgeDir, sizeof(sectorRecord.leftEdgeDir));
                    sectorRecord.leftEdgeDist = sector.leftEdgeDist;
                    std::memcpy(sectorRecord.rightEdgeDir, sector.rightEdgeDir, sizeof(sectorRecord.rightEdgeDir));
                    sectorRecord.rightEdgeDist = sector.rightEdgeDist;
                    sectorRecord.sectorLength = sector.sectorLength;
                    sectorRecord.sectorWidth = sector.sectorWidth;
                    sectorRecord.totalPriorLength = sector.totalPriorLength;
                    sectorRecord.totalFollowingLength = sector.totalFollowingLength;
                    sectorRecord.firstObstacle = static_cast<uint32_t>(obstacles.size());
                    sectorRecord.obstacleCount = sector.obstacles ? sector.obstacleCount : 0u;
                    if (sector.obstacles)
                        obstacles.insert(obstacles.end(), sector.obstacles, sector.obstacles + sector.obstacleCount);
                }

                record.firstNextBranch = static_cast<uint32_t>(branches.size());
                record.nextBranchCount = addBranches(segment.nextBranches, segment.nextBranchesCount);
                record.firstPrevBranch = static_cast<uint32_t>(branches.size());
                record.prevBranchCount = addBranches(segment.prevBranches, segment.prevBranchesCount);
                std::memcpy(record.endEdgeDir, segment.endEdgeDir, sizeof(record.endEdgeDir));
                record.endEdgeDist = segment.endEdgeDist;
                record.totalLength = segment.totalLength;
            }

            AddRecords(LumpType::LUMP_VEHICLE_SEGMENTS, segments);
            AddRecords(LumpType::LUMP_VEHICLE_SECTORS, sectors);
            AddRecords(LumpType::LUMP_VEHICLE_OBSTACLES, obstacles);
            AddRecords(LumpType::LUMP_VEHICLE_BRANCHES, branches);
        }

        void AddGameWorld(const GlassWorld* glassWorld, const PathData* path, const VehicleTrack* track)
        {
            AddRecord(LumpType::LUMP_GAME_HEADER,
                      DiskGameHeader{
                          .hasGlassWorld = glassWorld ? 1u : 0u,
                          .hasGlassData = glassWorld && glassWorld->g_glassData ? 1u : 0u,
                          .hasPathData = path ? 1u : 0u,
                          .hasVehicleTrack = track ? 1u : 0u,
                      });

            if (glassWorld && glassWorld->g_glassData)
                AddGlassData(*glassWorld->g_glassData);
            if (path)
                AddPathData(*path);
            if (track)
                AddVehicleTrack(*track);
        }

        [[nodiscard]] uint32_t ImageName(const GfxImage* image)
        {
            return image ? m_strings.AddReference(image->name) : NO_STRING;
        }

        [[nodiscard]] uint32_t MaterialName(const Material* material)
        {
            return material ? m_strings.AddReference(material->info.name) : NO_STRING;
        }

        void AddGfxWorld(const GfxWorld& world, const clipMap_t* clipMap)
        {
            DiskGfxHeader header{};
            header.baseName = m_strings.AddOptional(world.baseName);
            header.checksum = world.checksum;
            header.mapVtxChecksum = world.mapVtxChecksum;
            header.bounds = ToDisk(world.bounds);
            header.fogTypesAllowed = world.fogTypesAllowed;
            header.sortKeyLitDecal = world.sortKeyLitDecal;
            header.sortKeyEffectDecal = world.sortKeyEffectDecal;
            header.sortKeyEffectAuto = world.sortKeyEffectAuto;
            header.sortKeyDistortion = world.sortKeyDistortion;
            header.primaryLightCount = world.primaryLightCount;
            header.lastSunPrimaryLightIndex = world.lastSunPrimaryLightIndex;
            header.cellCount = world.dpvsPlanes.cellCount;
            std::memcpy(header.outdoorLookupMatrix, world.outdoorLookupMatrix, sizeof(header.outdoorLookupMatrix));
            header.lightmapOverridePrimary = ImageName(world.draw.lightmapOverridePrimary);
            header.lightmapOverrideSecondary = ImageName(world.draw.lightmapOverrideSecondary);
            std::memcpy(header.dynEntClientWordCount, world.dpvsDyn.dynEntClientWordCount, sizeof(header.dynEntClientWordCount));
            std::memcpy(header.dynEntClientCount, world.dpvsDyn.dynEntClientCount, sizeof(header.dynEntClientCount));
            header.lightGridHasLightRegions = world.lightGrid.hasLightRegions ? 1u : 0u;
            header.lightGridUseSkyForLowZ = world.lightGrid.useSkyForLowZ ? 1u : 0u;
            header.lightGridLastSunPrimaryLightIndex = world.lightGrid.lastSunPrimaryLightIndex;

            const auto& dpvs = world.dpvs;
            header.smodelCount = dpvs.smodelCount;
            header.staticSurfaceCount = dpvs.staticSurfaceCount;
            header.staticSurfaceCountNoDecal = dpvs.staticSurfaceCountNoDecal;
            header.litOpaqueSurfsBegin = dpvs.litOpaqueSurfsBegin;
            header.litOpaqueSurfsEnd = dpvs.litOpaqueSurfsEnd;
            header.litTransSurfsBegin = dpvs.litTransSurfsBegin;
            header.litTransSurfsEnd = dpvs.litTransSurfsEnd;
            header.shadowCasterSurfsBegin = dpvs.shadowCasterSurfsBegin;
            header.shadowCasterSurfsEnd = dpvs.shadowCasterSurfsEnd;
            header.emissiveSurfsBegin = dpvs.emissiveSurfsBegin;
            header.emissiveSurfsEnd = dpvs.emissiveSurfsEnd;
            header.smodelVisDataCount = dpvs.smodelVisDataCount;
            header.surfaceVisDataCount = dpvs.surfaceVisDataCount;

            AddSkies(world);

            const auto planeCount = world.dpvsPlanes.planes ? Positive(world.planeCount) : 0uz;
            const auto sharesClipPlanes =
                clipMap && clipMap->info.planes && Positive(clipMap->info.planeCount) == planeCount
                && (planeCount == 0uz || std::memcmp(clipMap->info.planes, world.dpvsPlanes.planes, planeCount * sizeof(cplane_s)) == 0);
            if (!sharesClipPlanes)
                AddPlanes(LumpType::LUMP_DPVS_PLANES, LumpType::LUMP_DPVS_PLANE_TYPES, world.dpvsPlanes.planes, planeCount);
            AddArray(LumpType::LUMP_GFX_DPVS_NODES, world.dpvsPlanes.nodes, Positive(world.nodeCount));

            AddCells(world);
            AddDraw(world.draw);
            AddLightGrid(world.lightGrid);

            const auto modelCount = world.models ? Positive(world.modelCount) : 0uz;
            std::vector<DiskBrushModel> models(modelCount);
            for (auto i = 0uz; i < modelCount; i++)
            {
                const auto& model = world.models[i];
                models[i].bounds = ToDisk(model.bounds);
                models[i].radius = model.radius;
                models[i].surfaceCount = model.surfaceCount;
                models[i].startSurfIndex = model.startSurfIndex;
                models[i].surfaceCountNoDecal = model.surfaceCountNoDecal;
            }
            AddRecords(LumpType::LUMP_GFX_MODELS, models);

            const auto materialMemoryCount = world.materialMemory ? Positive(world.materialMemoryCount) : 0uz;
            std::vector<DiskMaterialMemory> materialMemory(materialMemoryCount);
            for (auto i = 0uz; i < materialMemoryCount; i++)
            {
                materialMemory[i].material = MaterialName(world.materialMemory[i].material);
                materialMemory[i].memory = world.materialMemory[i].memory;
            }
            AddRecords(LumpType::LUMP_GFX_MATERIAL_MEMORY, materialMemory);

            AddSun(world.sun);

            header.outdoorImage = ImageName(world.outdoorImage);

            AddShadowGeometry(world);
            AddLightRegions(world);
            AddDpvsStatic(world);

            AddArray(LumpType::LUMP_GFX_HERO_ONLY_LIGHTS, world.heroOnlyLights, world.heroOnlyLightCount);

            AddRecord(LumpType::LUMP_GFX_HEADER, header);
        }

        void AddSkies(const GfxWorld& world)
        {
            const auto skyCount = world.skies ? Positive(world.skyCount) : 0uz;
            std::vector<DiskSky> skies(skyCount);
            std::vector<int32_t> startSurfs;
            for (auto i = 0uz; i < skyCount; i++)
            {
                const auto& sky = world.skies[i];
                skies[i].firstStartSurf = static_cast<uint32_t>(startSurfs.size());
                skies[i].startSurfCount = sky.skyStartSurfs ? static_cast<uint32_t>(Positive(sky.skySurfCount)) : 0u;
                if (sky.skyStartSurfs)
                    startSurfs.insert(startSurfs.end(), sky.skyStartSurfs, sky.skyStartSurfs + Positive(sky.skySurfCount));
                skies[i].image = ImageName(sky.skyImage);
                skies[i].samplerState = sky.skySamplerState;
            }
            AddRecords(LumpType::LUMP_GFX_SKIES, skies);
            AddRecords(LumpType::LUMP_GFX_SKY_START_SURFS, startSurfs);
        }

        void AddCells(const GfxWorld& world)
        {
            const auto cellCount = Positive(world.dpvsPlanes.cellCount);
            if (cellCount == 0uz)
                return;

            std::vector<DiskCell> cells(cellCount);
            std::vector<DiskPortal> portals;
            std::vector<vec3_t> portalVerts;
            std::vector<unsigned char> probes;
            std::vector<unsigned char> probeReferences;
            std::vector<DiskAabbTree> trees;
            std::vector<StaticModelIndex> smodelIndexes;
            std::vector<std::pair<const StaticModelIndex*, unsigned>> owners;

            for (auto cellIndex = 0uz; cellIndex < cellCount; cellIndex++)
            {
                auto& record = cells[cellIndex];

                if (world.cells)
                {
                    const auto& cell = world.cells[cellIndex];
                    record.bounds = ToDisk(cell.bounds);

                    record.firstPortal = static_cast<uint32_t>(portals.size());
                    record.portalCount = cell.portals ? static_cast<uint32_t>(Positive(cell.portalCount)) : 0u;
                    for (auto portalIndex = 0u; portalIndex < record.portalCount; portalIndex++)
                    {
                        const auto& portal = cell.portals[portalIndex];
                        auto& portalRecord = portals.emplace_back();
                        std::memcpy(portalRecord.plane, portal.plane.coeffs, sizeof(portalRecord.plane));
                        portalRecord.cellIndex = portal.cellIndex;
                        portalRecord.firstVertex = static_cast<uint32_t>(portalVerts.size());
                        portalRecord.vertexCount = portal.vertices ? static_cast<unsigned char>(portal.vertexCount) : 0u;
                        if (portal.vertices)
                            portalVerts.insert(portalVerts.end(), portal.vertices, portal.vertices + portalRecord.vertexCount);
                        std::memcpy(portalRecord.hullAxis, portal.hullAxis, sizeof(portalRecord.hullAxis));
                    }

                    record.firstProbe = static_cast<uint32_t>(probes.size());
                    record.probeCount = cell.reflectionProbes ? static_cast<unsigned char>(cell.reflectionProbeCount) : 0u;
                    if (cell.reflectionProbes)
                        probes.insert(probes.end(), cell.reflectionProbes, cell.reflectionProbes + record.probeCount);

                    record.firstProbeReference = static_cast<uint32_t>(probeReferences.size());
                    record.probeReferenceCount = cell.reflectionProbeReferences ? cell.reflectionProbeReferenceCount : 0u;
                    if (cell.reflectionProbeReferences)
                        probeReferences.insert(
                            probeReferences.end(), cell.reflectionProbeReferences, cell.reflectionProbeReferences + record.probeReferenceCount);
                }

                record.firstAabbTree = static_cast<uint32_t>(trees.size());
                if (!world.aabbTrees || !world.aabbTreeCounts || !world.aabbTrees[cellIndex].aabbTree)
                    continue;

                record.aabbTreeCount = static_cast<uint32_t>(Positive(world.aabbTreeCounts[cellIndex]));
                for (auto treeIndex = 0u; treeIndex < record.aabbTreeCount; treeIndex++)
                {
                    const auto& tree = world.aabbTrees[cellIndex].aabbTree[treeIndex];
                    auto& treeRecord = trees.emplace_back();
                    treeRecord.bounds = ToDisk(tree.bounds);
                    treeRecord.childCount = tree.childCount;
                    treeRecord.surfaceCount = tree.surfaceCount;
                    treeRecord.startSurfIndex = tree.startSurfIndex;
                    treeRecord.surfaceCountNoDecal = tree.surfaceCountNoDecal;
                    treeRecord.startSurfIndexNoDecal = tree.startSurfIndexNoDecal;
                    treeRecord.smodelIndexCount = tree.smodelIndexes ? tree.smodelIndexCount : 0u;
                    treeRecord.childrenOffset = tree.childrenOffset;
                    treeRecord.smodelIndexOwner = NO_INDEX;
                    treeRecord.smodelIndexOffset = static_cast<uint32_t>(smodelIndexes.size());

                    if (!tree.smodelIndexes)
                        continue;

                    auto shared = false;
                    for (auto ownerIndex = 0uz; ownerIndex < owners.size(); ownerIndex++)
                    {
                        const auto& [ownerIndexes, ownerCount] = owners[ownerIndex];
                        if (tree.smodelIndexes < ownerIndexes || tree.smodelIndexes + tree.smodelIndexCount > ownerIndexes + ownerCount)
                            continue;

                        treeRecord.smodelIndexOwner = static_cast<int32_t>(ownerIndex);
                        treeRecord.smodelIndexOffset = static_cast<uint32_t>(tree.smodelIndexes - ownerIndexes);
                        shared = true;
                        break;
                    }

                    if (shared)
                        continue;

                    smodelIndexes.insert(smodelIndexes.end(), tree.smodelIndexes, tree.smodelIndexes + tree.smodelIndexCount);
                    if (tree.smodelIndexCount > 0u)
                        owners.emplace_back(tree.smodelIndexes, tree.smodelIndexCount);
                }
            }

            AddRecords(LumpType::LUMP_GFX_CELLS, cells);
            AddRecords(LumpType::LUMP_GFX_PORTALS, portals);
            AddRecords(LumpType::LUMP_PORTALVERTS, portalVerts);
            AddRecords(LumpType::LUMP_GFX_CELL_PROBES, probes);
            AddRecords(LumpType::LUMP_GFX_CELL_PROBE_REFERENCES, probeReferences);
            AddRecords(LumpType::LUMP_GFX_AABB_TREES, trees);
            AddRecords(LumpType::LUMP_GFX_AABB_SMODEL_INDEXES, smodelIndexes);
        }

        void AddDraw(const GfxWorldDraw& draw)
        {
            std::vector<DiskReflectionProbe> probes(draw.reflectionProbeCount);
            for (auto i = 0u; i < draw.reflectionProbeCount; i++)
            {
                probes[i].image = draw.reflectionProbes ? ImageName(draw.reflectionProbes[i]) : NO_STRING;
                if (draw.reflectionProbeOrigins)
                    std::memcpy(probes[i].origin, draw.reflectionProbeOrigins[i].origin, sizeof(probes[i].origin));
            }
            AddRecords(LumpType::LUMP_GFX_REFLECTION_PROBES, probes);

            std::vector<DiskProbeReference> probeReferences(draw.reflectionProbeReferenceCount);
            for (auto i = 0u; i < draw.reflectionProbeReferenceCount; i++)
            {
                if (draw.reflectionProbeReferenceOrigins)
                    std::memcpy(probeReferences[i].origin, draw.reflectionProbeReferenceOrigins[i].origin, sizeof(probeReferences[i].origin));
                if (draw.reflectionProbeReferences)
                    probeReferences[i].index = draw.reflectionProbeReferences[i].index;
            }
            AddRecords(LumpType::LUMP_GFX_PROBE_REFERENCES, probeReferences);

            const auto lightmapCount = draw.lightmaps ? Positive(draw.lightmapCount) : 0uz;
            std::vector<DiskLightmap> lightmaps(lightmapCount);
            for (auto i = 0uz; i < lightmapCount; i++)
            {
                lightmaps[i].primary = ImageName(draw.lightmaps[i].primary);
                lightmaps[i].secondary = ImageName(draw.lightmaps[i].secondary);
            }
            AddRecords(LumpType::LUMP_GFX_LIGHTMAPS, lightmaps);

            AddArray(LumpType::LUMP_GFX_VERTICES, draw.vd.vertices, draw.vertexCount);
            AddArray(LumpType::LUMP_VERTEX_LAYER_DATA, draw.vld.data, draw.vertexLayerDataSize);
            AddArray(LumpType::LUMP_LAYERED_INDICES, draw.indices, draw.indexCount);
        }

        void AddLightGrid(const GfxLightGrid& grid)
        {
            const auto rowCount =
                grid.maxs[grid.rowAxis] >= grid.mins[grid.rowAxis] ? static_cast<size_t>(grid.maxs[grid.rowAxis] - grid.mins[grid.rowAxis]) + 1uz : 0uz;

            std::vector<std::byte> header;
            const auto append = [&header](const void* data, const size_t size)
            {
                const auto* bytes = static_cast<const std::byte*>(data);
                header.insert(header.end(), bytes, bytes + size);
            };
            append(grid.mins, sizeof(grid.mins));
            append(grid.maxs, sizeof(grid.maxs));
            append(&grid.rowAxis, sizeof(grid.rowAxis));
            append(&grid.colAxis, sizeof(grid.colAxis));
            if (grid.rowDataStart)
                append(grid.rowDataStart, rowCount * sizeof(uint16_t));
            Add(LumpType::LUMP_LIGHTGRID_HEADER, std::move(header));

            AddArray(LumpType::LUMP_LIGHTGRID_ROWS, grid.rawRowData, grid.rawRowDataSize);
            AddArray(LumpType::LUMP_LIGHTGRID_ENTRIES, grid.entries, grid.entryCount);
            AddArray(LumpType::LUMP_GFX_LIGHTGRID_COLORS, grid.colors, grid.colorCount);
        }

        void AddSun(const sunflare_t& sun)
        {
            AddRecord(LumpType::LUMP_GFX_SUN,
                      DiskSun{
                          .hasValidData = sun.hasValidData ? 1u : 0u,
                          .spriteMaterial = MaterialName(sun.spriteMaterial),
                          .flareMaterial = MaterialName(sun.flareMaterial),
                          .spriteSize = sun.spriteSize,
                          .flareMinSize = sun.flareMinSize,
                          .flareMinDot = sun.flareMinDot,
                          .flareMaxSize = sun.flareMaxSize,
                          .flareMaxDot = sun.flareMaxDot,
                          .flareMaxAlpha = sun.flareMaxAlpha,
                          .flareFadeInTime = sun.flareFadeInTime,
                          .flareFadeOutTime = sun.flareFadeOutTime,
                          .blindMinDot = sun.blindMinDot,
                          .blindMaxDot = sun.blindMaxDot,
                          .blindMaxDarken = sun.blindMaxDarken,
                          .blindFadeInTime = sun.blindFadeInTime,
                          .blindFadeOutTime = sun.blindFadeOutTime,
                          .glareMinDot = sun.glareMinDot,
                          .glareMaxDot = sun.glareMaxDot,
                          .glareMaxLighten = sun.glareMaxLighten,
                          .glareFadeInTime = sun.glareFadeInTime,
                          .glareFadeOutTime = sun.glareFadeOutTime,
                          .sunFxPosition = {sun.sunFxPosition[0], sun.sunFxPosition[1], sun.sunFxPosition[2]},
            });
        }

        void AddShadowGeometry(const GfxWorld& world)
        {
            if (!world.shadowGeom)
                return;

            std::vector<DiskShadowGeometry> geometry(world.primaryLightCount);
            std::vector<uint16_t> surfaces;
            std::vector<uint16_t> smodels;
            for (auto i = 0u; i < world.primaryLightCount; i++)
            {
                const auto& geom = world.shadowGeom[i];
                geometry[i].firstSurface = static_cast<uint32_t>(surfaces.size());
                geometry[i].surfaceCount = geom.sortedSurfIndex ? geom.surfaceCount : 0u;
                if (geom.sortedSurfIndex)
                    surfaces.insert(surfaces.end(), geom.sortedSurfIndex, geom.sortedSurfIndex + geom.surfaceCount);

                geometry[i].firstSmodel = static_cast<uint32_t>(smodels.size());
                geometry[i].smodelCount = geom.smodelIndex ? geom.smodelCount : 0u;
                if (geom.smodelIndex)
                    smodels.insert(smodels.end(), geom.smodelIndex, geom.smodelIndex + geom.smodelCount);
            }
            AddRecords(LumpType::LUMP_GFX_SHADOW_GEOMETRY, geometry);
            AddRecords(LumpType::LUMP_GFX_SHADOW_SURFACES, surfaces);
            AddRecords(LumpType::LUMP_GFX_SHADOW_SMODELS, smodels);
        }

        void AddLightRegions(const GfxWorld& world)
        {
            if (!world.lightRegion)
                return;

            std::vector<DiskLightRegion> regions(world.primaryLightCount);
            std::vector<DiskLightRegionHull> hulls;
            std::vector<GfxLightRegionAxis> axes;
            for (auto i = 0u; i < world.primaryLightCount; i++)
            {
                const auto& region = world.lightRegion[i];
                regions[i].firstHull = static_cast<uint32_t>(hulls.size());
                regions[i].hullCount = region.hulls ? region.hullCount : 0u;
                for (auto hullIndex = 0u; hullIndex < regions[i].hullCount; hullIndex++)
                {
                    const auto& hull = region.hulls[hullIndex];
                    auto& hullRecord = hulls.emplace_back();
                    std::memcpy(hullRecord.kdopMidPoint, hull.kdopMidPoint, sizeof(hullRecord.kdopMidPoint));
                    std::memcpy(hullRecord.kdopHalfSize, hull.kdopHalfSize, sizeof(hullRecord.kdopHalfSize));
                    hullRecord.firstAxis = static_cast<uint32_t>(axes.size());
                    hullRecord.axisCount = hull.axis ? hull.axisCount : 0u;
                    if (hull.axis)
                        axes.insert(axes.end(), hull.axis, hull.axis + hull.axisCount);
                }
            }
            AddRecords(LumpType::LUMP_GFX_LIGHT_REGIONS, regions);
            AddRecords(LumpType::LUMP_GFX_LIGHT_REGION_HULLS, hulls);
            AddRecords(LumpType::LUMP_GFX_LIGHT_REGION_AXES, axes);
        }

        void AddDpvsStatic(const GfxWorld& world)
        {
            const auto& dpvs = world.dpvs;

            AddArray(LumpType::LUMP_GFX_SORTED_SURFACES, dpvs.sortedSurfIndex, static_cast<size_t>(dpvs.staticSurfaceCount) + dpvs.staticSurfaceCountNoDecal);
            AddArray(LumpType::LUMP_GFX_SMODEL_INSTS, dpvs.smodelInsts, dpvs.smodelCount);

            const auto surfaceCount = dpvs.surfaces ? world.surfaceCount : 0u;
            std::vector<DiskSurface> surfaces(surfaceCount);
            for (auto i = 0u; i < surfaceCount; i++)
            {
                const auto& surface = dpvs.surfaces[i];
                surfaces[i].vertexLayerData = surface.tris.vertexLayerData;
                surfaces[i].firstVertex = surface.tris.firstVertex;
                surfaces[i].vertexCount = surface.tris.vertexCount;
                surfaces[i].triCount = surface.tris.triCount;
                surfaces[i].baseIndex = surface.tris.baseIndex;
                surfaces[i].material = MaterialName(surface.material);
                surfaces[i].laf = surface.laf.packed;
            }
            AddRecords(LumpType::LUMP_GFX_SURFACES, surfaces);
            AddArray(LumpType::LUMP_GFX_SURFACE_BOUNDS, dpvs.surfacesBounds, world.surfaceCount);

            const auto drawInstCount = dpvs.smodelDrawInsts ? dpvs.smodelCount : 0u;
            std::vector<DiskStaticModelDrawInst> drawInsts(drawInstCount);
            for (auto i = 0u; i < drawInstCount; i++)
            {
                const auto& inst = dpvs.smodelDrawInsts[i];
                auto& record = drawInsts[i];
                std::memcpy(record.origin, inst.placement.origin, sizeof(record.origin));
                std::memcpy(record.axis, inst.placement.axis, sizeof(record.axis));
                record.scale = inst.placement.scale;
                record.model = inst.model ? m_strings.AddReference(inst.model->name) : NO_STRING;
                record.cullDist = inst.cullDist;
                record.lightingHandle = inst.lightingHandle;
                record.reflectionProbeIndex = inst.reflectionProbeIndex;
                record.primaryLightIndex = inst.primaryLightIndex;
                record.flags = inst.flags;
                record.firstMtlSkinIndex = inst.firstMtlSkinIndex;
                record.groundLighting = inst.groundLighting.packed;
                std::memcpy(record.cacheId, inst.cacheId, sizeof(record.cacheId));
            }
            AddRecords(LumpType::LUMP_GFX_SMODEL_DRAW_INSTS, drawInsts);
        }

        void AddTriggers(const MapTriggers& trigger)
        {
            AddTriggers(trigger, LumpType::LUMP_TRIGGER_MODELS, LumpType::LUMP_TRIGGER_HULLS, LumpType::LUMP_TRIGGER_SLABS);
        }

        void AddEntities(const char* entityString, const int numEntityChars)
        {
            std::vector<std::byte> entities;
            if (entityString && numEntityChars > 0)
            {
                const auto* bytes = reinterpret_cast<const std::byte*>(entityString);
                entities.assign(bytes, bytes + numEntityChars);
            }
            else
                entities.emplace_back(std::byte{0});
            Add(LumpType::LUMP_ENTITIES, std::move(entities));
        }

        void AddMapEnts(const MapEnts& mapEnts)
        {
            AddEntities(mapEnts.entityString, mapEnts.numEntityChars);
            AddTriggers(mapEnts.trigger);

            const auto& client = mapEnts.clientTrigger;
            AddTriggers(client.trigger, LumpType::LUMP_CLIENT_TRIGGER_MODELS, LumpType::LUMP_CLIENT_TRIGGER_HULLS, LumpType::LUMP_CLIENT_TRIGGER_SLABS);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_AABB_NODES, client.clientTriggerAabbTree, client.numClientTriggerNodes);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_STRING, client.triggerString, client.triggerStringLength);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_STRING_OFFSETS, client.triggerStringOffsets, client.trigger.count);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_TYPES, client.triggerType, client.trigger.count);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_ORIGINS, client.origins, client.trigger.count);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_SCRIPT_DELAYS, client.scriptDelay, client.trigger.count);
            AddArray(LumpType::LUMP_CLIENT_TRIGGER_AUDIO, client.audioTriggers, client.trigger.count);
        }

        bool AddAddonMapEnts(const AddonMapEnts& addonMapEnts)
        {
            AddEntities(addonMapEnts.entityString, addonMapEnts.numEntityChars);
            AddTriggers(addonMapEnts.trigger);

            AddRecord(LumpType::LUMP_ADDON_HEADER, DiskAddonHeader{.hasInfo = addonMapEnts.info ? 1u : 0u});
            if (addonMapEnts.info && !AddClipInfo(*addonMapEnts.info, addonMapEnts.name))
                return false;

            const auto subModelCount = addonMapEnts.cmodels ? addonMapEnts.numSubModels : 0u;
            std::vector<DiskSubModel> subModels(subModelCount);
            for (auto i = 0u; i < subModelCount; i++)
            {
                const auto& model = addonMapEnts.cmodels[i];
                const cmodel_t asModel{.bounds = model.bounds, .radius = model.radius, .info = model.info, .leaf = model.leaf};
                if (!SubModelToDisk(asModel, addonMapEnts.info, subModels[i], addonMapEnts.name))
                    return false;
            }
            AddRecords(LumpType::LUMP_ADDON_SUBMODELS, subModels);

            const auto modelCount = addonMapEnts.models ? addonMapEnts.numSubModels : 0u;
            std::vector<DiskBrushModel> models(modelCount);
            for (auto i = 0u; i < modelCount; i++)
            {
                const auto& model = addonMapEnts.models[i];
                models[i].bounds = ToDisk(model.bounds);
                models[i].radius = model.radius;
                models[i].surfaceCount = model.surfaceCount;
                models[i].startSurfIndex = model.startSurfIndex;
                models[i].surfaceCountNoDecal = model.surfaceCountNoDecal;
            }
            AddRecords(LumpType::LUMP_ADDON_MODELS, models);

            return true;
        }

        void Write(std::ostream& stream)
        {
            Add(LumpType::LUMP_STRINGS, std::move(m_strings.m_data));

            stream::Write(stream, BSP_MAGIC.data(), BSP_MAGIC.size());
            stream::WriteValue(stream, BSP_VERSION);
            stream::WriteValue(stream, static_cast<uint32_t>(m_lumps.size()));

            for (const auto& [id, data] : m_lumps)
            {
                stream::WriteValue(stream, std::to_underlying(id));
                stream::WriteValue(stream, static_cast<uint32_t>(data.size()));
            }

            const std::byte padding[3]{};
            for (const auto& [id, data] : m_lumps)
            {
                stream::Write(stream, data.data(), data.size());

                const auto paddingSize = (4uz - data.size() % 4uz) % 4uz;
                if (paddingSize > 0uz)
                    stream::Write(stream, padding, paddingSize);
            }
        }

    private:
        const Zone& m_zone;
        StringTable m_strings;
        std::vector<std::pair<LumpType, std::vector<std::byte>>> m_lumps;
    };

    template<typename AssetType> [[nodiscard]] const typename AssetType::Type* FindAsset(const AssetDumpingContext& context, const std::string& name)
    {
        const auto* info = context.m_zone.m_pools.GetAsset<AssetType>(name);
        return info ? info->Asset() : nullptr;
    }
} // namespace

namespace map_d3dbsp
{
    void DumperIW5::DumpAsset(AssetDumpingContext& context, const XAssetInfo<GfxWorld>& asset)
    {
        const auto* clipMap = FindAsset<AssetClipMap>(context, asset.m_name);

        BspWriter writer(context.m_zone);

        if (clipMap && !writer.AddClipMap(*clipMap))
            return;

        if (const auto* comWorld = FindAsset<AssetComWorld>(context, asset.m_name))
            writer.AddComWorld(*comWorld);

        if (const auto* fxWorld = FindAsset<AssetFxWorld>(context, asset.m_name))
            writer.AddFxWorld(*fxWorld);

        const auto* glassWorld = FindAsset<AssetGlassWorld>(context, asset.m_name);
        const auto* path = FindAsset<AssetPathData>(context, asset.m_name);
        const auto* track = FindAsset<AssetVehicleTrack>(context, asset.m_name);
        if (glassWorld || path || track)
            writer.AddGameWorld(glassWorld, path, track);

        if (const auto* mapEnts = FindAsset<AssetMapEnts>(context, asset.m_name))
            writer.AddMapEnts(*mapEnts);

        writer.AddGfxWorld(*asset.Asset(), clipMap);

        const auto assetFile = context.OpenAssetFile(asset.m_name);
        if (!assetFile)
            return;

        writer.Write(*assetFile);
    }

    void PathDataDumperIW5::DumpAsset(AssetDumpingContext& context, const XAssetInfo<PathData>& asset)
    {
        if (FindAsset<AssetGfxWorld>(context, asset.m_name))
            return;

        BspWriter writer(context.m_zone);
        writer.AddGameWorld(FindAsset<AssetGlassWorld>(context, asset.m_name), asset.Asset(), FindAsset<AssetVehicleTrack>(context, asset.m_name));

        const auto assetFile = context.OpenAssetFile(asset.m_name);
        if (!assetFile)
            return;

        writer.Write(*assetFile);
    }

    void AddonMapEntsDumperIW5::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AddonMapEnts>& asset)
    {
        BspWriter writer(context.m_zone);
        if (!writer.AddAddonMapEnts(*asset.Asset()))
            return;

        const auto assetFile = context.OpenAssetFile(addon_map_ents::GetBspFileNameForAssetName(asset.m_name));
        if (!assetFile)
            return;

        writer.Write(*assetFile);
    }
} // namespace map_d3dbsp
