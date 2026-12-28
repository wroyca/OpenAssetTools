#include "WorldConversionIW3ToIW4.h"

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/GfxWorldTransfer.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW4/IW4.h"

#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <set>
#include <string_view>

namespace porting::iw3_iw4
{
    namespace
    {
        template<typename Asset_t> const XAssetInfo<typename Asset_t::Type>* Find(const Zone& zone, const std::string& name)
        {
            if (const auto* asset = zone.m_pools.GetAsset<Asset_t>(name))
                return asset;
            return zone.m_pools.GetAsset<Asset_t>("," + name);
        }

        template<typename Asset_t> bool Holds(const Zone& zone, const std::string& name)
        {
            return Find<Asset_t>(zone, name) != nullptr;
        }

        class Checker
        {
        public:
            explicit Checker(std::vector<std::string>& errors)
                : m_errors(errors)
            {
            }

            template<typename... Args> void Require(const bool condition, std::format_string<Args...> format, Args&&... args)
            {
                if (!condition)
                    m_errors.emplace_back(std::format(format, std::forward<Args>(args)...));
            }

        private:
            std::vector<std::string>& m_errors;
        };

        std::string MapNameOf(const std::string& bspName)
        {
            constexpr std::string_view prefix = "maps/mp/";
            constexpr std::string_view suffix = ".d3dbsp";
            if (bspName.starts_with(prefix) && bspName.ends_with(suffix))
                return bspName.substr(prefix.size(), bspName.size() - prefix.size() - suffix.size());
            return bspName;
        }

        std::optional<unsigned> InlineModelIndex(const std::string& value, const char prefix)
        {
            if (!value.starts_with(prefix))
                return std::nullopt;
            unsigned index = 0;
            const auto* begin = value.data() + 1;
            const auto* end = value.data() + value.size();
            const auto [last, error] = std::from_chars(begin, end, index);
            if (error != std::errc() || last != end)
                return std::nullopt;
            return index;
        }

        void CheckIdentity(Checker& check,
                           const std::string& bsp,
                           const std::string& mapName,
                           const IW4::clipMap_t& clipMap,
                           const IW4::MapEnts& mapEnts,
                           const IW4::ComWorld& comWorld,
                           const IW4::GameWorldMp& gameWorld,
                           const IW4::FxWorld& fxWorld,
                           const IW4::GfxWorld& gfxWorld)
        {
            for (const auto* name : {clipMap.name, mapEnts.name, comWorld.name, gameWorld.name, fxWorld.name, gfxWorld.name})
                check.Require(name && bsp == name, R"(a world asset is named "{}", not "{}")", name ? name : "", bsp);
            check.Require(clipMap.mapEnts == &mapEnts, "the clip map's map entities are not the zone's map entities");
            check.Require(gfxWorld.baseName && mapName == gfxWorld.baseName,
                          R"(the GfxWorld's base name "{}" is not "{}")",
                          gfxWorld.baseName ? gfxWorld.baseName : "",
                          mapName);
        }

