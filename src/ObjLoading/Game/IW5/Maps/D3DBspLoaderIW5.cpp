#include "D3DBspLoaderIW5.h"

#include "D3DBspAssetCreationStateIW5.h"
#include "Game/IW5/Image/ImageDelayLoadIW5.h"
#include "Game/IW5/Maps/D3DBspCommonIW5.h"
#include "Maps/MapEntsCommon.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace IW5;
using namespace IW5::d3dbsp;

namespace
{
    class BspLoadException final : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    [[nodiscard]] const File* GetBspForAsset(const std::string& assetName, ISearchPath& searchPath, AssetCreationContext& context)
    {
        const auto& loadResult = context.GetZoneAssetCreationState<AssetCreationState>().Load(assetName, searchPath);
        if (loadResult.status == LoadStatus::NotFound)
            return nullptr;

        if (loadResult.status == LoadStatus::Invalid)
        {
            con::error("Could not load d3dbsp for asset \"{}\": {}", assetName, loadResult.message);
            return nullptr;
        }

        return loadResult.file.get();
    }

    [[nodiscard]] bool BspWasInvalid(const std::string& assetName, ISearchPath& searchPath, AssetCreationContext& context)
    {
        return context.GetZoneAssetCreationState<AssetCreationState>().Load(assetName, searchPath).status == LoadStatus::Invalid;
    }

