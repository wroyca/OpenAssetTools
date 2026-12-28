#include "GfxWorldConverterIW3ToIW4.h"

#include <span>
#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/ClipMapTransfer.h"
#include "Game/IW3IW4/GfxWorldTransfer.h"
#include "Game/IW3IW4/ImageTransfer.h"
#include "Game/IW3IW4/LightingTransfer.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/WaterTransfer.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW3IW4/WorldModelTransfer.h"
#include "Game/IW3IW4/XModel/XModelTransfer.h"
#include "ReflectionProbeConverterIW3ToIW4.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <vector>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr auto MAX_PROBES = 0xFFu;
        constexpr auto WORLD_FOG_PREFERENCE = std::array{1u, 3u, 2u};
        constexpr auto IW4_STATIC_MODEL_LOD_SURFACES = 16u;

        static_assert(sizeof(IW3::GfxWorldVertex) == sizeof(IW4::GfxWorldVertex));
        static_assert(sizeof(IW3::GfxLightGridEntry) == sizeof(IW4::GfxLightGridEntry));
        static_assert(sizeof(IW3::GfxLightRegionAxis) == sizeof(IW4::GfxLightRegionAxis));

        template<typename T> T* Copy(MemoryManager& memory, const T* source, const std::size_t count)
        {
            if (!source || count == 0u)
                return nullptr;
            auto* destination = memory.Alloc<T>(count);
            std::memcpy(destination, source, sizeof(T) * count);
            return destination;
        }

        std::string BaseNameOf(const std::string& bspName, const char* sourceBaseName)
        {
            constexpr std::string_view prefix = "maps/mp/";
            constexpr std::string_view suffix = ".d3dbsp";
            const auto normalized = XAssetInfoGeneric::NormalizeAssetName(bspName);
            if (normalized.starts_with(prefix) && normalized.ends_with(suffix) && normalized.size() > prefix.size() + suffix.size())
                return bspName.substr(prefix.size(), bspName.size() - prefix.size() - suffix.size());
            return sourceBaseName ? sourceBaseName : "";
        }

        std::optional<std::string> CheckLighting(const IW3::GfxWorld& world, const ConversionContext& conversion, const std::string& sourceName)
        {
            if (world.sunPrimaryLightIndex != 1u)
                return std::format("its sun is primary light {}, and IW4 converts only the IW3 layout with the sun at 1", world.sunPrimaryLightIndex);
            if (world.primaryLightCount < 2u)
                return std::format("it has {} primary lights, fewer than the empty light and the sun", world.primaryLightCount);
            if (world.reflectionProbeCount > MAX_PROBES)
                return std::format("it has {} reflection probes, and probe indices are 8 bits", world.reflectionProbeCount);
            for (auto i = 0u; i < 2u; i++)
            {
                if (world.dpvsDyn.dynEntClientWordCount[i] != (world.dpvsDyn.dynEntClientCount[i] + 31u) / 32u)
                    return std::format("its {} dynamic entity clients of list {} don't fill {} visibility words",
                                       world.dpvsDyn.dynEntClientCount[i],
                                       i,
                                       world.dpvsDyn.dynEntClientWordCount[i]);
            }
            if (world.lightmapCount > 0 && !world.lightmaps)
                return "it has lightmaps without images";
            for (auto i = 0; i < world.lightmapCount; i++)
            {
                if (!world.lightmaps[i].primary || !world.lightmaps[i].secondary)
                    return std::format("its lightmap {} lacks an image", i);
            }

            if (const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_COMWORLD, sourceName); asset && !asset->IsReference())
            {
                const auto& comWorld = *static_cast<const IW3::ComWorld*>(asset->m_ptr);
                if (comWorld.primaryLightCount != world.primaryLightCount)
                    return std::format("it has {} primary lights where its ComWorld has {}", world.primaryLightCount, comWorld.primaryLightCount);
            }

            if (const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_CLIPMAP_PVS, sourceName); asset && !asset->IsReference())
            {
                const auto& clipMap = *static_cast<const IW3::clipMap_t*>(asset->m_ptr);
                if (clipMap.numSubModels != static_cast<unsigned>(world.modelCount))
                    return std::format("it has {} brush models where its clip map has {}", world.modelCount, clipMap.numSubModels);
                for (auto i = 0u; i < 2u; i++)
                {
                    if (world.dpvsDyn.dynEntClientCount[i] != clipMap.dynEntCount[i])
                        return std::format("it keeps {} dynamic entity clients in list {} where its clip map defines {}",
                                           world.dpvsDyn.dynEntClientCount[i],
                                           i,
                                           clipMap.dynEntCount[i]);
                }
            }
            return std::nullopt;
        }

        struct PortedProbes
        {
            std::vector<IW4::GfxImage*> m_images;
            std::vector<unsigned> m_water_slot;
        };

        std::expected<PortedProbes, std::string>
            PortProbes(const IW3::GfxWorld& source, const std::vector<bool>& waterProbe, ConversionContext& conversion, GenericAssetRegistration& registration)
        {
            PortedProbes probes;
            const auto iw4x = conversion.HasCapability(RuntimeCapability::IW4X_IW3_REFLECTION_PROBES);
            for (auto i = 0u; i < source.reflectionProbeCount; i++)
            {
                auto image = PortReflectionProbe(conversion, source.reflectionProbes[i].reflectionImage, ProbeRole::LIT, registration);
                if (!image)
                    return std::unexpected(std::format("its reflection probe {} could not be ported: {}", i, image.error()));
                probes.m_images.emplace_back(*image);
            }

            probes.m_water_slot.resize(source.reflectionProbeCount);
            for (auto i = 0u; i < source.reflectionProbeCount; i++)
            {
                probes.m_water_slot[i] = i;
                if (iw4x || !waterProbe[i])
                    continue;
                if (probes.m_images.size() >= MAX_PROBES)
                    return std::unexpected(
                        std::format("its water surfaces need a second image of reflection probe {}, and IW4 indexes at most {} probes", i, MAX_PROBES));
                auto image = PortReflectionProbe(conversion, source.reflectionProbes[i].reflectionImage, ProbeRole::WATER, registration);
                if (!image)
                    return std::unexpected(std::format("its reflection probe {} could not be ported for water: {}", i, image.error()));
                probes.m_water_slot[i] = static_cast<unsigned>(probes.m_images.size());
                probes.m_images.emplace_back(*image);
            }
            return probes;
        }

        IW4::GfxAabbTree* ConvertTree(const IW3::GfxCell& cell, MemoryManager& memory)
        {
            const auto nodeCount = static_cast<unsigned>(cell.aabbTreeCount);
            if (!nodeCount)
                return nullptr;
            auto* nodes = memory.Alloc<IW4::GfxAabbTree>(nodeCount);
            for (auto n = 0u; n < nodeCount; n++)
            {
                const auto& from = cell.aabbTree[n];
                auto& to = nodes[n];
                to.bounds = TreeNodeBounds(from);
                to.childCount = from.childCount;
                to.surfaceCount = from.surfaceCount;
                to.startSurfIndex = from.startSurfIndex;
                to.surfaceCountNoDecal = from.surfaceCountNoDecal;
                to.startSurfIndexNoDecal = from.startSurfIndexNoDecal;
                to.smodelIndexCount = from.smodelIndexCount;
                to.smodelIndexes = Copy(memory, from.smodelIndexes, from.smodelIndexCount);
                to.childrenOffset = *ConvertAabbChildrenOffset(from.childrenOffset, n, nodeCount, from.childCount);
            }
            return nodes;
        }

        IW4::GfxPortal* ConvertPortals(const IW3::GfxWorld& world, const IW3::GfxCell& cell, MemoryManager& memory)
        {
            if (cell.portalCount <= 0)
                return nullptr;
            auto* portals = memory.Alloc<IW4::GfxPortal>(static_cast<std::size_t>(cell.portalCount));
            for (auto p = 0; p < cell.portalCount; p++)
            {
                const auto& from = cell.portals[p];
                auto& to = portals[p];
                std::memcpy(to.plane.coeffs, from.plane.coeffs, sizeof(to.plane.coeffs));
                to.cellIndex = static_cast<std::uint16_t>(from.cell - world.cells);
                to.vertexCount = from.vertexCount;
                to.vertices = Copy(memory, reinterpret_cast<const IW4::vec3_t*>(from.vertices), static_cast<unsigned char>(from.vertexCount));
                std::memcpy(to.hullAxis, from.hullAxis, sizeof(to.hullAxis));
            }
            return portals;
        }

        IW4::GfxLightRegion* ConvertLightRegions(const IW3::GfxWorld& world, MemoryManager& memory)
        {
            if (!world.lightRegion)
                return nullptr;
            auto* regions = memory.Alloc<IW4::GfxLightRegion>(world.primaryLightCount);
            for (auto l = 0u; l < world.primaryLightCount; l++)
            {
                const auto& from = world.lightRegion[l];
                auto& to = regions[l];
                to.hullCount = from.hullCount;
                if (!from.hullCount)
                    continue;
                to.hulls = memory.Alloc<IW4::GfxLightRegionHull>(from.hullCount);
                for (auto h = 0u; h < from.hullCount; h++)
                {
                    const auto& hull = from.hulls[h];
                    std::memcpy(to.hulls[h].kdopMidPoint, hull.kdopMidPoint, sizeof(hull.kdopMidPoint));
                    std::memcpy(to.hulls[h].kdopHalfSize, hull.kdopHalfSize, sizeof(hull.kdopHalfSize));
                    to.hulls[h].axisCount = hull.axisCount;
                    to.hulls[h].axis = Copy(memory, reinterpret_cast<const IW4::GfxLightRegionAxis*>(hull.axis), hull.axisCount);
                }
            }
            return regions;
        }

        unsigned StaticModelPartCount(const IW4::XModel& model)
        {
            auto parts = 1u;
            for (auto lod = 0u; lod < model.numLods; lod++)
                parts = std::max(parts, (model.lodInfo[lod].numsurfs + IW4_STATIC_MODEL_LOD_SURFACES - 1u) / IW4_STATIC_MODEL_LOD_SURFACES);
            return parts;
        }

        std::expected<std::vector<IW4::XModel*>, std::string> SplitStaticModel(ConversionContext& conversion,
                                                                              const IW3::XModel& sourceModel,
                                                                              const IW4::XModel& model,
                                                                              const unsigned partCount,
                                                                              GenericAssetRegistration& registration)
        {
            auto& memory = conversion.GetMemory();
            const auto* asset = conversion.GetDestinationZone().m_pools.GetAsset<IW4::AssetXModel>(model.name);
            if (!asset || asset->Asset() != &model)
                return std::unexpected(std::format(R"(its model "{}" draws more than {} surfaces in a level of detail, which IW4 can't draw as one static model, and the destination zone doesn't hold it to draw it in parts)",
                                                   model.name,
                                                   IW4_STATIC_MODEL_LOD_SURFACES));
            const auto source = conversion.ResolveSourceDependency(IW3::ASSET_TYPE_XMODEL, &sourceModel);
            if (!source)
                return std::unexpected(source.error());

            std::vector<IW4::XModel*> parts;
            for (auto p = 0u; p < partCount; p++)
            {
                const auto first = p * IW4_STATIC_MODEL_LOD_SURFACES;
                auto lods = 0u;
                while (lods < model.numLods && model.lodInfo[lods].numsurfs > first)
                    lods++;
                for (auto lod = lods; lod < model.numLods; lod++)
                {
                    if (model.lodInfo[lod].numsurfs > first)
                        return std::unexpected(std::format(R"(its model "{}" has more surfaces in level of detail {} than in level of detail {}, so its parts of {} surfaces don't keep its levels of detail)",
                                                           model.name,
                                                           lod,
                                                           lods,
                                                           IW4_STATIC_MODEL_LOD_SURFACES));
                }

                const auto name = PrivateAssetName(**source, {}, std::format("static model part {}", p));
                if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_XMODEL, name))
                    return std::unexpected(std::format(R"(part {} of its model "{}" can't be created: {})", p, model.name, *error));

                auto* part = memory.Alloc<IW4::XModel>();
                *part = model;
                part->name = memory.Dup(name.c_str());

                auto surfaceCount = 0u;
                for (auto lod = 0u; lod < lods; lod++)
                    surfaceCount += std::min(IW4_STATIC_MODEL_LOD_SURFACES, model.lodInfo[lod].numsurfs - first);
                part->materialHandles = memory.Alloc<IW4::Material*>(surfaceCount);

                AssetRegistration<IW4::AssetXModel> partRegistration(name, part);
                auto next = 0u;
                for (auto lod = 0u; lod < std::extent_v<decltype(model.lodInfo)>; lod++)
                {
                    auto& info = part->lodInfo[lod];
                    if (lod >= lods)
                    {
                        info.numsurfs = 0;
                        info.surfIndex = 0;
                        info.modelSurfs = nullptr;
                        continue;
                    }

                    const auto& from = model.lodInfo[lod];
                    const auto count = std::min(IW4_STATIC_MODEL_LOD_SURFACES, from.numsurfs - first);
                    auto* surfaces = memory.Alloc<IW4::XModelSurfs>();
                    surfaces->name = memory.Dup(std::format("{}_lod{}", name, lod).c_str());
                    surfaces->numsurfs = static_cast<std::uint16_t>(count);
                    surfaces->surfs = from.modelSurfs->surfs + first;
                    for (auto i = 0u; i < count; i++)
                        AddPartBits(surfaces->partBits, surfaces->surfs[i].partBits);
                    info.numsurfs = static_cast<std::uint16_t>(count);
                    info.surfIndex = static_cast<std::uint16_t>(next);
                    info.modelSurfs = surfaces;

                    for (auto i = 0u; i < count; i++)
                    {
                        auto* material = model.materialHandles[from.surfIndex + first + i];
                        part->materialHandles[next + i] = material;
                        for (auto* dependency : asset->m_dependencies)
                        {
                            if (dependency->m_type == IW4::ASSET_TYPE_MATERIAL && dependency->m_ptr == material)
                            {
                                partRegistration.AddDependency(dependency);
                                break;
                            }
                        }
                    }
                    next += count;
                }

                part->numsurfs = static_cast<unsigned char>(surfaceCount);
                part->numLods = static_cast<unsigned char>(lods);
                part->collLod = -1;
                part->collSurfs = nullptr;
                part->numCollSurfs = 0;
                part->contents = 0;
                part->physPreset = nullptr;
                part->physCollmap = nullptr;

                auto added = conversion.AddOutput(name, std::move(partRegistration));
                if (!added)
                    return std::unexpected(std::format(R"(part {} of its model "{}" could not be added: {})", p, model.name, added.error()));
                registration.AddDependency(*added);
                parts.emplace_back(part);
            }
            return parts;
        }

        std::uint16_t* WithStaticModelParts(MemoryManager& memory,
                                            const std::uint16_t* indexes,
                                            const unsigned count,
                                            const std::vector<std::vector<unsigned>>& partsOf,
                                            unsigned& newCount)
        {
            std::vector<std::uint16_t> result;
            for (auto i = 0u; i < count; i++)
            {
                result.emplace_back(indexes[i]);
                for (const auto part : partsOf[indexes[i]])
                    result.emplace_back(static_cast<std::uint16_t>(part));
            }
            newCount = static_cast<unsigned>(result.size());
            if (result.empty())
                return nullptr;
            auto* copy = memory.Alloc<std::uint16_t>(result.size());
            std::ranges::copy(result, copy);
            return copy;
        }

        void AllocateRuntimeData(IW4::GfxWorld& world, MemoryManager& memory)
        {
            const auto cellCount = static_cast<std::size_t>(world.dpvsPlanes.cellCount);
            const auto cellWordCount = (cellCount + 31u) / 32u;
            const auto nonSunLightCount = world.primaryLightCount - world.lastSunPrimaryLightIndex - 1u;

            if (cellCount > 0u)
            {
                world.dpvsPlanes.sceneEntCellBits = memory.Alloc<IW4::raw_uint>(cellCount * 0x200u);
                world.cellCasterBits = memory.Alloc<IW4::raw_uint>(cellCount * cellWordCount);
                world.cellHasSunLitSurfsBits = memory.Alloc<IW4::raw_uint>(cellWordCount);
            }

            const auto& dynamic = world.dpvsDyn;
            if (dynamic.dynEntClientCount[0] > 0u)
            {
                world.sceneDynModel = memory.Alloc<IW4::GfxSceneDynModel4>(dynamic.dynEntClientCount[0]);
                world.nonSunPrimaryLightForModelDynEnt = memory.Alloc<char>(dynamic.dynEntClientCount[0]);
            }
            if (dynamic.dynEntClientCount[1] > 0u)
                world.sceneDynBrush = memory.Alloc<IW4::GfxSceneDynBrush>(dynamic.dynEntClientCount[1]);

            if (nonSunLightCount > 0u)
            {
                world.primaryLightEntityShadowVis = memory.Alloc<IW4::raw_uint>(nonSunLightCount * 0x2000u);
                for (auto i = 0u; i < 2u; i++)
                {
                    if (dynamic.dynEntClientCount[i] > 0u)
                        world.primaryLightDynEntShadowVis[i] = memory.Alloc<IW4::raw_uint>(dynamic.dynEntClientCount[i] * nonSunLightCount);
                }
            }

            auto& draw = world.draw;
            if (draw.reflectionProbeCount > 0u)
                draw.reflectionProbeTextures = memory.Alloc<IW4::GfxTexture>(draw.reflectionProbeCount);
            if (draw.lightmapCount > 0)
            {
                draw.lightmapPrimaryTextures = memory.Alloc<IW4::GfxTexture>(static_cast<std::size_t>(draw.lightmapCount));
                draw.lightmapSecondaryTextures = memory.Alloc<IW4::GfxTexture>(static_cast<std::size_t>(draw.lightmapCount));
            }

            auto& dpvs = world.dpvs;
            for (auto i = 0u; i < 3u; i++)
            {
                if (dpvs.smodelCount > 0u)
                    dpvs.smodelVisData[i] = memory.Alloc<char>(dpvs.smodelCount);
                if (dpvs.staticSurfaceCount > 0u)
                    dpvs.surfaceVisData[i] = memory.Alloc<char>(dpvs.staticSurfaceCount);
            }
            if (world.surfaceCount > 0u)
                dpvs.surfaceMaterials = memory.Alloc<IW4::GfxDrawSurf>(world.surfaceCount);
            if (dpvs.surfaceVisDataCount > 0u)
                dpvs.surfaceCastsSunShadow = memory.Alloc<IW4::raw_uint128>(dpvs.surfaceVisDataCount);

            auto& dynamicData = world.dpvsDyn;
            for (auto i = 0u; i < 2u; i++)
            {
                if (dynamicData.dynEntClientWordCount[i] == 0u)
                    continue;
                if (cellCount > 0u)
                    dynamicData.dynEntCellBits[i] = memory.Alloc<IW4::raw_uint>(dynamicData.dynEntClientWordCount[i] * cellCount);
                for (auto& visData : dynamicData.dynEntVisData[i])
                    visData = memory.Alloc<IW4::raw_byte16>(32u * dynamicData.dynEntClientWordCount[i]);
            }
        }

        std::expected<unsigned char, std::string> ChooseFogTypes(const ConversionContext& conversion)
        {
            const auto property = conversion.DestinationProperty(WORLD_FOG_TYPES_PROPERTY);
            const auto allowed = property ? property->first : ALL_WORLD_FOG_TYPES;
            for (const auto fogTypes : WORLD_FOG_PREFERENCE)
            {
                if (allowed & (1u << fogTypes))
                {
                    if (const auto conflict = conversion.NarrowDestination(WORLD_FOG_TYPES_PROPERTY, 1u << fogTypes))
                        return std::unexpected(
                            std::format(R"("{}" restricts the zone to worlds of fog types {})", conflict->second, DescribeWorldFogTypes(conflict->first)));
                    return static_cast<unsigned char>(fogTypes);
                }
            }
            return std::unexpected("its materials accept no world fog type");
        }
    } // namespace

    bool GfxWorldConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::expected<XAssetInfo<IW4::GfxWorld>*, std::string> GfxWorldConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::GfxWorld>& sourceAsset,
                                                                                                   ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        const auto& sourceDpvs = source.dpvs;
        if (auto error = CheckGfxWorldGeometry(source))
            return std::unexpected(std::move(*error));
        if (auto error = CheckGfxWorldVisibility(source))
            return std::unexpected(std::move(*error));
        if (auto error = CheckGfxWorldStaticModels(source))
            return std::unexpected(std::move(*error));
        if (auto error = CheckLighting(source, conversion, sourceAsset.m_name))
            return std::unexpected(std::move(*error));

        AssetRegistration<IW4::AssetGfxWorld> registration(conversion.GetDestinationName());
        auto& memory = conversion.GetMemory();
        const auto surfaceCount = static_cast<unsigned>(source.surfaceCount);

        std::map<const IW3::Material*, IW4::Material*> materials;
        const auto portMaterial = [&](const IW3::Material* material, const std::string& user) -> std::expected<IW4::Material*, std::string>
        {
            if (!material)
                return nullptr;
            if (const auto existing = materials.find(material); existing != materials.end())
                return existing->second;
            auto ported = conversion.PortIsolatedDependency<IW3::AssetMaterial, IW4::AssetMaterial>(material, MaterialIsolation(), registration);
            if (!ported)
                return std::unexpected(std::format(R"(the material "{}" of {} could not be ported: {})", MaterialName(material), user, ported.error()));
            materials.emplace(material, *ported);
            return *ported;
        };

        std::vector<IW4::Material*> surfaceMaterials(surfaceCount);
        std::vector<SurfacePlacement> placements(sourceDpvs.staticSurfaceCount);
        std::vector<bool> waterProbe(source.reflectionProbeCount);
        for (auto i = 0u; i < surfaceCount; i++)
        {
            const auto& surface = sourceDpvs.surfaces[i];
            auto material = portMaterial(surface.material, std::format("surface {}", i));
            if (!material)
                return std::unexpected(std::move(material).error());
            surfaceMaterials[i] = *material;
            if (auto error = CheckSurfaceSamplers(i, CustomSamplers((*material)->techniqueSet), surface, source))
                return std::unexpected(std::move(*error));
            if (IsWaterMaterial(*surface.material))
                waterProbe[static_cast<unsigned char>(surface.reflectionProbeIndex)] = true;
            if (i >= sourceDpvs.staticSurfaceCount)
                continue;
            const auto range = RangeOfMaterial(**material);
            if (!range)
                return std::unexpected(std::format(R"(the material "{}" of surface {}: {})", MaterialName(surface.material), i, range.error()));
            placements[i] = SurfacePlacement{.m_range = *range, .m_sort_key = (*material)->info.sortKey};
        }
        const auto order = PlanSurfaceOrder(placements, surfaceCount);

        auto* world = memory.Alloc<IW4::GfxWorld>();
        world->name = memory.Dup(conversion.GetDestinationName().c_str());
        world->baseName = memory.Dup(BaseNameOf(conversion.GetDestinationName(), source.baseName).c_str());
        world->planeCount = source.planeCount;
        world->nodeCount = source.nodeCount;
        world->surfaceCount = surfaceCount;
        world->lastSunPrimaryLightIndex = source.sunPrimaryLightIndex;
        world->primaryLightCount = source.primaryLightCount;
        world->sortKeyLitDecal = IW4_SORT_KEY_LIT_DECAL;
        world->sortKeyEffectDecal = IW4_SORT_KEY_EFFECT_DECAL;
        world->sortKeyEffectAuto = IW4_SORT_KEY_EFFECT_AUTO;
        world->sortKeyDistortion = IW4_SORT_KEY_DISTORTION;

        if (source.skySurfCount > 0 || source.skyImage)
        {
            world->skyCount = 1;
            world->skies = memory.Alloc<IW4::GfxSky>(1);
            auto& sky = world->skies[0];
            sky.skySurfCount = source.skySurfCount;
            sky.skyStartSurfs = Copy(memory, source.skyStartSurfs, static_cast<std::size_t>(std::max(source.skySurfCount, 0)));
            auto image = PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, source.skyImage, registration);
            if (!image)
                return std::unexpected(std::format("its sky image could not be ported: {}", image.error()));
            sky.skyImage = *image;
            sky.skySamplerState = source.skySamplerState;
        }

        const auto cellCount = static_cast<unsigned>(source.dpvsPlanes.cellCount);
        world->dpvsPlanes.cellCount = source.dpvsPlanes.cellCount;
        if (source.planeCount > 0)
        {
            world->dpvsPlanes.planes = memory.Alloc<IW4::cplane_s>(static_cast<std::size_t>(source.planeCount));
            for (auto i = 0; i < source.planeCount; i++)
            {
                const auto& from = source.dpvsPlanes.planes[i];
                auto& to = world->dpvsPlanes.planes[i];
                std::memcpy(to.normal, from.normal, sizeof(to.normal));
                to.dist = from.dist;
                to.type = from.type;
            }
        }
        world->dpvsPlanes.nodes = Copy(memory, source.dpvsPlanes.nodes, static_cast<std::size_t>(source.nodeCount));

        if (cellCount > 0u)
        {
            world->aabbTreeCounts = memory.Alloc<int>(cellCount);
            world->aabbTrees = memory.Alloc<IW4::GfxCellTree128>(cellCount);
            world->cells = memory.Alloc<IW4::GfxCell>(cellCount);
            for (auto c = 0u; c < cellCount; c++)
            {
                const auto& from = source.cells[c];
                auto& to = world->cells[c];
                to.bounds = EnclosingBounds(from.mins, from.maxs);
                to.portalCount = from.portalCount;
                to.portals = ConvertPortals(source, from, memory);
                to.reflectionProbeCount = from.reflectionProbeCount;
                to.reflectionProbes = Copy(memory, from.reflectionProbes, static_cast<unsigned char>(from.reflectionProbeCount));
                world->aabbTreeCounts[c] = from.aabbTreeCount;
                world->aabbTrees[c].aabbTree = ConvertTree(from, memory);
            }
        }

        auto& draw = world->draw;
        auto probes = PortProbes(source, waterProbe, conversion, registration);
        if (!probes)
            return std::unexpected(std::move(probes).error());
        draw.reflectionProbeCount = static_cast<unsigned>(probes->m_images.size());
        if (draw.reflectionProbeCount)
        {
            draw.reflectionProbes = memory.Alloc<IW4::GfxImage*>(draw.reflectionProbeCount);
            draw.reflectionProbeOrigins = memory.Alloc<IW4::GfxReflectionProbe>(draw.reflectionProbeCount);
            for (auto i = 0u; i < draw.reflectionProbeCount; i++)
            {
                draw.reflectionProbes[i] = probes->m_images[i];
                const auto sourceProbe =
                    i < source.reflectionProbeCount ? i : static_cast<unsigned>(std::ranges::find(probes->m_water_slot, i) - probes->m_water_slot.begin());
                std::memcpy(draw.reflectionProbeOrigins[i].origin, source.reflectionProbes[sourceProbe].origin, sizeof(draw.reflectionProbeOrigins[i].origin));
            }
        }

        draw.lightmapCount = source.lightmapCount;
        if (source.lightmapCount > 0)
        {
            draw.lightmaps = memory.Alloc<IW4::GfxLightmapArray>(static_cast<std::size_t>(source.lightmapCount));
            for (auto i = 0; i < source.lightmapCount; i++)
            {
                auto primary = PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, source.lightmaps[i].primary, registration);
                if (!primary)
                    return std::unexpected(std::format("the primary image of its lightmap {} could not be ported: {}", i, primary.error()));
                auto secondary = PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, source.lightmaps[i].secondary, registration);
                if (!secondary)
                    return std::unexpected(std::format("the secondary image of its lightmap {} could not be ported: {}", i, secondary.error()));
                draw.lightmaps[i].primary = *primary;
                draw.lightmaps[i].secondary = *secondary;
            }
        }

        draw.vertexCount = source.vertexCount;
        draw.vd.vertices = reinterpret_cast<IW4::GfxWorldVertex*>(Copy(memory, source.vd.vertices, source.vertexCount));
        draw.vertexLayerDataSize = source.vertexLayerDataSize;
        draw.vld.data = Copy(memory, source.vld.data, source.vertexLayerDataSize);
        const auto indexLayout = LayOutIndices(source, order);
        draw.indexCount = static_cast<unsigned>(indexLayout.m_indices.size());
        draw.indices = Copy(memory, indexLayout.m_indices.data(), indexLayout.m_indices.size());

        auto lightGrid = ConvertLightGrid(source.lightGrid, source.primaryLightCount, memory);
        if (!lightGrid)
            return std::unexpected(std::format("its light grid can't be converted: {}", lightGrid.error()));
        world->lightGrid = *lightGrid;

        std::vector<unsigned> keptModels;
        std::optional<unsigned> carePackage;
        if (FindSourceClipMap(conversion, sourceAsset.m_name))
        {
            const auto plan = PlanWorldBrushModels(conversion, sourceAsset.m_name);
            if (!plan)
                return std::unexpected(std::format("its brush models can't be planned: {}", plan.error()));
            carePackage = plan->CarePackageModel();
            for (auto i = 0u; i < plan->BrushModelCount(); i++)
                keptModels.emplace_back(i == carePackage ? 0u : plan->SourceModelOf(i));
        }
        else
        {
            for (auto i = 0; i < source.modelCount; i++)
                keptModels.emplace_back(static_cast<unsigned>(i));
        }

        world->modelCount = static_cast<int>(keptModels.size());
        if (world->modelCount > 0)
        {
            world->models = memory.Alloc<IW4::GfxBrushModel>(keptModels.size());
            for (auto i = 0; i < world->modelCount; i++)
            {
                auto& to = world->models[i];
                if (static_cast<unsigned>(i) == carePackage)
                {
                    for (auto a = 0; a < 3; a++)
                    {
                        to.bounds.midPoint.v[a] = CARE_PACKAGE_MIDPOINT[a];
                        to.bounds.halfSize.v[a] = CARE_PACKAGE_HALF_SIZE[a];
                    }
                    to.radius = BrushModelRadius(to.bounds);
                    to.surfaceCount = 0;
                    to.startSurfIndex = std::numeric_limits<std::uint16_t>::max();
                    to.surfaceCountNoDecal = 0;
                    continue;
                }
                const auto& from = source.models[keptModels[static_cast<std::size_t>(i)]];
                to.writable.bounds = EnclosingBounds(from.writable.mins, from.writable.maxs);
                to.bounds = EnclosingBounds(from.bounds[0], from.bounds[1]);
                to.radius = BrushModelRadius(to.bounds);
                to.surfaceCount = from.surfaceCount;
                to.startSurfIndex = from.startSurfIndex;
                to.surfaceCountNoDecal = from.surfaceCountNoDecal;
            }
        }

        world->bounds = EnclosingBounds(source.mins, source.maxs);
        world->checksum = source.checksum;

        world->materialMemoryCount = source.materialMemoryCount;
        if (source.materialMemoryCount > 0)
        {
            world->materialMemory = memory.Alloc<IW4::MaterialMemory>(static_cast<std::size_t>(source.materialMemoryCount));
            for (auto i = 0; i < source.materialMemoryCount; i++)
            {
                auto material = portMaterial(source.materialMemory[i].material, std::format("material memory entry {}", i));
                if (!material)
                    return std::unexpected(std::move(material).error());
                world->materialMemory[i].material = *material;
                world->materialMemory[i].memory = source.materialMemory[i].memory;
            }
        }

        const auto& sun = source.sun;
        auto& sunTo = world->sun;
        sunTo.hasValidData = sun.hasValidData;
        auto sprite = portMaterial(sun.spriteMaterial, "its sun sprite");
        if (!sprite)
            return std::unexpected(std::move(sprite).error());
        auto flare = portMaterial(sun.flareMaterial, "its sun flare");
        if (!flare)
            return std::unexpected(std::move(flare).error());
        sunTo.spriteMaterial = *sprite;
        sunTo.flareMaterial = *flare;
        sunTo.spriteSize = sun.spriteSize;
        sunTo.flareMinSize = sun.flareMinSize;
        sunTo.flareMinDot = sun.flareMinDot;
        sunTo.flareMaxSize = sun.flareMaxSize;
        sunTo.flareMaxDot = sun.flareMaxDot;
        sunTo.flareMaxAlpha = sun.flareMaxAlpha;
        sunTo.flareFadeInTime = sun.flareFadeInTime;
        sunTo.flareFadeOutTime = sun.flareFadeOutTime;
        sunTo.blindMinDot = sun.blindMinDot;
        sunTo.blindMaxDot = sun.blindMaxDot;
        sunTo.blindMaxDarken = sun.blindMaxDarken;
        sunTo.blindFadeInTime = sun.blindFadeInTime;
        sunTo.blindFadeOutTime = sun.blindFadeOutTime;
        sunTo.glareMinDot = sun.glareMinDot;
        sunTo.glareMaxDot = sun.glareMaxDot;
        sunTo.glareMaxLighten = sun.glareMaxLighten;
        sunTo.glareFadeInTime = sun.glareFadeInTime;
        sunTo.glareFadeOutTime = sun.glareFadeOutTime;
        std::memcpy(sunTo.sunFxPosition, sun.sunFxPosition, sizeof(sunTo.sunFxPosition));

        std::memcpy(world->outdoorLookupMatrix, source.outdoorLookupMatrix, sizeof(world->outdoorLookupMatrix));
        auto outdoor = PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, source.outdoorImage, registration);
        if (!outdoor)
            return std::unexpected(std::format("its outdoor image could not be ported: {}", outdoor.error()));
        world->outdoorImage = *outdoor;

        world->shadowGeom = memory.Alloc<IW4::GfxShadowGeometry>(source.primaryLightCount);
        for (auto l = 0u; l < source.primaryLightCount; l++)
        {
            const auto& from = source.shadowGeom[l];
            auto& to = world->shadowGeom[l];
            to.surfaceCount = from.surfaceCount;
            to.smodelCount = from.smodelCount;
            to.smodelIndex = Copy(memory, from.smodelIndex, from.smodelCount);
            if (!from.surfaceCount)
                continue;
            to.sortedSurfIndex = memory.Alloc<std::uint16_t>(from.surfaceCount);
            for (auto s = 0u; s < from.surfaceCount; s++)
                to.sortedSurfIndex[s] = order.m_new_of_old[from.sortedSurfIndex[s]];
            std::sort(to.sortedSurfIndex, to.sortedSurfIndex + from.surfaceCount);
        }
        world->lightRegion = ConvertLightRegions(source, memory);

        auto& dpvs = world->dpvs;
        dpvs.smodelCount = sourceDpvs.smodelCount;
        dpvs.staticSurfaceCount = sourceDpvs.staticSurfaceCount;
        dpvs.staticSurfaceCountNoDecal = sourceDpvs.staticSurfaceCountNoDecal;
        dpvs.litOpaqueSurfsBegin = order.m_ranges[static_cast<std::size_t>(SurfaceRange::LIT_OPAQUE)][0];
        dpvs.litOpaqueSurfsEnd = order.m_ranges[static_cast<std::size_t>(SurfaceRange::LIT_OPAQUE)][1];
        dpvs.litTransSurfsBegin = order.m_ranges[static_cast<std::size_t>(SurfaceRange::LIT_TRANS)][0];
        dpvs.litTransSurfsEnd = order.m_ranges[static_cast<std::size_t>(SurfaceRange::LIT_TRANS)][1];
        dpvs.shadowCasterSurfsBegin = order.m_ranges[static_cast<std::size_t>(SurfaceRange::SHADOW_CASTER)][0];
        dpvs.shadowCasterSurfsEnd = order.m_ranges[static_cast<std::size_t>(SurfaceRange::SHADOW_CASTER)][1];
        dpvs.emissiveSurfsBegin = order.m_ranges[static_cast<std::size_t>(SurfaceRange::EMISSIVE)][0];
        dpvs.emissiveSurfsEnd = order.m_ranges[static_cast<std::size_t>(SurfaceRange::EMISSIVE)][1];
        dpvs.smodelVisDataCount = sourceDpvs.smodelVisDataCount;
        dpvs.surfaceVisDataCount = sourceDpvs.surfaceVisDataCount;

        const auto sortedCount = sourceDpvs.staticSurfaceCount + sourceDpvs.staticSurfaceCountNoDecal;
        if (sortedCount)
        {
            dpvs.sortedSurfIndex = memory.Alloc<std::uint16_t>(sortedCount);
            for (auto i = 0u; i < sortedCount; i++)
                dpvs.sortedSurfIndex[i] = order.m_new_of_old[sourceDpvs.sortedSurfIndex[i]];
        }

        if (surfaceCount)
        {
            dpvs.surfaces = memory.Alloc<IW4::GfxSurface>(surfaceCount);
            dpvs.surfacesBounds = memory.Alloc<IW4::GfxSurfaceBounds>(surfaceCount);
            for (auto newIndex = 0u; newIndex < surfaceCount; newIndex++)
            {
                const auto oldIndex = order.m_old_of_new[newIndex];
                const auto& from = sourceDpvs.surfaces[oldIndex];
                auto& to = dpvs.surfaces[newIndex];
                to.tris.vertexLayerData = static_cast<unsigned>(from.tris.vertexLayerData);
                to.tris.firstVertex = static_cast<unsigned>(from.tris.firstVertex);
                to.tris.vertexCount = from.tris.vertexCount;
                to.tris.triCount = from.tris.triCount;
                to.tris.baseIndex = indexLayout.m_base_of_new[newIndex];
                to.material = surfaceMaterials[oldIndex];
                to.laf.fields.lightmapIndex = from.lightmapIndex;
                const auto probe = static_cast<unsigned char>(from.reflectionProbeIndex);
                const auto water = IsWaterMaterial(*from.material) && source.reflectionProbeCount;
                to.laf.fields.reflectionProbeIndex = static_cast<char>(water ? probes->m_water_slot[probe] : probe);
                to.laf.fields.primaryLightIndex = from.primaryLightIndex;
                to.laf.fields.flags = from.flags;
                dpvs.surfacesBounds[newIndex].bounds = EnclosingBounds(from.bounds[0], from.bounds[1]);
            }
        }

        const auto publicNames = PublicWorldNames(FindSourceMapEnts(conversion, sourceAsset.m_name), conversion.SourceZones());
        if (sourceDpvs.smodelCount)
        {
            std::vector<IW4::XModel*> models(sourceDpvs.smodelCount);
            std::map<const IW4::XModel*, std::vector<IW4::XModel*>> partsOfModel;
            std::vector<std::pair<unsigned, IW4::XModel*>> extraParts;
            std::vector<std::vector<unsigned>> partsOf(sourceDpvs.smodelCount);
            for (auto i = 0u; i < sourceDpvs.smodelCount; i++)
            {
                const auto& from = sourceDpvs.smodelDrawInsts[i];
                auto model = PortWorldModel(conversion, from.model, publicNames, registration);
                if (!model)
                    return std::unexpected(std::format("the model of its static model {} could not be ported: {}", i, model.error()));
                models[i] = *model;
                const auto partCount = StaticModelPartCount(**model);
                if (partCount == 1u)
                    continue;

                auto parts = partsOfModel.find(*model);
                if (parts == partsOfModel.end())
                {
                    auto split = SplitStaticModel(conversion, *from.model, **model, partCount, registration);
                    if (!split)
                        return std::unexpected(std::format("its static model {} can't be drawn: {}", i, split.error()));
                    parts = partsOfModel.emplace(*model, std::move(*split)).first;
                }
                models[i] = parts->second[0];
                for (auto p = 1u; p < parts->second.size(); p++)
                {
                    partsOf[i].emplace_back(sourceDpvs.smodelCount + static_cast<unsigned>(extraParts.size()));
                    extraParts.emplace_back(i, parts->second[p]);
                }
            }

            const auto smodelCount = sourceDpvs.smodelCount + static_cast<unsigned>(extraParts.size());
            if (smodelCount > std::numeric_limits<std::uint16_t>::max() + 1u)
                return std::unexpected(std::format("drawing its static models in parts of {} surfaces takes {} static models, more than IW4 indexes",
                                                   IW4_STATIC_MODEL_LOD_SURFACES,
                                                   smodelCount));
            dpvs.smodelCount = smodelCount;
            dpvs.smodelVisDataCount = (smodelCount + 127u) / 128u * 4u;

            dpvs.smodelInsts = memory.Alloc<IW4::GfxStaticModelInst>(smodelCount);
            dpvs.smodelDrawInsts = memory.Alloc<IW4::GfxStaticModelDrawInst>(smodelCount);
            for (auto i = 0u; i < sourceDpvs.smodelCount; i++)
            {
                const auto& inst = sourceDpvs.smodelInsts[i];
                const auto& from = sourceDpvs.smodelDrawInsts[i];
                auto& to = dpvs.smodelDrawInsts[i];
                dpvs.smodelInsts[i].bounds = EnclosingBounds(inst.mins, inst.maxs);
                LightingOrigin(inst, dpvs.smodelInsts[i].lightingOrigin);
                to.model = models[i];
                std::memcpy(to.placement.origin, from.placement.origin, sizeof(to.placement.origin));
                std::memcpy(to.placement.axis, from.placement.axis, sizeof(to.placement.axis));
                to.placement.scale = from.placement.scale;
                to.cullDist = ConvertCullDistance(from.cullDist);
                to.lightingHandle = 0;
                to.reflectionProbeIndex = from.reflectionProbeIndex;
                to.primaryLightIndex = from.primaryLightIndex;
                to.flags = static_cast<char>((static_cast<unsigned char>(from.flags) & IW3_SMODEL_NO_SHADOW ? IW4_SMODEL_NO_SHADOW : 0u)
                                             | (inst.groundLighting.packed ? IW4_SMODEL_GROUND_LIGHTING : 0u));
                to.firstMtlSkinIndex = 0;
                to.groundLighting.packed = inst.groundLighting.packed;
            }
            for (auto e = 0u; e < extraParts.size(); e++)
            {
                const auto [original, part] = extraParts[e];
                const auto index = sourceDpvs.smodelCount + e;
                dpvs.smodelInsts[index] = dpvs.smodelInsts[original];
                dpvs.smodelDrawInsts[index] = dpvs.smodelDrawInsts[original];
                dpvs.smodelDrawInsts[index].model = part;
            }

            if (!extraParts.empty())
            {
                for (auto c = 0; c < world->dpvsPlanes.cellCount; c++)
                {
                    for (auto n = 0; n < world->aabbTreeCounts[c]; n++)
                    {
                        auto& node = world->aabbTrees[c].aabbTree[n];
                        auto count = 0u;
                        node.smodelIndexes = WithStaticModelParts(memory, node.smodelIndexes, node.smodelIndexCount, partsOf, count);
                        if (count > std::numeric_limits<std::uint16_t>::max())
                            return std::unexpected(std::format("node {} of the tree of cell {} would draw {} static models with their parts", n, c, count));
                        node.smodelIndexCount = static_cast<std::uint16_t>(count);
                    }
                }
                for (auto l = 0u; l < source.primaryLightCount; l++)
                {
                    auto& geometry = world->shadowGeom[l];
                    auto count = 0u;
                    geometry.smodelIndex = WithStaticModelParts(memory, geometry.smodelIndex, geometry.smodelCount, partsOf, count);
                    if (count > std::numeric_limits<std::uint16_t>::max())
                        return std::unexpected(std::format("the shadow geometry of primary light {} would cast {} static models with their parts", l, count));
                    geometry.smodelCount = static_cast<std::uint16_t>(count);
                }
            }
        }

        world->dpvsDyn.dynEntClientWordCount[0] = source.dpvsDyn.dynEntClientWordCount[0];
        world->dpvsDyn.dynEntClientWordCount[1] = source.dpvsDyn.dynEntClientWordCount[1];
        world->dpvsDyn.dynEntClientCount[0] = source.dpvsDyn.dynEntClientCount[0];
        world->dpvsDyn.dynEntClientCount[1] = source.dpvsDyn.dynEntClientCount[1];

        world->mapVtxChecksum = 0;
        world->heroOnlyLightCount = 0;
        world->heroOnlyLights = nullptr;

        AllocateRuntimeData(*world, memory);

        auto fogTypes = ChooseFogTypes(conversion);
        if (!fogTypes)
            return std::unexpected(std::format("no world fog type suits its technique sets: {}", fogTypes.error()));
        world->fogTypesAllowed = static_cast<char>(*fogTypes);

        WorldCompatibility compatibility;
        compatibility.m_iw3_reflection_probes = source.reflectionProbeCount > 0u && conversion.HasCapability(RuntimeCapability::IW4X_IW3_REFLECTION_PROBES);
        if (conversion.HasCapability(RuntimeCapability::IW4X_IW3_GAMMA_BLEND))
        {
            if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_IW3_GAMMA_BLEND, IW4::ASSET_TYPE_GFXWORLD))
                return std::unexpected(std::move(*error));
            compatibility.m_iw3_fog_blend = true;
            compatibility.m_iw3_glow = true;
        }
        if (auto error = AddWorldCompatibility(conversion, compatibility))
            return std::unexpected(std::move(*error));

        registration.SetAsset(world);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> GfxWorldConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_MATERIAL)
            return {Isolated(MaterialNaming())};
        if (dependencyType == IW3::ASSET_TYPE_XMODEL)
            return {WorldModelIdentity(dependencyName, PublicNamesOf(query, sourceAsset.m_name))};
        if (dependencyType != IW3::ASSET_TYPE_IMAGE)
            return {Dependency()};

        const auto& world = *static_cast<const IW3::GfxWorld*>(sourceAsset.m_ptr);
        const auto named = [&dependencyName](const IW3::GfxImage* image)
        {
            return image && image->name && XAssetInfoGeneric::NormalizeAssetName(std::string(image->name).substr(image->name[0] == ',' ? 1u : 0u)) == dependencyName;
        };
        std::vector<DependencyIdentity> identities;
        const auto probe = std::ranges::any_of(std::span(world.reflectionProbes, world.reflectionProbeCount),
                                               [&named](const IW3::GfxReflectionProbe& reflectionProbe)
                                               {
                                                   return named(reflectionProbe.reflectionImage);
                                               });
        if (probe)
        {
            const auto capability = query.GetDestinationStock().HasCapability(RuntimeCapability::IW4X_IW3_REFLECTION_PROBES);
            for (const auto role : {ProbeRole::LIT, ProbeRole::WATER})
            {
                if (role == ProbeRole::LIT || !capability)
                    identities.emplace_back(ReflectionProbeIdentity(role, capability));
            }
        }
        if (named(world.skyImage) || named(world.outdoorImage)
            || std::ranges::any_of(std::span(world.lightmaps, world.lightmaps ? static_cast<std::size_t>(world.lightmapCount) : 0u),
                                   [&named](const IW3::GfxLightmapArray& lightmap)
                                   {
                                       return named(lightmap.primary) || named(lightmap.secondary);
                                   })
            || !probe)
            identities.emplace_back(TextureImageIdentity(dependencyName, GameId::IW4));
        return identities;
    }
} // namespace porting::iw3_to_iw4