        void CheckEntities(Checker& check, const Zone& zone, const IW4::clipMap_t& clipMap, const IW4::MapEnts& mapEnts, const IW4::GfxWorld& gfxWorld)
        {
            check.Require(clipMap.numSubModels == static_cast<unsigned>(gfxWorld.modelCount),
                          "the clip map has {} brush models and the GfxWorld {}",
                          clipMap.numSubModels,
                          gfxWorld.modelCount);

            const std::string_view text(mapEnts.entityString, static_cast<std::size_t>(std::max(mapEnts.numEntityChars - 1, 0)));
            const auto entities = ParseEntityString(text);
            check.Require(entities.has_value(), "the map entities can't be read: {}", entities ? std::string() : entities.error());
            if (!entities)
                return;

            for (auto e = 0uz; e < entities->size(); e++)
            {
                const auto& entity = (*entities)[e];
                const auto* classname = entity.Last("classname");
                const std::string kind = classname ? *classname : std::string();
                if (const auto* model = entity.Last("model"))
                {
                    if (const auto index = InlineModelIndex(*model, '*'))
                        check.Require(*index >= 1u && *index < clipMap.numSubModels,
                                      "entity {} ({}) names brush model {}, and the clip map has {}",
                                      e,
                                      kind,
                                      *model,
                                      clipMap.numSubModels);
                    else if (const auto trigger = InlineModelIndex(*model, '?'))
                        check.Require(*trigger < mapEnts.trigger.count,
                                      "entity {} ({}) names trigger model {}, and the map entities have {}",
                                      e,
                                      kind,
                                      *model,
                                      mapEnts.trigger.count);
                    else if (!model->empty())
                        check.Require(
                            Holds<IW4::AssetXModel>(zone, *model), R"(entity {} ({}) names the model "{}", which the zone doesn't hold)", e, kind, *model);
                }
                if (kind.starts_with("weapon_"))
                    check.Require(
                        Holds<IW4::AssetWeapon>(zone, kind.substr(7u)), R"(entity {} is the pickup "{}", whose weapon the zone doesn't hold)", e, kind);
            }

            const MapEntity* crate = nullptr;
            for (const auto& entity : *entities)
            {
                const auto* name = entity.Last("targetname");
                if (name && (*name == CARE_PACKAGE_TARGETNAME || (*name == AIRDROP_CRATE_TARGETNAME && !crate)))
                    crate = &entity;
            }
            check.Require(crate != nullptr, "no entity is the care package IW4's airdrop script takes its crate collision from");
            if (crate)
            {
                const auto* target = crate->Last("target");
                const MapEntity* collision = nullptr;
                for (const auto& entity : *entities)
                {
                    const auto* name = entity.Last("targetname");
                    if (target && name && *name == *target)
                        collision = &entity;
                }
                const auto* model = collision ? collision->Last("model") : nullptr;
                check.Require(collision && SameKey(collision->Classname(), "script_brushmodel") && model && InlineModelIndex(*model, '*'),
                              "the care package doesn't target a script_brushmodel with a brush model");
            }

            const auto& trigger = mapEnts.trigger;
            for (auto i = 0u; i < trigger.count; i++)
                check.Require(static_cast<unsigned>(trigger.models[i].firstHull) + trigger.models[i].hullCount <= trigger.hullCount,
                              "trigger model {} uses hulls {} to {} of {}",
                              i,
                              trigger.models[i].firstHull,
                              trigger.models[i].firstHull + trigger.models[i].hullCount,
                              trigger.hullCount);
            for (auto i = 0u; i < trigger.hullCount; i++)
                check.Require(static_cast<unsigned>(trigger.hulls[i].firstSlab) + trigger.hulls[i].slabCount <= trigger.slabCount,
                              "trigger hull {} uses slabs {} to {} of {}",
                              i,
                              trigger.hulls[i].firstSlab,
                              trigger.hulls[i].firstSlab + trigger.hulls[i].slabCount,
                              trigger.slabCount);
        }

        void CheckDynamicEntities(Checker& check, const Zone& zone, const IW4::clipMap_t& clipMap, const IW4::GfxWorld& gfxWorld)
        {
            for (auto client = 0u; client < 2u; client++)
            {
                const auto count = clipMap.dynEntCount[client];
                check.Require(gfxWorld.dpvsDyn.dynEntClientCount[client] == count,
                              "the GfxWorld has {} dynamic entities of client {} and the clip map {}",
                              gfxWorld.dpvsDyn.dynEntClientCount[client],
                              client,
                              count);
                if (count && !clipMap.dynEntDefList[client])
                {
                    check.Require(false, "the clip map has no definitions for its {} dynamic entities of client {}", count, client);
                    continue;
                }
                for (auto i = 0u; i < count; i++)
                {
                    const auto& def = clipMap.dynEntDefList[client][i];
                    if (def.xModel)
                        check.Require(def.xModel->name && Holds<IW4::AssetXModel>(zone, def.xModel->name),
                                      "dynamic entity {} of client {} draws a model the zone doesn't hold",
                                      i,
                                      client);
                    check.Require(def.brushModel < clipMap.numSubModels && def.physicsBrushModel < clipMap.numSubModels,
                                  "dynamic entity {} of client {} names brush models {} and {} of {}",
                                  i,
                                  client,
                                  def.brushModel,
                                  def.physicsBrushModel,
                                  clipMap.numSubModels);
                }
            }
        }