    [[nodiscard]] AssetCreationResult NoBsp(const std::string& assetName, ISearchPath& searchPath, AssetCreationContext& context)
    {
        return BspWasInvalid(assetName, searchPath, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();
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

    void FromDisk(const DiskBounds& disk, Bounds& bounds)
    {
        std::memcpy(bounds.midPoint.v, disk.midPoint, sizeof(disk.midPoint));
        std::memcpy(bounds.halfSize.v, disk.halfSize, sizeof(disk.halfSize));
    }

    class BspReader
    {
    public:
        BspReader(const File& bsp, MemoryManager& memory, AssetCreationContext& context, GenericAssetRegistration& registration)
            : m_bsp(bsp),
              m_memory(memory),
              m_context(context),
              m_registration(registration)
        {
        }

        [[nodiscard]] bool Has(const LumpType id) const
        {
            return m_bsp.GetLump(id) != nullptr;
        }

        template<typename T> [[nodiscard]] std::vector<T> Records(const LumpType id) const
        {
            const auto* lump = m_bsp.GetLump(id);
            if (!lump)
                return {};

            if (lump->data.size() % sizeof(T) != 0uz)
                throw BspLoadException(std::format("lump {} has funny size", std::to_underlying(id)));

            std::vector<T> records(lump->data.size() / sizeof(T));
            if (!records.empty())
                std::memcpy(records.data(), lump->data.data(), lump->data.size());

            return records;
        }

        template<typename T> [[nodiscard]] std::optional<T> Record(const LumpType id) const
        {
            const auto records = Records<T>(id);
            if (records.empty())
                return std::nullopt;

            if (records.size() != 1uz)
                throw BspLoadException(std::format("lump {} has funny size", std::to_underlying(id)));

            return records[0];
        }

        template<typename T> [[nodiscard]] T* Alloc(const T* data, const size_t count) const
        {
            if (count == 0uz)
                return nullptr;

            auto* out = m_memory.Alloc<T>(count);
            std::memcpy(static_cast<void*>(out), data, count * sizeof(T));
            return out;
        }

        template<typename T> [[nodiscard]] T* Slice(const std::vector<T>& records, const size_t first, const size_t count, const char* what) const
        {
            if (first > records.size() || count > records.size() - first)
                throw BspLoadException(std::format("{} range {}+{} is out of bounds", what, first, count));

            return Alloc(records.data() + first, count);
        }

        template<typename T> [[nodiscard]] T* AllocLump(const LumpType id, size_t& count) const
        {
            const auto records = Records<T>(id);
            count = records.size();
            return Alloc(records.data(), records.size());
        }

        template<typename T> [[nodiscard]] T* AllocLump(const LumpType id, const size_t expectedCount, const char* what) const
        {
            const auto records = Records<T>(id);
            if (records.empty())
                return nullptr;

            if (records.size() != expectedCount)
                throw BspLoadException(std::format("expected {} {} but found {}", expectedCount, what, records.size()));

            return Alloc(records.data(), records.size());
        }

        [[nodiscard]] const char* String(const uint32_t offset) const
        {
            if (offset == NO_STRING)
                return nullptr;

            const auto* strings = m_bsp.GetLump(LumpType::LUMP_STRINGS);
            if (!strings || offset >= strings->data.size())
                throw BspLoadException(std::format("string {} is out of bounds", offset));

            const auto* begin = reinterpret_cast<const char*>(strings->data.data());
            if (!std::memchr(begin + offset, 0, strings->data.size() - offset))
                throw BspLoadException(std::format("string {} is not terminated", offset));

            return begin + offset;
        }

        [[nodiscard]] const char* Dup(const uint32_t offset) const
        {
            const auto* value = String(offset);
            return value ? m_memory.Dup(value) : nullptr;
        }

        template<typename AssetType> bool Reference(const uint32_t nameOffset, typename AssetType::Type*& reference, const char* what) const
        {
            const auto* name = String(nameOffset);
            if (!name)
            {
                reference = nullptr;
                return true;
            }

            auto* asset = m_context.LoadDependency<AssetType>(name);
            if (!asset)
            {
                con::error("Could not find {} \"{}\" of {}", what, name, m_bsp.m_file_name);
                return false;
            }

            m_registration.AddDependency(asset);
            reference = asset->Asset();

            return true;
        }

        bool GeneratedImage(const uint32_t nameOffset, GfxImage*& image, const TextureSemantic semantic, const ImageCategory category) const
        {
            const auto* name = String(nameOffset);
            const auto newImage = name && !m_context.GetZone().m_pools.GetAssetOrAssetReference(AssetImage::EnumEntry, name);
            if (!Reference<AssetImage>(nameOffset, image, "image"))
                return false;

            if (newImage && image)
            {
                image->semantic = static_cast<char>(semantic);
                image->category = static_cast<char>(category);
                if (image::LinkerDelaysPixelsIW5(m_context.GetZone()))
                    image->flags |= 4u;
            }

            return true;
        }

        [[nodiscard]] cplane_s* Planes(const LumpType planesId, const LumpType typesId, int& count) const
        {
            const auto records = Records<DiskPlane>(planesId);
            const auto types = Records<unsigned char>(typesId);
            if (!types.empty() && types.size() != records.size())
                throw BspLoadException(std::format("{} planes but {} plane types", records.size(), types.size()));

            count = static_cast<int>(records.size());
            if (records.empty())
                return nullptr;

            auto* planes = m_memory.Alloc<cplane_s>(records.size());
            for (auto i = 0uz; i < records.size(); i++)
            {
                std::memcpy(planes[i].normal, records[i].normal, sizeof(planes[i].normal));
                planes[i].dist = records[i].dist;
                planes[i].type = types.empty() ? PlaneTypeForNormal(planes[i].normal) : types[i];
            }

            return planes;
        }

        const File& m_bsp;
        MemoryManager& m_memory;
        AssetCreationContext& m_context;
        GenericAssetRegistration& m_registration;
    };

    template<typename T> [[nodiscard]] T* PointerInto(const int32_t index, T* elements, const size_t elementCount, const char* what)
    {
        if (index < 0)
            return nullptr;

        if (static_cast<size_t>(index) >= elementCount)
            throw BspLoadException(std::format("{} index {} is out of bounds", what, index));

        return &elements[index];
    }

    bool LoadClipInfo(const BspReader& reader, ClipInfo& info, const char* worldName)
    {
        auto& memory = reader.m_memory;

        info.planes = reader.Planes(LumpType::LUMP_PLANES, LumpType::LUMP_PLANE_TYPES, info.planeCount);
        if (worldName)
        {
            if (const auto* gfxWorldAsset = reader.m_context.GetZone().m_pools.GetAssetOrAssetReference(ASSET_TYPE_GFXWORLD, worldName);
                gfxWorldAsset && !gfxWorldAsset->IsReference())
            {
                const auto& dpvsPlanes = static_cast<const GfxWorld*>(gfxWorldAsset->m_ptr)->dpvsPlanes;
                if (dpvsPlanes.planes && info.planeCount > 0
                    && std::memcmp(dpvsPlanes.planes, info.planes, sizeof(cplane_s) * static_cast<size_t>(info.planeCount)) == 0)
                    info.planes = dpvsPlanes.planes;
            }
        }

        const auto materials = reader.Records<DiskMaterial>(LumpType::LUMP_MATERIALS);
        info.numMaterials = static_cast<unsigned>(materials.size());
        if (!materials.empty())
        {
            info.materials = memory.Alloc<ClipMaterial>(materials.size());
            for (auto i = 0uz; i < materials.size(); i++)
            {
                const std::string name(materials[i].name, strnlen(materials[i].name, sizeof(materials[i].name)));
                info.materials[i].name = !name.empty() ? memory.Dup(name.c_str()) : nullptr;
                info.materials[i].surfaceFlags = materials[i].surfaceFlags;
                info.materials[i].contents = materials[i].contents;
            }
        }

        size_t count;
        info.brushEdges = reader.AllocLump<cbrushedge_t>(LumpType::LUMP_CLIP_BRUSHEDGES, count);
        info.numBrushEdges = static_cast<unsigned>(count);

        const auto brushSides = reader.Records<DiskBrushSide>(LumpType::LUMP_CLIP_BRUSHSIDES);
        info.numBrushSides = static_cast<unsigned>(brushSides.size());
        if (!brushSides.empty())
        {
            info.brushsides = memory.Alloc<cbrushside_t>(brushSides.size());
            for (auto i = 0uz; i < brushSides.size(); i++)
            {
                auto& side = info.brushsides[i];
                side.plane = PointerInto(brushSides[i].plane, info.planes, static_cast<size_t>(info.planeCount), "Brush side plane");
                side.materialNum = brushSides[i].materialNum;
                side.firstAdjacentSideOffset = brushSides[i].firstAdjacentSideOffset;
                side.edgeCount = brushSides[i].edgeCount;
            }
        }

        info.leafbrushes = reader.AllocLump<LeafBrush>(LumpType::LUMP_CLIP_LEAFBRUSHES, count);
        info.numLeafBrushes = static_cast<unsigned>(count);

        const auto leafBrushNodes = reader.Records<DiskLeafBrushNode>(LumpType::LUMP_CLIP_LEAFBRUSH_NODES);
        const auto leafBrushNodeBrushes = reader.Records<LeafBrush>(LumpType::LUMP_CLIP_LEAFBRUSH_NODE_BRUSHES);
        info.leafbrushNodesCount = static_cast<unsigned>(leafBrushNodes.size());
        if (!leafBrushNodes.empty())
        {
            info.leafbrushNodes = memory.Alloc<cLeafBrushNode_s>(leafBrushNodes.size());
            for (auto i = 0uz; i < leafBrushNodes.size(); i++)
            {
                const auto& record = leafBrushNodes[i];
                auto& node = info.leafbrushNodes[i];
                node.axis = record.axis;
                node.leafBrushCount = record.leafBrushCount;
                node.contents = record.contents;

                switch (record.kind)
                {
                case LeafBrushNodeKind::CHILDREN:
                    std::memcpy(&node.data.children.dist, &record.first, sizeof(node.data.children.dist));
                    std::memcpy(&node.data.children.range, &record.second, sizeof(node.data.children.range));
                    node.data.children.childOffset[0] = record.childOffset[0];
                    node.data.children.childOffset[1] = record.childOffset[1];
                    break;

                case LeafBrushNodeKind::LEAF_BRUSHES:
                    node.data.leaf.brushes =
                        PointerInto(static_cast<int32_t>(record.first), info.leafbrushes, info.numLeafBrushes, "Leaf brush node first brush");
                    break;

                case LeafBrushNodeKind::OWN_BRUSHES:
                    node.data.leaf.brushes =
                        reader.Slice(leafBrushNodeBrushes, record.first, static_cast<size_t>(record.leafBrushCount), "Leaf brush node brushes");
                    break;

                case LeafBrushNodeKind::NO_BRUSHES:
                    node.data.leaf.brushes = nullptr;
                    break;

                default:
                    throw BspLoadException(std::format("leaf brush node {} has unknown kind", i));
                }
            }
        }

        const auto brushes = reader.Records<DiskBrush>(LumpType::LUMP_CLIP_BRUSHES);
        info.numBrushes = static_cast<unsigned short>(brushes.size());
        if (!brushes.empty())
        {
            info.brushes = memory.Alloc<cbrush_array_t>(brushes.size());
            for (auto i = 0uz; i < brushes.size(); i++)
            {
                const auto& record = brushes[i];
                auto& brush = info.brushes[i];
                brush.numsides = record.numsides;
                brush.glassPieceIndex = record.glassPieceIndex;
                brush.sides = PointerInto(record.firstSide, info.brushsides, info.numBrushSides, "Brush first side");
                brush.baseAdjacentSide = PointerInto(record.baseAdjacentSide, info.brushEdges, info.numBrushEdges, "Brush base adjacent side");
                std::memcpy(brush.axialMaterialNum, record.axialMaterialNum, sizeof(brush.axialMaterialNum));
                std::memcpy(brush.firstAdjacentSideOffsets, record.firstAdjacentSideOffsets, sizeof(brush.firstAdjacentSideOffsets));
                std::memcpy(brush.edgeCount, record.edgeCount, sizeof(brush.edgeCount));
            }
        }

        const auto brushBounds = reader.Records<Bounds>(LumpType::LUMP_CLIP_BRUSH_BOUNDS);
        if (!brushBounds.empty() && brushBounds.size() != info.numBrushes)
            throw BspLoadException(std::format("{} brushes but {} brush bounds", info.numBrushes, brushBounds.size()));
        info.brushBounds = reader.Alloc<BoundsArray>(brushBounds.data(), brushBounds.size());

        const auto brushContents = reader.Records<int>(LumpType::LUMP_CLIP_BRUSH_CONTENTS);
        if (!brushContents.empty() && brushContents.size() != info.numBrushes)
            throw BspLoadException(std::format("{} brushes but {} brush contents", info.numBrushes, brushContents.size()));
        info.brushContents = reader.Alloc(brushContents.data(), brushContents.size());

        return true;
    }

    template<typename SubModel> [[nodiscard]] SubModel* LoadSubModels(const BspReader& reader, const LumpType id, ClipInfo* info, unsigned& count)
    {
        const auto records = reader.Records<DiskSubModel>(id);
        count = static_cast<unsigned>(records.size());
        if (records.empty())
            return nullptr;

        auto* models = reader.m_memory.Alloc<SubModel>(records.size());
        for (auto i = 0uz; i < records.size(); i++)
        {
            const auto& record = records[i];
            auto& model = models[i];
            FromDisk(record.bounds, model.bounds);
            model.radius = record.radius;
            if (record.hasInfo && !info)
                throw BspLoadException(std::format("submodel {} has clip info but there is none", i));
            model.info = record.hasInfo ? info : nullptr;
            model.leaf.firstCollAabbIndex = record.firstCollAabbIndex;
            model.leaf.collAabbCount = record.collAabbCount;
            model.leaf.brushContents = record.brushContents;
            model.leaf.terrainContents = record.terrainContents;
            FromDisk(record.leafBounds, model.leaf.bounds);
            model.leaf.leafBrushNode = record.leafBrushNode;
        }

        return models;
    }

    void LoadTriggers(const BspReader& reader, MapTriggers& trigger, const LumpType modelsId, const LumpType hullsId, const LumpType slabsId)
    {
        size_t count;
        trigger.models = reader.AllocLump<TriggerModel>(modelsId, count);
        trigger.count = static_cast<unsigned>(count);
        trigger.hulls = reader.AllocLump<TriggerHull>(hullsId, count);
        trigger.hullCount = static_cast<unsigned>(count);
        trigger.slabs = reader.AllocLump<TriggerSlab>(slabsId, count);
        trigger.slabCount = static_cast<unsigned>(count);
    }

    bool LoadClipMap(const BspReader& reader, const DiskClipHeader& header, clipMap_t& clipMap)
    {
        auto& memory = reader.m_memory;

        clipMap.isInUse = header.isInUse;
        clipMap.checksum = header.checksum;

        LoadClipInfo(reader, clipMap.info, clipMap.name);
        if (header.hasPInfo)
        {
            clipMap.pInfo = memory.Alloc<ClipInfo>();
            *clipMap.pInfo = clipMap.info;
        }

        const auto nodes = reader.Records<DiskNode>(LumpType::LUMP_CLIP_NODES);
        clipMap.numNodes = static_cast<unsigned>(nodes.size());
        if (!nodes.empty())
        {
            clipMap.nodes = memory.Alloc<cNode_t>(nodes.size());
            for (auto i = 0uz; i < nodes.size(); i++)
            {
                clipMap.nodes[i].plane = PointerInto(nodes[i].plane, clipMap.info.planes, static_cast<size_t>(clipMap.info.planeCount), "Node plane");
                clipMap.nodes[i].children[0] = nodes[i].children[0];
                clipMap.nodes[i].children[1] = nodes[i].children[1];
            }
        }

        size_t count;
        clipMap.leafs = reader.AllocLump<cLeaf_t>(LumpType::LUMP_CLIP_LEAFS, count);
        clipMap.numLeafs = static_cast<unsigned>(count);

        clipMap.verts = reader.AllocLump<vec3_t>(LumpType::LUMP_COLLISIONVERTS, count);
        clipMap.vertCount = static_cast<unsigned>(count);

        clipMap.triCount = header.triCount;
        const auto triCount = clipMap.triCount > 0 ? static_cast<size_t>(clipMap.triCount) : 0uz;
        clipMap.triIndices = reader.AllocLump<unsigned short>(LumpType::LUMP_COLLISIONTRIS, triCount * 3uz, "collision tri indices");
        clipMap.triEdgeIsWalkable =
            reader.AllocLump<unsigned char>(LumpType::LUMP_COLLISION_EDGE_WALKABLE, (triCount * 3uz + 31uz) / 32uz * 4uz, "walkable edge bytes");

        clipMap.borders = reader.AllocLump<CollisionBorder>(LumpType::LUMP_COLLISIONBORDERS, count);
        clipMap.borderCount = static_cast<int>(count);

        const auto partitions = reader.Records<DiskPartition>(LumpType::LUMP_CLIP_PARTITIONS);
        clipMap.partitionCount = static_cast<int>(partitions.size());
        if (!partitions.empty())
        {
            clipMap.partitions = memory.Alloc<CollisionPartition>(partitions.size());
            for (auto i = 0uz; i < partitions.size(); i++)
            {
                auto& partition = clipMap.partitions[i];
                partition.triCount = partitions[i].triCount;
                partition.borderCount = partitions[i].borderCount;
                partition.firstVertSegment = partitions[i].firstVertSegment;
                partition.firstTri = partitions[i].firstTri;
                partition.borders =
                    PointerInto(partitions[i].firstBorder, clipMap.borders, static_cast<size_t>(clipMap.borderCount) + 1uz, "Partition first border");
            }
        }

        clipMap.aabbTrees = reader.AllocLump<CollisionAabbTree>(LumpType::LUMP_CLIP_AABB_TREES, count);
        clipMap.aabbTreeCount = static_cast<int>(count);

        clipMap.cmodels = LoadSubModels<cmodel_t>(reader, LumpType::LUMP_CLIP_SUBMODELS, clipMap.pInfo, clipMap.numSubModels);

        clipMap.smodelNodes = reader.AllocLump<SModelAabbNode>(LumpType::LUMP_CLIP_SMODEL_NODES, count);
        clipMap.smodelNodeCount = static_cast<unsigned short>(count);

        const auto stages = reader.Records<DiskStage>(LumpType::LUMP_CLIP_STAGES);
        clipMap.stageCount = static_cast<unsigned char>(stages.size());
        if (!stages.empty())
        {
            clipMap.stages = memory.Alloc<Stage>(stages.size());
            for (auto i = 0uz; i < stages.size(); i++)
            {
                auto& stage = clipMap.stages[i];
                stage.name = reader.Dup(stages[i].name);
                std::memcpy(stage.origin, stages[i].origin, sizeof(stage.origin));
                stage.triggerIndex = stages[i].triggerIndex;
                stage.sunPrimaryLightIndex = stages[i].sunPrimaryLightIndex;
            }
        }

        std::memcpy(clipMap.padding, header.padding, sizeof(clipMap.padding));

        auto success = true;

        const auto staticModels = reader.Records<DiskStaticModel>(LumpType::LUMP_CLIP_STATIC_MODELS);
        clipMap.numStaticModels = static_cast<unsigned>(staticModels.size());
        if (!staticModels.empty())
        {
            clipMap.staticModelList = memory.Alloc<cStaticModel_s>(staticModels.size());
            for (auto i = 0uz; i < staticModels.size(); i++)
            {
                const auto& record = staticModels[i];
                auto& model = clipMap.staticModelList[i];
                success = reader.Reference<AssetXModel>(record.xmodel, model.xmodel, "xmodel") && success;
                std::memcpy(model.origin, record.origin, sizeof(model.origin));
                std::memcpy(model.invScaledAxis, record.invScaledAxis, sizeof(model.invScaledAxis));
                FromDisk(record.absBounds, model.absBounds);
            }
        }
        if (!success)
            return false;

        const auto hingeRecords = reader.Records<DynEntityHingeDef>(LumpType::LUMP_CLIP_DYN_ENT_HINGES);
        auto* hinges = reader.Alloc(hingeRecords.data(), hingeRecords.size());

        const auto dynEntities = reader.Records<DiskDynEntity>(LumpType::LUMP_CLIP_DYN_ENTS);
        for (auto list = 0u; list < std::extent_v<decltype(clipMap.dynEntDefList)>; list++)
        {
            std::vector<const DiskDynEntity*> records;
            for (const auto& record : dynEntities)
            {
                if (record.list == list)
                    records.emplace_back(&record);
            }

            clipMap.dynEntCount[list] = static_cast<unsigned short>(records.size());
            if (records.empty())
                continue;

            clipMap.dynEntDefList[list] = memory.Alloc<DynEntityDef>(records.size());
            for (auto i = 0uz; i < records.size(); i++)
            {
                const auto& record = *records[i];
                auto& def = clipMap.dynEntDefList[list][i];
                def.type = static_cast<DynEntityType>(record.type);
                std::memcpy(def.pose.quat, record.quat, sizeof(def.pose.quat));
                std::memcpy(def.pose.origin, record.origin, sizeof(def.pose.origin));
                def.brushModel = record.brushModel;
                def.physicsBrushModel = record.physicsBrushModel;
                def.health = record.health;
                def.hinge = PointerInto(record.hinge, hinges, hingeRecords.size(), "Dynamic entity hinge");
                def.contents = record.contents;
                std::memcpy(def.mass.centerOfMass, record.centerOfMass, sizeof(def.mass.centerOfMass));
                std::memcpy(def.mass.momentsOfInertia, record.momentsOfInertia, sizeof(def.mass.momentsOfInertia));
                std::memcpy(def.mass.productsOfInertia, record.productsOfInertia, sizeof(def.mass.productsOfInertia));

                success = (reader.Reference<AssetXModel>(record.xModel, def.xModel, "xModel")
                           && reader.Reference<AssetFx>(record.destroyFx, def.destroyFx, "destroyFx")
                           && reader.Reference<AssetPhysPreset>(record.physPreset, def.physPreset, "physPreset"))
                          && success;
            }

            clipMap.dynEntPoseList[list] = memory.Alloc<DynEntityPose>(records.size());
            clipMap.dynEntClientList[list] = memory.Alloc<DynEntityClient>(records.size());
            clipMap.dynEntCollList[list] = memory.Alloc<DynEntityColl>(records.size());
        }

        if (!success || !reader.Reference<AssetMapEnts>(header.mapEnts, clipMap.mapEnts, "mapEnts"))
            return false;

        if (header.stageTriggerShared)
        {
            if (!clipMap.mapEnts)
                throw BspLoadException("the stage trigger is shared with map ents but there are none");
            clipMap.stageTrigger = clipMap.mapEnts->trigger;
        }
        else
            LoadTriggers(
                reader, clipMap.stageTrigger, LumpType::LUMP_STAGE_TRIGGER_MODELS, LumpType::LUMP_STAGE_TRIGGER_HULLS, LumpType::LUMP_STAGE_TRIGGER_SLABS);

        return true;
    }

    class ClipMapLoader final : public AssetCreator<AssetClipMap>
    {
    public:
        ClipMapLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* clipMap = m_memory.Alloc<clipMap_t>();
            clipMap->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetClipMap> registration(assetName, clipMap);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto header = reader.Record<DiskClipHeader>(LumpType::LUMP_CLIP_HEADER);
                if (!header)
                    return AssetCreationResult::NoAction();

                if (!LoadClipMap(reader, *header, *clipMap))
                    return AssetCreationResult::Failure();
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create clipmap \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class ComWorldLoader final : public AssetCreator<AssetComWorld>
    {
    public:
        ComWorldLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* comWorld = m_memory.Alloc<ComWorld>();
            comWorld->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetComWorld> registration(assetName, comWorld);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto header = reader.Record<DiskComHeader>(LumpType::LUMP_COM_HEADER);
                if (!header)
                    return AssetCreationResult::NoAction();

                comWorld->isInUse = header->isInUse;

                const auto lights = reader.Records<DiskPrimaryLight>(LumpType::LUMP_COM_PRIMARY_LIGHTS);
                comWorld->primaryLightCount = static_cast<unsigned>(lights.size());
                if (!lights.empty())
                {
                    comWorld->primaryLights = m_memory.Alloc<ComPrimaryLight>(lights.size());
                    for (auto i = 0uz; i < lights.size(); i++)
                    {
                        const auto& record = lights[i];
                        auto& light = comWorld->primaryLights[i];
                        light.type = record.type;
                        light.canUseShadowMap = record.canUseShadowMap;
                        light.exponent = record.exponent;
                        light.unused = record.unused;
                        std::memcpy(light.color, record.color, sizeof(light.color));
                        std::memcpy(light.dir, record.dir, sizeof(light.dir));
                        std::memcpy(light.up, record.up, sizeof(light.up));
                        std::memcpy(light.origin, record.origin, sizeof(light.origin));
                        light.radius = record.radius;
                        light.cosHalfFovOuter = record.cosHalfFovOuter;
                        light.cosHalfFovInner = record.cosHalfFovInner;
                        light.cosHalfFovExpanded = record.cosHalfFovExpanded;
                        light.rotationLimit = record.rotationLimit;
                        light.translationLimit = record.translationLimit;
                        light.defName = reader.Dup(record.defName);
                    }
                }
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create comworld \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class FxWorldLoader final : public AssetCreator<AssetFxWorld>
    {
    public:
        FxWorldLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* fxWorld = m_memory.Alloc<FxWorld>();
            fxWorld->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetFxWorld> registration(assetName, fxWorld);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto system = reader.Record<DiskGlassSystem>(LumpType::LUMP_GLASS_SYSTEM);
                if (!system)
                    return AssetCreationResult::NoAction();

                if (!Load(reader, *system, fxWorld->glassSys))
                    return AssetCreationResult::Failure();
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create fxworld \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        bool Load(const BspReader& reader, const DiskGlassSystem& system, FxGlassSystem& glass) const
        {
            glass.time = system.time;
            glass.prevTime = system.prevTime;
            glass.pieceLimit = system.pieceLimit;
            glass.pieceWordCount = system.pieceWordCount;
            glass.cellCount = system.cellCount;
            glass.activePieceCount = system.activePieceCount;
            glass.firstFreePiece = system.firstFreePiece;
            glass.geoDataLimit = system.geoDataLimit;
            glass.geoDataCount = system.geoDataCount;
            glass.needToCompactData = system.needToCompactData != 0u;
            glass.initCount = static_cast<unsigned char>(system.initCount);
            glass.effectChanceAccum = system.effectChanceAccum;
            glass.lastPieceDeletionTime = system.lastPieceDeletionTime;

            const auto defs = reader.Records<DiskGlassDef>(LumpType::LUMP_GLASS_DEFS);
            glass.defCount = static_cast<unsigned>(defs.size());
            auto success = true;
            if (!defs.empty())
            {
                glass.defs = m_memory.Alloc<FxGlassDef>(defs.size());
                for (auto i = 0uz; i < defs.size(); i++)
                {
                    const auto& record = defs[i];
                    auto& def = glass.defs[i];
                    def.halfThickness = record.halfThickness;
                    std::memcpy(def.texVecs, record.texVecs, sizeof(def.texVecs));
                    def.color.packed = record.color;
                    success = (reader.Reference<AssetMaterial>(record.material, def.material, "material")
                               && reader.Reference<AssetMaterial>(record.materialShattered, def.materialShattered, "materialShattered")
                               && reader.Reference<AssetPhysPreset>(record.physPreset, def.physPreset, "physPreset"))
                              && success;
                }
            }
            if (!success)
                return false;

            size_t count;
            glass.initPieceStates = reader.AllocLump<FxGlassInitPieceState>(LumpType::LUMP_GLASS_INIT_PIECES, count);
            glass.initPieceCount = static_cast<unsigned>(count);

            const auto lightingHandles = reader.Records<unsigned short>(LumpType::LUMP_GLASS_LIGHTING_HANDLES);
            if (lightingHandles.size() != glass.initPieceCount)
                throw BspLoadException(std::format("{} lighting handles but {} init pieces", lightingHandles.size(), glass.initPieceCount));
            glass.lightingHandles = reader.Alloc(lightingHandles.data(), lightingHandles.size());

            glass.initGeoData = reader.AllocLump<FxGlassGeometryData>(LumpType::LUMP_GLASS_INIT_GEO_DATA, count);
            glass.initGeoDataCount = static_cast<unsigned>(count);

            AllocRuntimeData(glass);

            return true;
        }

        void AllocRuntimeData(FxGlassSystem& glass) const
        {
            const auto visDataCount = (glass.pieceLimit + 15u) / 16u * 16u;
            const auto halfThicknessCount = (glass.pieceLimit + 3u) / 4u * 4u;
            const auto cellBitsCount = glass.pieceWordCount * glass.cellCount;

            if (glass.pieceLimit > 0u)
            {
                glass.piecePlaces = m_memory.Alloc<FxGlassPiecePlace>(glass.pieceLimit);
                glass.pieceStates = m_memory.Alloc<FxGlassPieceState>(glass.pieceLimit);
                glass.pieceDynamics = m_memory.Alloc<FxGlassPieceDynamics>(glass.pieceLimit);
                glass.linkOrg = m_memory.Alloc<vec3_t>(glass.pieceLimit);
                glass.visData = m_memory.Alloc<raw_byte16>(visDataCount);
                glass.halfThickness = m_memory.Alloc<raw_float16>(halfThicknessCount);
            }

            if (glass.geoDataLimit > 0u)
                glass.geoData = m_memory.Alloc<FxGlassGeometryData>(glass.geoDataLimit);

            if (glass.pieceWordCount > 0u)
                glass.isInUse = m_memory.Alloc<raw_uint>(glass.pieceWordCount);

            if (cellBitsCount > 0u)
                glass.cellBits = m_memory.Alloc<raw_uint>(cellBitsCount);
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    [[nodiscard]] G_GlassData* LoadGlassData(const BspReader& reader)
    {
        auto& memory = reader.m_memory;
        const auto data = reader.Record<DiskGlassData>(LumpType::LUMP_GAME_GLASS_DATA);
        if (!data)
            throw BspLoadException("missing glass data");

        auto* glass = memory.Alloc<G_GlassData>();
        glass->damageToWeaken = data->damageToWeaken;
        glass->damageToDestroy = data->damageToDestroy;

        size_t count;
        glass->glassPieces = reader.AllocLump<G_GlassPiece>(LumpType::LUMP_GAME_GLASS_PIECES, count);
        glass->pieceCount = static_cast<unsigned>(count);

        const auto names = reader.Records<DiskGlassName>(LumpType::LUMP_GAME_GLASS_NAMES);
        const auto pieceIndices = reader.Records<unsigned short>(LumpType::LUMP_GAME_GLASS_NAME_PIECES);
        glass->glassNameCount = static_cast<unsigned>(names.size());
        if (!names.empty())
        {
            glass->glassNames = memory.Alloc<G_GlassName>(names.size());
            for (auto i = 0uz; i < names.size(); i++)
            {
                const auto& record = names[i];
                auto& name = glass->glassNames[i];
                name.nameStr = const_cast<char*>(reader.Dup(record.nameStr));
                name.name = record.name;
                name.pieceCount = record.pieceCount;
                name.pieceIndices = reader.Slice(pieceIndices, record.firstPieceIndex, record.pieceCount, "Glass name piece indices");
            }
        }

        if (!glass->glassNames && glass->pieceCount > 0u)
            glass->glassNames = memory.Alloc<G_GlassName>(1u);

        std::memcpy(glass->pad, data->pad, sizeof(glass->pad));

        return glass;
    }

    class GlassWorldLoader final : public AssetCreator<AssetGlassWorld>
    {
    public:
        GlassWorldLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* asset = m_memory.Alloc<GlassWorld>();
            asset->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetGlassWorld> registration(assetName, asset);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto header = reader.Record<DiskGameHeader>(LumpType::LUMP_GAME_HEADER);
                if (!header || !header->hasGlassWorld)
                    return AssetCreationResult::NoAction();

                asset->g_glassData = header->hasGlassData ? LoadGlassData(reader) : nullptr;
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create glassworld \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class PathDataLoader final : public AssetCreator<AssetPathData>
    {
    public:
        PathDataLoader(MemoryManager& memory, ISearchPath& searchPath, Zone& zone)
            : m_memory(memory),
              m_search_path(searchPath),
              m_zone(zone)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* asset = m_memory.Alloc<PathData>();
            asset->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetPathData> registration(assetName, asset);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto header = reader.Record<DiskGameHeader>(LumpType::LUMP_GAME_HEADER);
                if (!header || !header->hasPathData)
                    return AssetCreationResult::NoAction();

                LoadPathData(reader, *asset, registration);
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create pathdata \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        [[nodiscard]] ScriptString ScriptStr(const BspReader& reader, const uint32_t offset, GenericAssetRegistration& registration) const
        {
            const auto* value = reader.String(offset);
            if (!value)
                return 0;

            const auto scriptString = m_zone.m_script_strings.AddOrGetScriptString(value);
            registration.AddScriptString(scriptString);

            return static_cast<ScriptString>(scriptString);
        }

        void LoadPathData(const BspReader& reader, PathData& path, GenericAssetRegistration& registration) const
        {
            const auto header = reader.Record<DiskPathHeader>(LumpType::LUMP_PATH_HEADER);
            if (!header)
                throw BspLoadException("missing path data");

            const auto nodes = reader.Records<DiskPathNode>(LumpType::LUMP_PATH_NODES);
            const auto links = reader.Records<pathlink_s>(LumpType::LUMP_PATH_LINKS);
            path.nodeCount = static_cast<unsigned>(nodes.size());
            if (!nodes.empty())
            {
                path.nodes = m_memory.Alloc<pathnode_t>(nodes.size());
                for (auto i = 0uz; i < nodes.size(); i++)
                {
                    const auto& record = nodes[i];
                    auto& c = path.nodes[i].constant;
                    auto& d = path.nodes[i].dynamic;

                    c.type = static_cast<nodeType>(record.type);
                    c.spawnflags = record.spawnflags;
                    c.targetname = ScriptStr(reader, record.targetname, registration);
                    c.script_linkName = ScriptStr(reader, record.script_linkName, registration);
                    c.script_noteworthy = ScriptStr(reader, record.script_noteworthy, registration);
                    c.target = ScriptStr(reader, record.target, registration);
                    c.animscript = ScriptStr(reader, record.animscript, registration);
                    c.animscriptfunc = record.animscriptfunc;
                    std::memcpy(c.vOrigin, record.vOrigin, sizeof(c.vOrigin));
                    c.fAngle = record.fAngle;
                    std::memcpy(c.forward, record.forward, sizeof(c.forward));
                    std::memcpy(&c.minUseDistSq, &record.minUseDistSq, sizeof(c.minUseDistSq));
                    c.error = static_cast<PathNodeErrorCode>(record.error);
                    c.wOverlapNode[0] = record.wOverlapNode[0];
                    c.wOverlapNode[1] = record.wOverlapNode[1];
                    c.totalLinkCount = static_cast<unsigned short>(record.linkCount);
                    c.Links = reader.Slice(links, record.firstLink, record.linkCount, "Path node links");

                    d.iFreeTime = record.iFreeTime;
                    std::memcpy(d.iValidTime, record.iValidTime, sizeof(d.iValidTime));
                    std::memcpy(d.dangerousNodeTime, record.dangerousNodeTime, sizeof(d.dangerousNodeTime));
                    d.inPlayerLOSTime = record.inPlayerLOSTime;
                    d.wLinkCount = record.wLinkCount;
                    d.wOverlapCount = record.wOverlapCount;
                    d.turretEntNumber = record.turretEntNumber;
                    d.userCount = record.userCount;
                    d.hasBadPlaceLink = record.hasBadPlaceLink != 0u;
                }
            }

            size_t count;
            path.chainNodeCount = header->chainNodeCount;
            path.chainNodeForNode = reader.AllocLump<unsigned short>(LumpType::LUMP_PATH_CHAIN_NODE_FOR_NODE, count);
            path.nodeForChainNode = reader.AllocLump<unsigned short>(LumpType::LUMP_PATH_NODE_FOR_CHAIN_NODE, count);

            path.visBytes = header->visBytes;
            path.pathVis =
                reader.AllocLump<unsigned char>(LumpType::LUMP_PATH_VIS, path.visBytes > 0 ? static_cast<size_t>(path.visBytes) : 0uz, "path vis bytes");

            const auto trees = reader.Records<DiskPathNodeTree>(LumpType::LUMP_PATH_NODE_TREES);
            const auto treeNodes = reader.Records<unsigned short>(LumpType::LUMP_PATH_NODE_TREE_NODES);
            path.nodeTreeCount = header->nodeTreeCount;
            const auto treeCount = path.nodeTreeCount > 0 ? static_cast<size_t>(path.nodeTreeCount) : 0uz;
            if (treeCount > trees.size())
                throw BspLoadException(std::format("{} node trees but only {} node tree records", treeCount, trees.size()));

            path.nodeTree = treeCount > 0uz ? m_memory.Alloc<pathnode_tree_t>(treeCount) : nullptr;
            for (auto i = 0uz; i < treeCount; i++)
                LoadNodeTree(reader, trees, treeNodes, i, path.nodeTree[i], path, 0u);

            if (!path.nodes)
                path.nodes = m_memory.Alloc<pathnode_t>(1u);
            path.basenodes = m_memory.Alloc<pathbasenode_t>(std::max(path.nodeCount, 1u));
        }

        void LoadNodeTree(const BspReader& reader,
                          const std::vector<DiskPathNodeTree>& trees,
                          const std::vector<unsigned short>& treeNodes,
                          const size_t recordIndex,
                          pathnode_tree_t& tree,
                          const PathData& path,
                          const unsigned depth) const
        {
            if (depth > trees.size())
                throw BspLoadException("path node tree has a cycle");

            const auto& record = trees[recordIndex];
            tree.axis = record.axis;
            tree.dist = record.dist;

            if (tree.axis < 0)
            {
                tree.u.s.nodeCount = record.first;
                tree.u.s.nodes = reader.Slice(
                    treeNodes, static_cast<uint32_t>(record.second), record.first > 0 ? static_cast<size_t>(record.first) : 0uz, "Path node tree nodes");
                return;
            }

            const int32_t children[2]{record.first, record.second};
            for (auto i = 0u; i < 2u; i++)
            {
                if (children[i] < 0)
                {
                    tree.u.child[i] = nullptr;
                    continue;
                }

                const auto childIndex = static_cast<size_t>(children[i]);
                if (childIndex >= trees.size())
                    throw BspLoadException(std::format("path node tree child {} is out of bounds", childIndex));

                if (childIndex < static_cast<size_t>(path.nodeTreeCount))
                {
                    tree.u.child[i] = path.nodeTree + childIndex;
                    continue;
                }

                tree.u.child[i] = m_memory.Alloc<pathnode_tree_t>();
                LoadNodeTree(reader, trees, treeNodes, childIndex, *tree.u.child[i], path, depth + 1u);
            }
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
        Zone& m_zone;
    };

    class VehicleTrackLoader final : public AssetCreator<AssetVehicleTrack>
    {
    public:
        VehicleTrackLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* asset = m_memory.Alloc<VehicleTrack>();
            asset->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetVehicleTrack> registration(assetName, asset);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto header = reader.Record<DiskGameHeader>(LumpType::LUMP_GAME_HEADER);
                if (!header || !header->hasVehicleTrack)
                    return AssetCreationResult::NoAction();

                LoadVehicleTrack(reader, *asset);
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create vehicletrack \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        void LoadVehicleTrack(const BspReader& reader, VehicleTrack& track) const
        {
            const auto segments = reader.Records<DiskVehicleSegment>(LumpType::LUMP_VEHICLE_SEGMENTS);
            const auto sectors = reader.Records<DiskVehicleSector>(LumpType::LUMP_VEHICLE_SECTORS);
            const auto obstacles = reader.Records<VehicleTrackObstacle>(LumpType::LUMP_VEHICLE_OBSTACLES);
            const auto branches = reader.Records<int32_t>(LumpType::LUMP_VEHICLE_BRANCHES);

            track.segmentCount = static_cast<unsigned>(segments.size());
            if (segments.empty())
                return;

            track.segments = m_memory.Alloc<VehicleTrackSegment>(segments.size());
            for (auto i = 0uz; i < segments.size(); i++)
            {
                const auto& record = segments[i];
                auto& segment = track.segments[i];

                segment.targetName = reader.Dup(record.targetName);
                segment.sectorCount = record.sectorCount;
                if (record.firstSector > sectors.size() || record.sectorCount > sectors.size() - record.firstSector)
                    throw BspLoadException(std::format("vehicle track segment {} sectors are out of bounds", i));

                segment.sectors = record.sectorCount > 0u ? m_memory.Alloc<VehicleTrackSector>(record.sectorCount) : nullptr;
                for (auto sectorIndex = 0u; sectorIndex < record.sectorCount; sectorIndex++)
                {
                    const auto& sectorRecord = sectors[record.firstSector + sectorIndex];
                    auto& sector = segment.sectors[sectorIndex];
                    std::memcpy(sector.startEdgeDir, sectorRecord.startEdgeDir, sizeof(sector.startEdgeDir));
                    sector.startEdgeDist = sectorRecord.startEdgeDist;
                    std::memcpy(sector.leftEdgeDir, sectorRecord.leftEdgeDir, sizeof(sector.leftEdgeDir));
                    sector.leftEdgeDist = sectorRecord.leftEdgeDist;
                    std::memcpy(sector.rightEdgeDir, sectorRecord.rightEdgeDir, sizeof(sector.rightEdgeDir));
                    sector.rightEdgeDist = sectorRecord.rightEdgeDist;
                    sector.sectorLength = sectorRecord.sectorLength;
                    sector.sectorWidth = sectorRecord.sectorWidth;
                    sector.totalPriorLength = sectorRecord.totalPriorLength;
                    sector.totalFollowingLength = sectorRecord.totalFollowingLength;
                    sector.obstacleCount = sectorRecord.obstacleCount;
                    sector.obstacles = reader.Slice(obstacles, sectorRecord.firstObstacle, sectorRecord.obstacleCount, "Vehicle track obstacles");
                }

                std::memcpy(segment.endEdgeDir, record.endEdgeDir, sizeof(segment.endEdgeDir));
                segment.endEdgeDist = record.endEdgeDist;
                segment.totalLength = record.totalLength;
            }

            for (auto i = 0uz; i < segments.size(); i++)
            {
                const auto& record = segments[i];
                auto& segment = track.segments[i];
                segment.nextBranchesCount = record.nextBranchCount;
                segment.nextBranches = LoadBranches(branches, record.firstNextBranch, record.nextBranchCount, track);
                segment.prevBranchesCount = record.prevBranchCount;
                segment.prevBranches = LoadBranches(branches, record.firstPrevBranch, record.prevBranchCount, track);
            }
        }

        [[nodiscard]] VehicleTrackSegment**
            LoadBranches(const std::vector<int32_t>& branches, const uint32_t first, const uint32_t count, const VehicleTrack& track) const
        {
            if (first > branches.size() || count > branches.size() - first)
                throw BspLoadException("vehicle track branches are out of bounds");

            if (count == 0u)
                return nullptr;

            auto* out = m_memory.Alloc<VehicleTrackSegment*>(count);
            for (auto i = 0u; i < count; i++)
            {
                const auto index = branches[first + i];
                if (index < 0)
                {
                    out[i] = nullptr;
                    continue;
                }

                if (static_cast<unsigned>(index) >= track.segmentCount)
                    throw BspLoadException(std::format("vehicle track branch {} is out of bounds", index));

                out[i] = &track.segments[index];
            }

            return out;
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class GfxWorldLoader final : public AssetCreator<AssetGfxWorld>
    {
    public:
        GfxWorldLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* gfxWorld = m_memory.Alloc<GfxWorld>();
            gfxWorld->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetGfxWorld> registration(assetName, gfxWorld);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto header = reader.Record<DiskGfxHeader>(LumpType::LUMP_GFX_HEADER);
                if (!header)
                    return AssetCreationResult::NoAction();

                if (!Load(reader, *header, *gfxWorld))
                    return AssetCreationResult::Failure();
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create gfxworld \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        bool Load(const BspReader& reader, const DiskGfxHeader& header, GfxWorld& world) const
        {
            world.baseName = reader.Dup(header.baseName);
            world.checksum = header.checksum;
            world.mapVtxChecksum = header.mapVtxChecksum;
            FromDisk(header.bounds, world.bounds);
            world.fogTypesAllowed = static_cast<unsigned char>(header.fogTypesAllowed);
            world.sortKeyLitDecal = header.sortKeyLitDecal;
            world.sortKeyEffectDecal = header.sortKeyEffectDecal;
            world.sortKeyEffectAuto = header.sortKeyEffectAuto;
            world.sortKeyDistortion = header.sortKeyDistortion;
            world.primaryLightCount = header.primaryLightCount;
            world.lastSunPrimaryLightIndex = header.lastSunPrimaryLightIndex;

            auto success = LoadSkies(reader, world);

            world.dpvsPlanes.cellCount = header.cellCount;
            if (reader.Has(LumpType::LUMP_DPVS_PLANES))
                world.dpvsPlanes.planes = reader.Planes(LumpType::LUMP_DPVS_PLANES, LumpType::LUMP_DPVS_PLANE_TYPES, world.planeCount);
            else
                world.dpvsPlanes.planes = reader.Planes(LumpType::LUMP_PLANES, LumpType::LUMP_PLANE_TYPES, world.planeCount);

            size_t count;
            world.dpvsPlanes.nodes = reader.AllocLump<unsigned short>(LumpType::LUMP_GFX_DPVS_NODES, count);
            world.nodeCount = static_cast<int>(count);

            LoadCells(reader, world);
            success = LoadDraw(reader, header, world.draw) && success;
            LoadLightGrid(reader, header, world.lightGrid);

            const auto models = reader.Records<DiskBrushModel>(LumpType::LUMP_GFX_MODELS);
            world.modelCount = static_cast<int>(models.size());
            if (!models.empty())
            {
                world.models = m_memory.Alloc<GfxBrushModel>(models.size());
                for (auto i = 0uz; i < models.size(); i++)
                {
                    FromDisk(models[i].bounds, world.models[i].bounds);
                    world.models[i].radius = models[i].radius;
                    world.models[i].surfaceCount = models[i].surfaceCount;
                    world.models[i].startSurfIndex = models[i].startSurfIndex;
                    world.models[i].surfaceCountNoDecal = models[i].surfaceCountNoDecal;
                }
            }

            const auto materialMemory = reader.Records<DiskMaterialMemory>(LumpType::LUMP_GFX_MATERIAL_MEMORY);
            world.materialMemoryCount = static_cast<int>(materialMemory.size());
            if (!materialMemory.empty())
            {
                world.materialMemory = m_memory.Alloc<MaterialMemory>(materialMemory.size());
                for (auto i = 0uz; i < materialMemory.size(); i++)
                {
                    success = reader.Reference<AssetMaterial>(materialMemory[i].material, world.materialMemory[i].material, "material") && success;
                    world.materialMemory[i].memory = materialMemory[i].memory;
                }
            }

            success = LoadSun(reader, world.sun) && success;

            std::memcpy(world.outdoorLookupMatrix, header.outdoorLookupMatrix, sizeof(world.outdoorLookupMatrix));
            success = reader.GeneratedImage(header.outdoorImage, world.outdoorImage, TS_FUNCTION, IMG_CATEGORY_AUTO_GENERATED) && success;

            LoadShadowGeometry(reader, world);
            LoadLightRegions(reader, world);
            success = LoadDpvsStatic(reader, header, world) && success;

            std::memcpy(world.dpvsDyn.dynEntClientWordCount, header.dynEntClientWordCount, sizeof(world.dpvsDyn.dynEntClientWordCount));
            std::memcpy(world.dpvsDyn.dynEntClientCount, header.dynEntClientCount, sizeof(world.dpvsDyn.dynEntClientCount));

            world.heroOnlyLights = reader.AllocLump<GfxHeroOnlyLight>(LumpType::LUMP_GFX_HERO_ONLY_LIGHTS, count);
            world.heroOnlyLightCount = static_cast<unsigned>(count);

            AllocRuntimeData(world);

            return success;
        }

        bool LoadSkies(const BspReader& reader, GfxWorld& world) const
        {
            const auto skies = reader.Records<DiskSky>(LumpType::LUMP_GFX_SKIES);
            const auto startSurfs = reader.Records<int>(LumpType::LUMP_GFX_SKY_START_SURFS);

            world.skyCount = static_cast<int>(skies.size());
            if (skies.empty())
                return true;

            auto success = true;
            world.skies = m_memory.Alloc<GfxSky>(skies.size());
            for (auto i = 0uz; i < skies.size(); i++)
            {
                const auto& record = skies[i];
                auto& sky = world.skies[i];
                sky.skySurfCount = static_cast<int>(record.startSurfCount);
                sky.skyStartSurfs = reader.Slice(startSurfs, record.firstStartSurf, record.startSurfCount, "Sky start surfaces");
                sky.skySamplerState = static_cast<unsigned char>(record.samplerState);

                const auto* imageName = reader.String(record.image);
                const auto newImage = imageName && !reader.m_context.GetZone().m_pools.GetAssetOrAssetReference(AssetImage::EnumEntry, imageName);
                success = reader.Reference<AssetImage>(record.image, sky.skyImage, "skyImage") && success;
                if (newImage && sky.skyImage)
                {
                    sky.skyImage->semantic = TS_COLOR_MAP;
                    if (image::LinkerDelaysPixelsIW5(reader.m_context.GetZone()))
                        sky.skyImage->flags |= 4u;
                }
            }

            return success;
        }

        void LoadCells(const BspReader& reader, GfxWorld& world) const
        {
            const auto cells = reader.Records<DiskCell>(LumpType::LUMP_GFX_CELLS);
            const auto cellCount = world.dpvsPlanes.cellCount > 0 ? static_cast<size_t>(world.dpvsPlanes.cellCount) : 0uz;
            if (cells.size() != cellCount)
                throw BspLoadException(std::format("{} cells but the planes have {}", cells.size(), cellCount));

            if (cellCount == 0uz)
                return;

            const auto portals = reader.Records<DiskPortal>(LumpType::LUMP_GFX_PORTALS);
            const auto portalVerts = reader.Records<vec3_t>(LumpType::LUMP_PORTALVERTS);
            const auto probes = reader.Records<unsigned char>(LumpType::LUMP_GFX_CELL_PROBES);
            const auto probeReferences = reader.Records<unsigned char>(LumpType::LUMP_GFX_CELL_PROBE_REFERENCES);
            const auto trees = reader.Records<DiskAabbTree>(LumpType::LUMP_GFX_AABB_TREES);
            const auto smodelIndexes = reader.Records<StaticModelIndex>(LumpType::LUMP_GFX_AABB_SMODEL_INDEXES);

            world.cells = m_memory.Alloc<GfxCell>(cellCount);
            world.aabbTrees = m_memory.Alloc<GfxCellTree128>(cellCount);
            world.aabbTreeCounts = m_memory.Alloc<int>(cellCount);

            std::vector<StaticModelIndex*> owners;
            for (auto i = 0uz; i < cellCount; i++)
            {
                const auto& record = cells[i];
                auto& cell = world.cells[i];

                FromDisk(record.bounds, cell.bounds);

                if (record.firstPortal > portals.size() || record.portalCount > portals.size() - record.firstPortal)
                    throw BspLoadException(std::format("cell {} portals are out of bounds", i));

                cell.portalCount = static_cast<int>(record.portalCount);
                cell.portals = record.portalCount > 0u ? m_memory.Alloc<GfxPortal>(record.portalCount) : nullptr;
                for (auto portalIndex = 0u; portalIndex < record.portalCount; portalIndex++)
                {
                    const auto& portalRecord = portals[record.firstPortal + portalIndex];
                    auto& portal = cell.portals[portalIndex];
                    std::memcpy(portal.plane.coeffs, portalRecord.plane, sizeof(portal.plane.coeffs));
                    portal.cellIndex = static_cast<unsigned short>(portalRecord.cellIndex);
                    std::memcpy(portal.hullAxis, portalRecord.hullAxis, sizeof(portal.hullAxis));
                    portal.vertexCount = static_cast<unsigned char>(portalRecord.vertexCount);
                    portal.vertices = reader.Slice(portalVerts, portalRecord.firstVertex, portalRecord.vertexCount, "Portal vertices");
                }

                cell.reflectionProbeCount = static_cast<unsigned char>(record.probeCount);
                cell.reflectionProbes = reader.Slice(probes, record.firstProbe, record.probeCount, "Cell reflection probes");
                cell.reflectionProbeReferenceCount = static_cast<unsigned char>(record.probeReferenceCount);
                cell.reflectionProbeReferences =
                    reader.Slice(probeReferences, record.firstProbeReference, record.probeReferenceCount, "Cell reflection probe references");

                if (record.firstAabbTree > trees.size() || record.aabbTreeCount > trees.size() - record.firstAabbTree)
                    throw BspLoadException(std::format("cell {} aabb trees are out of bounds", i));

                world.aabbTreeCounts[i] = static_cast<int>(record.aabbTreeCount);
                world.aabbTrees[i].aabbTree = record.aabbTreeCount > 0u ? m_memory.Alloc<GfxAabbTree>(record.aabbTreeCount) : nullptr;
                for (auto treeIndex = 0u; treeIndex < record.aabbTreeCount; treeIndex++)
                {
                    const auto& treeRecord = trees[record.firstAabbTree + treeIndex];
                    auto& tree = world.aabbTrees[i].aabbTree[treeIndex];
                    FromDisk(treeRecord.bounds, tree.bounds);
                    tree.childCount = treeRecord.childCount;
                    tree.surfaceCount = treeRecord.surfaceCount;
                    tree.startSurfIndex = treeRecord.startSurfIndex;
                    tree.surfaceCountNoDecal = treeRecord.surfaceCountNoDecal;
                    tree.startSurfIndexNoDecal = treeRecord.startSurfIndexNoDecal;
                    tree.childrenOffset = treeRecord.childrenOffset;
                    tree.smodelIndexCount = treeRecord.smodelIndexCount;

                    if (treeRecord.smodelIndexOwner >= 0)
                    {
                        if (static_cast<size_t>(treeRecord.smodelIndexOwner) >= owners.size())
                            throw BspLoadException(std::format("aabb tree static model owner {} is out of bounds", treeRecord.smodelIndexOwner));

                        tree.smodelIndexes = owners[treeRecord.smodelIndexOwner] + treeRecord.smodelIndexOffset;
                        continue;
                    }

                    tree.smodelIndexes = reader.Slice(smodelIndexes, treeRecord.smodelIndexOffset, treeRecord.smodelIndexCount, "Aabb tree static models");
                    if (tree.smodelIndexes)
                        owners.emplace_back(tree.smodelIndexes);
                }
            }
        }

        bool LoadDraw(const BspReader& reader, const DiskGfxHeader& header, GfxWorldDraw& draw) const
        {
            auto success = true;

            const auto probes = reader.Records<DiskReflectionProbe>(LumpType::LUMP_GFX_REFLECTION_PROBES);
            draw.reflectionProbeCount = static_cast<unsigned>(probes.size());
            if (!probes.empty())
            {
                draw.reflectionProbes = m_memory.Alloc<GfxImage*>(probes.size());
                draw.reflectionProbeOrigins = m_memory.Alloc<GfxReflectionProbe>(probes.size());
                for (auto i = 0uz; i < probes.size(); i++)
                {
                    if (probes[i].image != NO_STRING)
                        success = reader.GeneratedImage(probes[i].image, draw.reflectionProbes[i], TS_FUNCTION, IMG_CATEGORY_AUTO_GENERATED) && success;
                    std::memcpy(draw.reflectionProbeOrigins[i].origin, probes[i].origin, sizeof(draw.reflectionProbeOrigins[i].origin));
                }
            }

            const auto probeReferences = reader.Records<DiskProbeReference>(LumpType::LUMP_GFX_PROBE_REFERENCES);
            draw.reflectionProbeReferenceCount = static_cast<unsigned>(probeReferences.size());
            if (!probeReferences.empty())
            {
                draw.reflectionProbeReferenceOrigins = m_memory.Alloc<GfxReflectionProbeReferenceOrigin>(probeReferences.size());
                draw.reflectionProbeReferences = m_memory.Alloc<GfxReflectionProbeReference>(probeReferences.size());
                for (auto i = 0uz; i < probeReferences.size(); i++)
                {
                    std::memcpy(draw.reflectionProbeReferenceOrigins[i].origin, probeReferences[i].origin, sizeof(probeReferences[i].origin));
                    draw.reflectionProbeReferences[i].index = static_cast<unsigned char>(probeReferences[i].index);
                }
            }

            const auto lightmaps = reader.Records<DiskLightmap>(LumpType::LUMP_GFX_LIGHTMAPS);
            draw.lightmapCount = static_cast<int>(lightmaps.size());
            if (!lightmaps.empty())
            {
                draw.lightmaps = m_memory.Alloc<GfxLightmapArray>(lightmaps.size());
                for (auto i = 0uz; i < lightmaps.size(); i++)
                {
                    success = reader.GeneratedImage(lightmaps[i].primary, draw.lightmaps[i].primary, TS_FUNCTION, IMG_CATEGORY_LIGHTMAP) && success;
                    success = reader.GeneratedImage(lightmaps[i].secondary, draw.lightmaps[i].secondary, TS_FUNCTION, IMG_CATEGORY_LIGHTMAP) && success;
                }
            }

            success = reader.Reference<AssetImage>(header.lightmapOverridePrimary, draw.lightmapOverridePrimary, "lightmapOverridePrimary") && success;
            success = reader.Reference<AssetImage>(header.lightmapOverrideSecondary, draw.lightmapOverrideSecondary, "lightmapOverrideSecondary") && success;

            size_t count;
            draw.vd.vertices = reader.AllocLump<GfxWorldVertex>(LumpType::LUMP_GFX_VERTICES, count);
            draw.vertexCount = static_cast<unsigned>(count);
            draw.vld.data = reader.AllocLump<unsigned char>(LumpType::LUMP_VERTEX_LAYER_DATA, count);
            draw.vertexLayerDataSize = static_cast<unsigned>(count);
            draw.indices = reader.AllocLump<r_index_t>(LumpType::LUMP_LAYERED_INDICES, count);
            draw.indexCount = static_cast<unsigned>(count);

            return success;
        }

        void LoadLightGrid(const BspReader& reader, const DiskGfxHeader& header, GfxLightGrid& grid) const
        {
            grid.hasLightRegions = header.lightGridHasLightRegions != 0u;
            grid.useSkyForLowZ = header.lightGridUseSkyForLowZ != 0u;
            grid.lastSunPrimaryLightIndex = header.lightGridLastSunPrimaryLightIndex;

            const auto gridHeader = reader.Records<std::byte>(LumpType::LUMP_LIGHTGRID_HEADER);
            constexpr auto fixedSize = sizeof(grid.mins) + sizeof(grid.maxs) + sizeof(grid.rowAxis) + sizeof(grid.colAxis);
            if (gridHeader.size() < fixedSize)
                throw BspLoadException("light grid header is too small");

            auto offset = 0uz;
            const auto read = [&gridHeader, &offset](void* out, const size_t size)
            {
                std::memcpy(out, gridHeader.data() + offset, size);
                offset += size;
            };
            read(grid.mins, sizeof(grid.mins));
            read(grid.maxs, sizeof(grid.maxs));
            read(&grid.rowAxis, sizeof(grid.rowAxis));
            read(&grid.colAxis, sizeof(grid.colAxis));

            if (grid.rowAxis > 2u || grid.colAxis > 2u)
                throw BspLoadException("light grid has an invalid axis");

            const auto rowCount =
                grid.maxs[grid.rowAxis] >= grid.mins[grid.rowAxis] ? static_cast<size_t>(grid.maxs[grid.rowAxis] - grid.mins[grid.rowAxis]) + 1uz : 0uz;
            if (gridHeader.size() - offset != rowCount * sizeof(uint16_t))
                throw BspLoadException(
                    std::format("light grid has {} row starts but spans {} rows", (gridHeader.size() - offset) / sizeof(uint16_t), rowCount));

            if (rowCount > 0uz)
            {
                grid.rowDataStart = m_memory.Alloc<unsigned short>(rowCount);
                std::memcpy(grid.rowDataStart, gridHeader.data() + offset, rowCount * sizeof(uint16_t));
            }

            size_t count;
            grid.rawRowData = reader.AllocLump<unsigned char>(LumpType::LUMP_LIGHTGRID_ROWS, count);
            grid.rawRowDataSize = static_cast<unsigned>(count);
            grid.entries = reader.AllocLump<GfxLightGridEntry>(LumpType::LUMP_LIGHTGRID_ENTRIES, count);
            grid.entryCount = static_cast<unsigned>(count);
            grid.colors = reader.AllocLump<GfxLightGridColors>(LumpType::LUMP_GFX_LIGHTGRID_COLORS, count);
            grid.colorCount = static_cast<unsigned>(count);
        }

        static bool LoadSun(const BspReader& reader, sunflare_t& sun)
        {
            const auto record = reader.Record<DiskSun>(LumpType::LUMP_GFX_SUN);
            if (!record)
                throw BspLoadException("missing sun");

            sun.hasValidData = record->hasValidData != 0u;
            sun.spriteSize = record->spriteSize;
            sun.flareMinSize = record->flareMinSize;
            sun.flareMinDot = record->flareMinDot;
            sun.flareMaxSize = record->flareMaxSize;
            sun.flareMaxDot = record->flareMaxDot;
            sun.flareMaxAlpha = record->flareMaxAlpha;
            sun.flareFadeInTime = record->flareFadeInTime;
            sun.flareFadeOutTime = record->flareFadeOutTime;
            sun.blindMinDot = record->blindMinDot;
            sun.blindMaxDot = record->blindMaxDot;
            sun.blindMaxDarken = record->blindMaxDarken;
            sun.blindFadeInTime = record->blindFadeInTime;
            sun.blindFadeOutTime = record->blindFadeOutTime;
            sun.glareMinDot = record->glareMinDot;
            sun.glareMaxDot = record->glareMaxDot;
            sun.glareMaxLighten = record->glareMaxLighten;
            sun.glareFadeInTime = record->glareFadeInTime;
            sun.glareFadeOutTime = record->glareFadeOutTime;
            std::memcpy(sun.sunFxPosition, record->sunFxPosition, sizeof(sun.sunFxPosition));

            return reader.Reference<AssetMaterial>(record->spriteMaterial, sun.spriteMaterial, "spriteMaterial")
                   && reader.Reference<AssetMaterial>(record->flareMaterial, sun.flareMaterial, "flareMaterial");
        }

        void LoadShadowGeometry(const BspReader& reader, GfxWorld& world) const
        {
            const auto geometry = reader.Records<DiskShadowGeometry>(LumpType::LUMP_GFX_SHADOW_GEOMETRY);
            if (geometry.size() != world.primaryLightCount)
                throw BspLoadException(std::format("{} shadow geometries but {} primary lights", geometry.size(), world.primaryLightCount));

            if (geometry.empty())
                return;

            const auto surfaces = reader.Records<unsigned short>(LumpType::LUMP_GFX_SHADOW_SURFACES);
            const auto smodels = reader.Records<unsigned short>(LumpType::LUMP_GFX_SHADOW_SMODELS);
            world.shadowGeom = m_memory.Alloc<GfxShadowGeometry>(geometry.size());
            for (auto i = 0uz; i < geometry.size(); i++)
            {
                auto& geom = world.shadowGeom[i];
                geom.surfaceCount = static_cast<unsigned short>(geometry[i].surfaceCount);
                geom.sortedSurfIndex = reader.Slice(surfaces, geometry[i].firstSurface, geometry[i].surfaceCount, "Shadow geometry surfaces");
                geom.smodelCount = static_cast<unsigned short>(geometry[i].smodelCount);
                geom.smodelIndex = reader.Slice(smodels, geometry[i].firstSmodel, geometry[i].smodelCount, "Shadow geometry static models");
            }
        }

        void LoadLightRegions(const BspReader& reader, GfxWorld& world) const
        {
            const auto regions = reader.Records<DiskLightRegion>(LumpType::LUMP_GFX_LIGHT_REGIONS);
            if (regions.size() != world.primaryLightCount)
                throw BspLoadException(std::format("{} light regions but {} primary lights", regions.size(), world.primaryLightCount));

            if (regions.empty())
                return;

            const auto hulls = reader.Records<DiskLightRegionHull>(LumpType::LUMP_GFX_LIGHT_REGION_HULLS);
            const auto axes = reader.Records<GfxLightRegionAxis>(LumpType::LUMP_GFX_LIGHT_REGION_AXES);
            world.lightRegion = m_memory.Alloc<GfxLightRegion>(regions.size());
            for (auto i = 0uz; i < regions.size(); i++)
            {
                const auto& record = regions[i];
                auto& region = world.lightRegion[i];
                if (record.firstHull > hulls.size() || record.hullCount > hulls.size() - record.firstHull)
                    throw BspLoadException(std::format("light region {} hulls are out of bounds", i));

                region.hullCount = record.hullCount;
                region.hulls = record.hullCount > 0u ? m_memory.Alloc<GfxLightRegionHull>(record.hullCount) : nullptr;
                for (auto hullIndex = 0u; hullIndex < record.hullCount; hullIndex++)
                {
                    const auto& hullRecord = hulls[record.firstHull + hullIndex];
                    auto& hull = region.hulls[hullIndex];
                    std::memcpy(hull.kdopMidPoint, hullRecord.kdopMidPoint, sizeof(hull.kdopMidPoint));
                    std::memcpy(hull.kdopHalfSize, hullRecord.kdopHalfSize, sizeof(hull.kdopHalfSize));
                    hull.axisCount = hullRecord.axisCount;
                    hull.axis = reader.Slice(axes, hullRecord.firstAxis, hullRecord.axisCount, "Light region axes");
                }
            }
        }

        bool LoadDpvsStatic(const BspReader& reader, const DiskGfxHeader& header, GfxWorld& world) const
        {
            auto& dpvs = world.dpvs;
            dpvs.smodelCount = header.smodelCount;
            dpvs.staticSurfaceCount = header.staticSurfaceCount;
            dpvs.staticSurfaceCountNoDecal = header.staticSurfaceCountNoDecal;
            dpvs.litOpaqueSurfsBegin = header.litOpaqueSurfsBegin;
            dpvs.litOpaqueSurfsEnd = header.litOpaqueSurfsEnd;
            dpvs.litTransSurfsBegin = header.litTransSurfsBegin;
            dpvs.litTransSurfsEnd = header.litTransSurfsEnd;
            dpvs.shadowCasterSurfsBegin = header.shadowCasterSurfsBegin;
            dpvs.shadowCasterSurfsEnd = header.shadowCasterSurfsEnd;
            dpvs.emissiveSurfsBegin = header.emissiveSurfsBegin;
            dpvs.emissiveSurfsEnd = header.emissiveSurfsEnd;
            dpvs.smodelVisDataCount = header.smodelVisDataCount;
            dpvs.surfaceVisDataCount = header.surfaceVisDataCount;

            dpvs.sortedSurfIndex = reader.AllocLump<unsigned short>(
                LumpType::LUMP_GFX_SORTED_SURFACES, static_cast<size_t>(dpvs.staticSurfaceCount) + dpvs.staticSurfaceCountNoDecal, "sorted surfaces");

            const auto smodelInsts = reader.Records<GfxStaticModelInst>(LumpType::LUMP_GFX_SMODEL_INSTS);
            if (smodelInsts.size() != dpvs.smodelCount)
                throw BspLoadException(std::format("{} static model instances but {} static models", smodelInsts.size(), dpvs.smodelCount));
            dpvs.smodelInsts = reader.Alloc(smodelInsts.data(), smodelInsts.size());

            auto success = true;

            const auto surfaces = reader.Records<DiskSurface>(LumpType::LUMP_GFX_SURFACES);
            world.surfaceCount = static_cast<unsigned>(surfaces.size());
            if (!surfaces.empty())
            {
                dpvs.surfaces = m_memory.Alloc<GfxSurface>(surfaces.size());
                for (auto i = 0uz; i < surfaces.size(); i++)
                {
                    const auto& record = surfaces[i];
                    auto& surface = dpvs.surfaces[i];
                    surface.tris.vertexLayerData = record.vertexLayerData;
                    surface.tris.firstVertex = record.firstVertex;
                    surface.tris.vertexCount = record.vertexCount;
                    surface.tris.triCount = record.triCount;
                    surface.tris.baseIndex = record.baseIndex;
                    surface.laf.packed = record.laf;
                    success = reader.Reference<AssetMaterial>(record.material, surface.material, "material") && success;
                }
            }

            const auto surfacesBounds = reader.Records<GfxSurfaceBounds>(LumpType::LUMP_GFX_SURFACE_BOUNDS);
            if (surfacesBounds.size() != world.surfaceCount)
                throw BspLoadException(std::format("{} surface bounds but {} surfaces", surfacesBounds.size(), world.surfaceCount));
            dpvs.surfacesBounds = reader.Alloc(surfacesBounds.data(), surfacesBounds.size());

            const auto drawInsts = reader.Records<DiskStaticModelDrawInst>(LumpType::LUMP_GFX_SMODEL_DRAW_INSTS);
            if (drawInsts.size() != dpvs.smodelCount)
                throw BspLoadException(std::format("{} static model draw instances but {} static models", drawInsts.size(), dpvs.smodelCount));

            if (!drawInsts.empty())
            {
                dpvs.smodelDrawInsts = m_memory.Alloc<GfxStaticModelDrawInst>(drawInsts.size());
                for (auto i = 0uz; i < drawInsts.size(); i++)
                {
                    const auto& record = drawInsts[i];
                    auto& inst = dpvs.smodelDrawInsts[i];
                    std::memcpy(inst.placement.origin, record.origin, sizeof(inst.placement.origin));
                    std::memcpy(inst.placement.axis, record.axis, sizeof(inst.placement.axis));
                    inst.placement.scale = record.scale;
                    inst.cullDist = record.cullDist;
                    inst.lightingHandle = record.lightingHandle;
                    inst.reflectionProbeIndex = record.reflectionProbeIndex;
                    inst.primaryLightIndex = record.primaryLightIndex;
                    inst.flags = record.flags;
                    inst.firstMtlSkinIndex = record.firstMtlSkinIndex;
                    inst.groundLighting.packed = record.groundLighting;
                    std::memcpy(inst.cacheId, record.cacheId, sizeof(inst.cacheId));
                    success = reader.Reference<AssetXModel>(record.model, inst.model, "model") && success;
                }
            }

            return success;
        }

        void AllocRuntimeData(GfxWorld& gfxWorld) const
        {
            const auto cellCount = static_cast<size_t>(gfxWorld.dpvsPlanes.cellCount);
            const auto cellWordCount = (cellCount + 31u) / 32u;
            const auto nonSunLightCount = gfxWorld.primaryLightCount - gfxWorld.lastSunPrimaryLightIndex - 1u;

            if (cellCount > 0u)
            {
                gfxWorld.dpvsPlanes.sceneEntCellBits = m_memory.Alloc<raw_uint>(cellCount * 0x200u);
                gfxWorld.cellCasterBits = m_memory.Alloc<raw_uint>(cellCount * cellWordCount);
            }

            const auto& dpvsDyn = gfxWorld.dpvsDyn;
            if (dpvsDyn.dynEntClientCount[0] > 0u)
            {
                gfxWorld.sceneDynModel = m_memory.Alloc<GfxSceneDynModel>(dpvsDyn.dynEntClientCount[0]);
                gfxWorld.nonSunPrimaryLightForModelDynEnt = m_memory.Alloc<raw_byte>(dpvsDyn.dynEntClientCount[0]);
            }

            if (dpvsDyn.dynEntClientCount[1] > 0u)
                gfxWorld.sceneDynBrush = m_memory.Alloc<GfxSceneDynBrush>(dpvsDyn.dynEntClientCount[1]);

            if (nonSunLightCount > 0u)
            {
                gfxWorld.primaryLightEntityShadowVis = m_memory.Alloc<raw_uint>(nonSunLightCount * 0x2000u);

                for (auto i = 0u; i < std::extent_v<decltype(gfxWorld.primaryLightDynEntShadowVis)>; i++)
                {
                    if (dpvsDyn.dynEntClientCount[i] > 0u)
                        gfxWorld.primaryLightDynEntShadowVis[i] = m_memory.Alloc<raw_uint>(dpvsDyn.dynEntClientCount[i] * nonSunLightCount);
                }
            }

            auto& draw = gfxWorld.draw;
            if (draw.reflectionProbeCount > 0u)
                draw.reflectionProbeTextures = m_memory.Alloc<GfxTexture>(draw.reflectionProbeCount);

            if (draw.lightmapCount > 0)
            {
                draw.lightmapPrimaryTextures = m_memory.Alloc<GfxTexture>(static_cast<size_t>(draw.lightmapCount));
                draw.lightmapSecondaryTextures = m_memory.Alloc<GfxTexture>(static_cast<size_t>(draw.lightmapCount));
            }

            auto& dpvs = gfxWorld.dpvs;
            for (auto i = 0u; i < std::extent_v<decltype(dpvs.smodelVisData)>; i++)
            {
                if (dpvs.smodelCount > 0u)
                    dpvs.smodelVisData[i] = m_memory.Alloc<raw_byte>(dpvs.smodelCount);
                if (dpvs.staticSurfaceCount > 0u)
                    dpvs.surfaceVisData[i] = m_memory.Alloc<raw_byte>(dpvs.staticSurfaceCount);
            }

            if (gfxWorld.surfaceCount > 0u)
                dpvs.surfaceMaterials = m_memory.Alloc<GfxDrawSurf>(gfxWorld.surfaceCount);

            if (dpvs.surfaceVisDataCount > 0u)
                dpvs.surfaceCastsSunShadow = m_memory.Alloc<raw_uint128>(dpvs.surfaceVisDataCount);

            auto& dynamic = gfxWorld.dpvsDyn;
            for (auto i = 0u; i < std::extent_v<decltype(dynamic.dynEntCellBits)>; i++)
            {
                if (dynamic.dynEntClientWordCount[i] == 0u)
                    continue;

                if (cellCount > 0u)
                    dynamic.dynEntCellBits[i] = m_memory.Alloc<raw_uint>(dynamic.dynEntClientWordCount[i] * cellCount);

                for (auto& visData : dynamic.dynEntVisData[i])
                    visData = m_memory.Alloc<raw_byte16>(32u * dynamic.dynEntClientWordCount[i]);
            }
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class AddonMapEntsLoader final : public AssetCreator<AssetAddonMapEnts>
    {
    public:
        AddonMapEntsLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto bspName = addon_map_ents::GetBspFileNameForAssetName(assetName);
            const auto* bsp = GetBspForAsset(bspName, m_search_path, context);
            if (!bsp)
                return NoBsp(bspName, m_search_path, context);

            auto* addonMapEnts = m_memory.Alloc<AddonMapEnts>();
            addonMapEnts->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetAddonMapEnts> registration(assetName, addonMapEnts);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto entities = reader.Records<char>(LumpType::LUMP_ENTITIES);
                if (entities.empty())
                    return AssetCreationResult::NoAction();

                addonMapEnts->entityString = reader.Alloc(entities.data(), entities.size());
                addonMapEnts->numEntityChars = static_cast<int>(entities.size());
                LoadTriggers(reader, addonMapEnts->trigger, LumpType::LUMP_TRIGGER_MODELS, LumpType::LUMP_TRIGGER_HULLS, LumpType::LUMP_TRIGGER_SLABS);

                const auto header = reader.Record<DiskAddonHeader>(LumpType::LUMP_ADDON_HEADER);
                if (header && header->hasInfo)
                {
                    addonMapEnts->info = m_memory.Alloc<ClipInfo>();
                    LoadClipInfo(reader, *addonMapEnts->info, nullptr);
                }

                addonMapEnts->cmodels = LoadSubModels<cmodel2_t>(reader, LumpType::LUMP_ADDON_SUBMODELS, addonMapEnts->info, addonMapEnts->numSubModels);

                const auto models = reader.Records<DiskBrushModel>(LumpType::LUMP_ADDON_MODELS);
                if (!models.empty() && models.size() != addonMapEnts->numSubModels)
                    throw BspLoadException(std::format("{} brush models but {} submodels", models.size(), addonMapEnts->numSubModels));
                if (!models.empty())
                {
                    addonMapEnts->models = m_memory.Alloc<GfxBrushModel>(models.size());
                    for (auto i = 0uz; i < models.size(); i++)
                    {
                        FromDisk(models[i].bounds, addonMapEnts->models[i].bounds);
                        addonMapEnts->models[i].radius = models[i].radius;
                        addonMapEnts->models[i].surfaceCount = models[i].surfaceCount;
                        addonMapEnts->models[i].startSurfIndex = models[i].startSurfIndex;
                        addonMapEnts->models[i].surfaceCountNoDecal = models[i].surfaceCountNoDecal;
                    }
                }
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create addonmapents \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class MapEntsLoader final : public AssetCreator<AssetMapEnts>
    {
    public:
        MapEntsLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return NoBsp(assetName, m_search_path, context);

            auto* mapEnts = m_memory.Alloc<MapEnts>();
            mapEnts->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetMapEnts> registration(assetName, mapEnts);

            try
            {
                const BspReader reader(*bsp, m_memory, context, registration);
                const auto entities = reader.Records<char>(LumpType::LUMP_ENTITIES);
                if (entities.empty())
                    return AssetCreationResult::NoAction();

                mapEnts->entityString = reader.Alloc(entities.data(), entities.size());
                mapEnts->numEntityChars = static_cast<int>(entities.size());

                LoadTriggers(reader, mapEnts->trigger, LumpType::LUMP_TRIGGER_MODELS, LumpType::LUMP_TRIGGER_HULLS, LumpType::LUMP_TRIGGER_SLABS);

                auto& client = mapEnts->clientTrigger;
                LoadTriggers(
                    reader, client.trigger, LumpType::LUMP_CLIENT_TRIGGER_MODELS, LumpType::LUMP_CLIENT_TRIGGER_HULLS, LumpType::LUMP_CLIENT_TRIGGER_SLABS);

                size_t count;
                client.clientTriggerAabbTree = reader.AllocLump<ClientTriggerAabbNode>(LumpType::LUMP_CLIENT_TRIGGER_AABB_NODES, count);
                client.numClientTriggerNodes = static_cast<unsigned short>(count);
                client.triggerString = reader.AllocLump<char>(LumpType::LUMP_CLIENT_TRIGGER_STRING, count);
                client.triggerStringLength = static_cast<unsigned>(count);

                const auto triggerCount = static_cast<size_t>(client.trigger.count);
                client.triggerStringOffsets =
                    reader.AllocLump<unsigned short>(LumpType::LUMP_CLIENT_TRIGGER_STRING_OFFSETS, triggerCount, "trigger string offsets");
                client.triggerType = reader.AllocLump<unsigned char>(LumpType::LUMP_CLIENT_TRIGGER_TYPES, triggerCount, "trigger types");
                client.origins = reader.AllocLump<vec3_t>(LumpType::LUMP_CLIENT_TRIGGER_ORIGINS, triggerCount, "trigger origins");
                client.scriptDelay = reader.AllocLump<float>(LumpType::LUMP_CLIENT_TRIGGER_SCRIPT_DELAYS, triggerCount, "trigger script delays");
                client.audioTriggers = reader.AllocLump<short>(LumpType::LUMP_CLIENT_TRIGGER_AUDIO, triggerCount, "audio triggers");
            }
            catch (const BspLoadException& e)
            {
                con::error("Could not create mapents \"{}\" from {}: {}", assetName, bsp->m_file_name, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace map_d3dbsp
{
    std::unique_ptr<AssetCreator<AssetClipMap>> CreateClipMapLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<ClipMapLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetComWorld>> CreateComWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<ComWorldLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetFxWorld>> CreateFxWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<FxWorldLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetGlassWorld>> CreateGlassWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<GlassWorldLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetPathData>> CreatePathDataLoaderIW5(MemoryManager& memory, ISearchPath& searchPath, Zone& zone)
    {
        return std::make_unique<PathDataLoader>(memory, searchPath, zone);
    }

    std::unique_ptr<AssetCreator<AssetVehicleTrack>> CreateVehicleTrackLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<VehicleTrackLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetGfxWorld>> CreateGfxWorldLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<GfxWorldLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetMapEnts>> CreateMapEntsLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<MapEntsLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetAddonMapEnts>> CreateAddonMapEntsLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<AddonMapEntsLoader>(memory, searchPath);
    }
} // namespace map_d3dbsp