        void CheckPrimaryLights(Checker& check, const IW4::MapEnts& mapEnts, const IW4::ComWorld& comWorld, const IW4::GfxWorld& gfxWorld)
        {
            const auto count = gfxWorld.primaryLightCount;
            check.Require(comWorld.primaryLightCount == count, "the ComWorld has {} primary lights and the GfxWorld {}", comWorld.primaryLightCount, count);
            check.Require(gfxWorld.lastSunPrimaryLightIndex < count || count == 0,
                          "the GfxWorld's last sun light {} is not one of its {} primary lights",
                          gfxWorld.lastSunPrimaryLightIndex,
                          count);
            for (auto s = 0; s < mapEnts.stageCount; s++)
                check.Require(static_cast<unsigned char>(mapEnts.stages[s].sunPrimaryLightIndex) < count,
                              "stage {} lights the sun with primary light {} of {}",
                              s,
                              static_cast<unsigned char>(mapEnts.stages[s].sunPrimaryLightIndex),
                              count);
            for (auto i = 0u; i < gfxWorld.dpvs.staticSurfaceCount; i++)
                check.Require(static_cast<unsigned char>(gfxWorld.dpvs.surfaces[i].laf.fields.primaryLightIndex) < count,
                              "surface {} uses primary light {} of {}",
                              i,
                              static_cast<unsigned char>(gfxWorld.dpvs.surfaces[i].laf.fields.primaryLightIndex),
                              count);
            for (auto i = 0u; i < gfxWorld.dpvs.smodelCount; i++)
                check.Require(static_cast<unsigned char>(gfxWorld.dpvs.smodelDrawInsts[i].primaryLightIndex) < count,
                              "static model {} uses primary light {} of {}",
                              i,
                              static_cast<unsigned char>(gfxWorld.dpvs.smodelDrawInsts[i].primaryLightIndex),
                              count);
            check.Require(count == 0 || gfxWorld.shadowGeom, "the GfxWorld has {} primary lights and no shadow geometry", count);
            for (auto light = 0u; gfxWorld.shadowGeom && light < count; light++)
            {
                const auto& geometry = gfxWorld.shadowGeom[light];
                for (auto i = 0u; i < geometry.surfaceCount; i++)
                    check.Require(geometry.sortedSurfIndex[i] < gfxWorld.dpvs.staticSurfaceCount,
                                  "primary light {} casts from surface {} of {}",
                                  light,
                                  geometry.sortedSurfIndex[i],
                                  gfxWorld.dpvs.staticSurfaceCount);
                for (auto i = 0u; i < geometry.smodelCount; i++)
                    check.Require(geometry.smodelIndex[i] < gfxWorld.dpvs.smodelCount,
                                  "primary light {} casts from static model {} of {}",
                                  light,
                                  geometry.smodelIndex[i],
                                  gfxWorld.dpvs.smodelCount);
            }
        }

        void CheckSurfaces(Checker& check, const IW4::GfxWorld& gfxWorld)
        {
            const auto& dpvs = gfxWorld.dpvs;
            const auto count = dpvs.staticSurfaceCount;
            check.Require(count <= gfxWorld.surfaceCount, "the GfxWorld has {} surfaces and {} static ones", gfxWorld.surfaceCount, count);
            for (auto m = 1; m < gfxWorld.modelCount; m++)
            {
                const auto& model = gfxWorld.models[m];
                if (model.surfaceCount == 0)
                    continue;
                check.Require(model.startSurfIndex >= count && static_cast<int>(model.startSurfIndex) + model.surfaceCount <= gfxWorld.surfaceCount,
                              "brush model {} draws surfaces {} to {}, outside the {} that follow the {} static ones",
                              m,
                              model.startSurfIndex,
                              static_cast<int>(model.startSurfIndex) + model.surfaceCount,
                              gfxWorld.surfaceCount - static_cast<int>(count),
                              count);
            }
            check.Require(dpvs.staticSurfaceCountNoDecal <= count, "{} of its {} surfaces are not decals", dpvs.staticSurfaceCountNoDecal, count);
            const std::pair<unsigned, unsigned> ranges[]{
                {dpvs.litOpaqueSurfsBegin,    dpvs.litOpaqueSurfsEnd   },
                {dpvs.litTransSurfsBegin,     dpvs.litTransSurfsEnd    },
                {dpvs.shadowCasterSurfsBegin, dpvs.shadowCasterSurfsEnd},
                {dpvs.emissiveSurfsBegin,     dpvs.emissiveSurfsEnd    },
            };
            for (const auto& [begin, end] : ranges)
                check.Require(begin <= end && end <= count, "a surface range {} to {} leaves the {} surfaces", begin, end, count);
            for (auto i = 0u; i < count; i++)
            {
                check.Require(dpvs.sortedSurfIndex[i] < count, "sorted surface {} is surface {} of {}", i, dpvs.sortedSurfIndex[i], count);
                check.Require(dpvs.surfaces[i].material != nullptr, "surface {} has no material", i);
            }
            for (auto i = 0u; i < dpvs.smodelCount; i++)
                check.Require(dpvs.smodelDrawInsts[i].model != nullptr, "static model {} has no model", i);

            const auto cells = gfxWorld.dpvsPlanes.cellCount;
            for (auto c = 0; c < cells && gfxWorld.aabbTreeCounts && gfxWorld.aabbTrees; c++)
            {
                const auto treeCount = gfxWorld.aabbTreeCounts[c];
                for (auto t = 0; t < treeCount; t++)
                {
                    const auto& tree = gfxWorld.aabbTrees[c].aabbTree[t];
                    check.Require(static_cast<unsigned>(tree.startSurfIndex) + tree.surfaceCount <= count,
                                  "cell {} tree {} draws surfaces {} to {} of {}",
                                  c,
                                  t,
                                  tree.startSurfIndex,
                                  tree.startSurfIndex + tree.surfaceCount,
                                  count);
                    for (auto i = 0u; i < tree.smodelIndexCount; i++)
                        check.Require(tree.smodelIndexes[i] < dpvs.smodelCount,
                                      "cell {} tree {} draws static model {} of {}",
                                      c,
                                      t,
                                      tree.smodelIndexes[i],
                                      dpvs.smodelCount);
                }
            }
        }

        void CheckStaticModels(Checker& check, const Zone& zone, const IW4::clipMap_t& clipMap, const IW4::GfxWorld& gfxWorld)
        {
            for (auto i = 0u; i < gfxWorld.dpvs.smodelCount; i++)
            {
                const auto* model = gfxWorld.dpvs.smodelDrawInsts[i].model;
                if (!model)
                    continue;
                check.Require(model->name && Holds<IW4::AssetXModel>(zone, model->name), "static model {} draws a model the zone doesn't hold", i);
                for (auto lod = 0u; lod < model->numLods; lod++)
                    check.Require(model->lodInfo[lod].numsurfs <= 16u,
                                  "static model {} draws {} surfaces in level of detail {}, and IW4 encodes at most 16 in a static model's draw",
                                  i,
                                  model->lodInfo[lod].numsurfs,
                                  lod);
            }
            for (auto i = 0u; i < clipMap.numStaticModels; i++)
            {
                const auto& collision = clipMap.staticModelList[i];
                check.Require(collision.xmodel && collision.xmodel->name && Holds<IW4::AssetXModel>(zone, collision.xmodel->name),
                              "collision static model {} has a model the zone doesn't hold",
                              i);
                if (!collision.xmodel || !collision.xmodel->name)
                    continue;
                std::set<const void*> undrawn;
                if (collision.xmodel->numLods && collision.xmodel->lodInfo[0].modelSurfs)
                {
                    const auto& surfaces = *collision.xmodel->lodInfo[0].modelSurfs;
                    for (auto s = 0u; s < collision.xmodel->lodInfo[0].numsurfs; s++)
                        undrawn.emplace(surfaces.surfs[s].verts0);
                }
                auto drawn = false;
                for (auto j = 0u; j < gfxWorld.dpvs.smodelCount && !drawn; j++)
                {
                    const auto& draw = gfxWorld.dpvs.smodelDrawInsts[j];
                    if (!draw.model || !draw.model->name)
                        continue;
                    auto close = true;
                    for (auto axis = 0; axis < 3; axis++)
                        close &= std::fabs(draw.placement.origin[axis] - collision.origin[axis]) <= 0.5f;
                    if (!close)
                        continue;
                    if (std::string_view(draw.model->name) == collision.xmodel->name)
                    {
                        drawn = true;
                        continue;
                    }
                    if (undrawn.empty() || !draw.model->numLods || !draw.model->lodInfo[0].modelSurfs)
                        continue;
                    const auto& surfaces = *draw.model->lodInfo[0].modelSurfs;
                    for (auto s = 0u; s < draw.model->lodInfo[0].numsurfs; s++)
                        undrawn.erase(surfaces.surfs[s].verts0);
                    drawn = undrawn.empty();
                }
                check.Require(drawn, R"(collision static model {} ("{}") has no drawn static model of the same model and origin)", i, collision.xmodel->name);
            }
        }

        void CheckLightmapsAndProbes(Checker& check, const Zone& zone, const std::string& bsp, const IW4::GfxWorld& gfxWorld)
        {
            const auto& draw = gfxWorld.draw;
            for (auto i = 0; i < draw.lightmapCount; i++)
                check.Require(draw.lightmaps[i].primary && draw.lightmaps[i].secondary, "lightmap {} lacks its primary or secondary image", i);
            for (auto i = 0u; i < draw.reflectionProbeCount; i++)
                check.Require(draw.reflectionProbes[i] != nullptr, "reflection probe {} has no image", i);

            for (auto i = 0u; i < gfxWorld.dpvs.staticSurfaceCount; i++)
            {
                const auto& surface = gfxWorld.dpvs.surfaces[i];
                const auto lightmap = static_cast<unsigned char>(surface.laf.fields.lightmapIndex);
                if (surface.material && lightmap >= static_cast<unsigned>(draw.lightmapCount))
                    check.Require(!(CustomSamplers(surface.material->techniqueSet) & CUSTOM_SAMPLER_LIGHTMAPS),
                                  "surface {} samples lightmap {} of {}",
                                  i,
                                  lightmap,
                                  draw.lightmapCount);
                const auto probe = static_cast<unsigned char>(surface.laf.fields.reflectionProbeIndex);
                check.Require(probe < draw.reflectionProbeCount || draw.reflectionProbeCount == 0,
                              "surface {} uses reflection probe {} of {}",
                              i,
                              probe,
                              draw.reflectionProbeCount);
            }
            for (auto i = 0u; i < gfxWorld.dpvs.smodelCount; i++)
            {
                const auto probe = static_cast<unsigned char>(gfxWorld.dpvs.smodelDrawInsts[i].reflectionProbeIndex);
                check.Require(probe < draw.reflectionProbeCount || draw.reflectionProbeCount == 0,
                              "static model {} uses reflection probe {} of {}",
                              i,
                              probe,
                              draw.reflectionProbeCount);
            }

            const auto recordName = WorldCompatibilityRecordName(bsp);
            if (const auto* record = Find<IW4::AssetRawFile>(zone, recordName); record && record->Asset())
            {
                const auto text = Iw4RawFileText(*record->Asset());
                check.Require(text.has_value(), "the world record can't be decompressed");
                if (text)
                {
                    const auto compatibility = ReadWorldCompatibility(*text);
                    check.Require(compatibility.has_value(), "the world record can't be read: {}", compatibility ? std::string() : compatibility.error());
                    if (compatibility)
                    {
                        check.Require(!compatibility->m_iw3_reflection_probes || draw.reflectionProbeCount > 0,
                                      "the world record declares IW3 reflection probes and the GfxWorld has none");
                        check.Require(compatibility->m_iw3_gamma_blend_materials.empty() || compatibility->m_iw3_fog_blend,
                                      "the world record names materials to blend the IW3 way without asking for the IW3 fog blend");
                        for (const auto& name : compatibility->m_iw3_gamma_blend_materials)
                        {
                            const auto* material = Find<IW4::AssetMaterial>(zone, name);
                            auto blends = false;
                            if (material && material->Asset() && material->Asset()->stateBitsTable)
                            {
                                for (auto i = 0u; i < material->Asset()->stateBitsCount && !blends; i++)
                                {
                                    const auto& bits = material->Asset()->stateBitsTable[i].loadBits.structured;
                                    blends = bits.blendOpRgb != 0u && bits.gammaWrite != 0u;
                                }
                            }
                            check.Require(blends, R"(the world record names the material "{}" to blend the IW3 way, and the zone holds no such blended material)", name);
                        }
                    }
                }
            }
        }
    } // namespace

    std::string WorldBspName(const std::string& mapName)
    {
        return std::format("maps/mp/{}.d3dbsp", mapName);
    }

    std::expected<ConvertedWorld, std::string>
        PortWorldAssets(AssetPorter& porter, Zone& destination, const std::string& sourceMapName, const std::string& destinationMapName)
    {
        const auto refuse = [&destination](std::string reason) -> std::expected<ConvertedWorld, std::string>
        {
            if (destination.IsValid())
                destination.Invalidate(reason);
            return std::unexpected(std::move(reason));
        };

        if (sourceMapName != destinationMapName)
        {
            if (auto error = porter.RenameMap(sourceMapName, destinationMapName))
                return refuse(std::move(*error));
        }

        const auto sourceBsp = WorldBspName(sourceMapName);
        ConvertedWorld world;
        world.m_bsp_name = WorldBspName(destinationMapName);

        const auto port = [&porter, &sourceBsp](const asset_type_t type, XAssetInfoGeneric*& result) -> std::optional<std::string>
        {
            auto ported = porter.Port(type, sourceBsp);
            if (!ported)
                return std::move(ported).error();
            result = *ported;
            return std::nullopt;
        };

        if (auto error = port(IW3::ASSET_TYPE_CLIPMAP_PVS, world.m_clip_map))
            return refuse(std::move(*error));
        if (auto error = port(IW3::ASSET_TYPE_COMWORLD, world.m_com_world))
            return refuse(std::move(*error));
        if (auto error = port(IW3::ASSET_TYPE_GAMEWORLD_MP, world.m_game_world))
            return refuse(std::move(*error));
        if (auto error = port(IW3::ASSET_TYPE_GFXWORLD, world.m_gfx_world))
            return refuse(std::move(*error));

        const auto levelScript = std::format("maps/mp/{}.gsc", sourceMapName);
        auto script = porter.Port(IW3::ASSET_TYPE_RAWFILE, levelScript);
        if (!script)
            return refuse(std::move(script).error());
        world.m_level_script = *script;
        world.m_map_ents = destination.m_pools.GetAsset<IW4::AssetMapEnts>(world.m_bsp_name);
        world.m_fx_world = destination.m_pools.GetAsset<IW4::AssetFxWorld>(world.m_bsp_name);
        return world;
    }

    std::expected<ConvertedWorld, std::string>
        PortWorld(AssetPorter& porter, Zone& destination, const std::string& sourceMapName, const std::string& destinationMapName)
    {
        const auto refuse = [&destination](std::string reason) -> std::expected<ConvertedWorld, std::string>
        {
            if (destination.IsValid())
                destination.Invalidate(reason);
            return std::unexpected(std::move(reason));
        };

        auto world = PortWorldAssets(porter, destination, sourceMapName, destinationMapName);
        if (!world)
            return world;

        porter.Complete();
        if (!destination.IsValid())
            return std::unexpected(destination.InvalidationReason());

        const auto errors = ValidateWorld(destination, destinationMapName);
        if (!errors.empty())
        {
            auto reason = std::format("Could not port the world of {}: {}", sourceMapName, errors.front());
            if (errors.size() > 1u)
                reason += std::format(" (and {} more)", errors.size() - 1u);
            return refuse(std::move(reason));
        }
        return world;
    }

    std::vector<std::string> ValidateWorld(const Zone& zone, const std::string& mapName)
    {
        std::vector<std::string> errors;
        Checker check(errors);
        const auto bsp = WorldBspName(mapName);

        const auto* clipMap = Find<IW4::AssetClipMapMp>(zone, bsp);
        const auto* mapEnts = Find<IW4::AssetMapEnts>(zone, bsp);
        const auto* comWorld = Find<IW4::AssetComWorld>(zone, bsp);
        const auto* gameWorld = Find<IW4::AssetGameWorldMp>(zone, bsp);
        const auto* fxWorld = Find<IW4::AssetFxWorld>(zone, bsp);
        const auto* gfxWorld = Find<IW4::AssetGfxWorld>(zone, bsp);
        const std::pair<const char*, bool> present[]{
            {"clip map",     clipMap && clipMap->Asset()    },
            {"map entities", mapEnts && mapEnts->Asset()    },
            {"ComWorld",     comWorld && comWorld->Asset()  },
            {"GameWorldMp",  gameWorld && gameWorld->Asset()},
            {"FxWorld",      fxWorld && fxWorld->Asset()    },
            {"GfxWorld",     gfxWorld && gfxWorld->Asset()  },
        };
        for (const auto& [what, ok] : present)
            check.Require(ok, R"(the zone has no {} "{}")", what, bsp);
        if (!errors.empty())
            return errors;

        const auto& cm = *clipMap->Asset();
        const auto& ents = *mapEnts->Asset();
        const auto& com = *comWorld->Asset();
        const auto& gfx = *gfxWorld->Asset();

        CheckIdentity(check, bsp, mapName, cm, ents, com, *gameWorld->Asset(), *fxWorld->Asset(), gfx);
        CheckEntities(check, zone, cm, ents, gfx);
        CheckDynamicEntities(check, zone, cm, gfx);
        CheckPrimaryLights(check, ents, com, gfx);
        CheckSurfaces(check, gfx);
        CheckStaticModels(check, zone, cm, gfx);
        CheckLightmapsAndProbes(check, zone, bsp, gfx);
        check.Require(Holds<IW4::AssetRawFile>(zone, std::format("maps/mp/{}.gsc", mapName)), R"(the zone has no level script "maps/mp/{}.gsc")", mapName);
        return errors;
    }
} // namespace porting::iw3_iw4
