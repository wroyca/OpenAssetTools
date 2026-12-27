#include "MapEntsConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/PrimaryLightTransfer.h"
#include "Game/IW3IW4/TriggerGeometry.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW3IW4/WeaponTransfer.h"
#include "Game/IW3IW4/WorldModelTransfer.h"

#include <array>
#include <charconv>
#include <cstring>
#include <format>
#include <map>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr unsigned SUN_PRIMARY_LIGHT = 1u;
        constexpr unsigned PRIMARY_LIGHT_SUN = 1u;

        enum class EntityKind : std::uint8_t
        {
            SPAWNED,
            PLAIN,
            WEAPON,
            TURRET,
            REFUSED,
        };

        struct ClassRule
        {
            std::string_view m_classname;
            EntityKind m_kind;
            std::string_view m_reason;
        };

        constexpr std::array CLASS_RULES{
            ClassRule{"worldspawn",             EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_use",            EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_use_touch",      EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_multiple",       EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_disk",           EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_hurt",           EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_once",           EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_damage",         EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"trigger_radius",         EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"light",                  EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"script_brushmodel",      EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"script_struct",          EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"script_model",           EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"script_origin",          EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"script_vehicle_collmap", EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"info_notnull",           EntityKind::SPAWNED, {}                                                                                 },
            ClassRule{"misc_mg42",              EntityKind::TURRET,  {}                                                                                 },
            ClassRule{"misc_turret",            EntityKind::TURRET,  {}                                                                                 },
            ClassRule{"trigger_lookat",         EntityKind::REFUSED, "IW4 has no spawn function for it, so it would be a plain entity without a trigger"},
            ClassRule{"script_vehicle_mp",      EntityKind::REFUSED, "IW4 has no spawn function for it; its vehicles are script_vehicle"                },
            ClassRule{"info_notnull_big",       EntityKind::REFUSED, "IW4 has no spawn function for it"                                                 },
            ClassRule{"light_spot",             EntityKind::REFUSED, "IW3 has no spawn function for it"                                                 },
            ClassRule{"light_omni",             EntityKind::REFUSED, "IW3 has no spawn function for it"                                                 },
            ClassRule{"script_vehicle",         EntityKind::REFUSED, "IW3 has no spawn function for it"                                                 },
        };

        const ClassRule* FindClassRule(const std::string_view classname)
        {
            for (const auto& rule : CLASS_RULES)
            {
                if (SameKey(rule.m_classname, classname))
                    return &rule;
            }
            return nullptr;
        }

        std::optional<unsigned> ParseIndex(const std::string& value)
        {
            unsigned index = 0u;
            const auto* end = value.data() + value.size();
            const auto [last, error] = std::from_chars(value.data(), end, index);
            if (error != std::errc() || last != end || value.empty())
                return std::nullopt;
            return index;
        }

        struct EntityContext
        {
            ConversionContext& m_conversion;
            GenericAssetRegistration& m_registration;
            const WorldBrushPlan& m_plan;
            const IW3::ComWorld& m_com_world;
            const PublicWorldNames& m_public_names;
        };

        std::expected<std::string, std::string> RewriteModel(const MapEntity& entity, const std::string& value, EntityContext& context)
        {
            if (value.starts_with('*'))
            {
                const auto source = InlineModelOf(MapEntity{.m_properties = {{"model", value}}});
                if (!source || !*source)
                    return std::unexpected(source ? std::string("its brush model can't be read") : source.error());
                if (IsBrushTriggerClass(entity.Classname()))
                {
                    const auto trigger = context.m_plan.TriggerModelOf(**source);
                    if (!trigger)
                        return std::unexpected(std::format("its brush model {} has no planned trigger model", **source));
                    return std::format("?{}", *trigger);
                }
                const auto brush = context.m_plan.BrushModelOf(**source);
                if (!brush)
                    return std::unexpected(std::format("its brush model {} has no planned IW4 brush model", **source));
                return std::format("*{}", *brush);
            }
            if (value.starts_with('?'))
                return std::unexpected(std::format(R"(its model "{}" names a trigger model, which IW3 doesn't have)", value));
            if (value.empty())
                return value;
            if (value.starts_with("xmodel/"))
                return std::unexpected(std::format(R"(its model "{}" keeps the "xmodel/" prefix IW3 strips, which no stock entity does)", value));

            auto name = PortWorldModelNamed(context.m_conversion, value, context.m_public_names, context.m_registration);
            if (!name)
                return std::unexpected(std::format(R"(its model "{}" could not be ported: {})", value, name.error()));
            return *name;
        }

        constexpr std::array IW4_ONLY_TURRET_KEYS{"yawconvergencetime", "convergencetime", "pitchconvergencetime", "maxrange"};

        std::optional<std::string> CheckTurret(const MapEntity& entity, ConversionContext& conversion)
        {
            for (const auto* key : IW4_ONLY_TURRET_KEYS)
            {
                if (entity.Count(key) != 0u)
                    return std::format(R"(it has the key "{}", which IW4's turret spawn reads (0x14018F730) and IW3's ignores (0x4BDAA0))", key);
            }
            if (entity.Count("weaponinfo") == 0u)
                return "it has no weaponinfo, without which both engines stop the level at its spawn (0x4BE080, 0x14018FD00)";
            const auto& weaponName = *entity.First("weaponinfo");
            const auto* weapon = conversion.SourceLookup()(IW3::ASSET_TYPE_WEAPON, weaponName);
            if (!weapon || weapon->IsReference())
                return std::nullopt;
            const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, static_cast<const IW3::WeaponDef*>(weapon->m_ptr)->weapClass);
            if (!weaponClass)
                return std::format(R"(its weaponinfo "{}": {})", weaponName, weaponClass.error());
            if (*weaponClass != WeaponClass::TURRET)
                return std::format(R"(its weaponinfo "{}" is no turret, which both engines report as an error at its spawn (0x4BDAA0, 0x14018F730))", weaponName);
            return std::nullopt;
        }

        std::optional<std::string> CheckPrimaryLight(const std::string& value, const IW3::ComWorld& comWorld)
        {
            const auto index = ParseIndex(value);
            if (!index)
                return std::format(R"(its primary light "{}" is not a number)", value);
            if (*index >= comWorld.primaryLightCount)
                return std::format("its primary light {} is not one of the {} primary lights of its ComWorld", *index, comWorld.primaryLightCount);
            if (comWorld.primaryLights[*index].type == 0u)
                return std::format("its primary light {} is the empty light", *index);
            return std::nullopt;
        }

        std::expected<MapEntity, std::string> ConvertEntity(const MapEntity& entity, EntityContext& context)
        {
            const auto classname = entity.Classname();
            if (classname.empty())
                return std::unexpected("it has no classname, and both engines skip it with an error (G_CallSpawn)");
            if (entity.Count("classname") > 1u)
                return std::unexpected("it repeats its classname, which no stock entity does");
            for (const auto* rewritten : {"model", "weaponinfo", "def", "pl#"})
            {
                if (entity.Count(rewritten) > 1u)
                    return std::unexpected(std::format(R"(it repeats the key "{}", whose value the converter rewrites or checks)", rewritten));
            }
            if (classname.starts_with("dyn_"))
                return std::unexpected(R"(its classname starts with "dyn_", which IW3 skips (0x4DA808), and no stock entity has one)");

            auto kind = EntityKind::PLAIN;
            if (classname.starts_with("weapon_"))
                kind = EntityKind::WEAPON;
            else if (const auto* rule = FindClassRule(classname))
            {
                if (rule->m_kind == EntityKind::REFUSED)
                    return std::unexpected(std::format("its class {} is refused: {}", classname, rule->m_reason));
                kind = rule->m_kind;
            }

            if (kind == EntityKind::TURRET)
            {
                if (auto error = CheckTurret(entity, context.m_conversion))
                    return std::unexpected(std::move(*error));
            }

            const auto inlineModel = InlineModelOf(entity);
            if (!inlineModel)
                return std::unexpected(inlineModel.error());
            if ((IsBrushTriggerClass(classname) || SameKey(classname, "script_brushmodel")) && !*inlineModel)
                return std::unexpected("it needs a brush model, without which IW3 removes it at spawn (0x4DBAB0, 0x4D48D0)");

            const auto light = SameKey(classname, "light");
            MapEntity converted;
            for (const auto& [key, value] : entity.m_properties)
            {
                auto newValue = value;
                if (SameKey(key, "classname") && kind == EntityKind::WEAPON)
                {
                    const auto weaponName = value.substr(7u);
                    auto destination = PortEntityWeapon(context.m_conversion, weaponName, context.m_public_names, context.m_registration);
                    if (!destination)
                        return std::unexpected(std::format(R"(its pickup weapon "{}" could not be ported: {})", weaponName, destination.error()));
                    newValue = "weapon_" + *destination;
                }
                else if (SameKey(key, "model"))
                {
                    auto model = RewriteModel(entity, value, context);
                    if (!model)
                        return std::unexpected(std::move(model.error()));
                    newValue = std::move(*model);
                }
                else if (SameKey(key, "weaponinfo"))
                {
                    if (kind != EntityKind::TURRET)
                        return std::unexpected("its weaponinfo names a turret weapon, and only turrets read it");
                    auto destination = PortEntityWeapon(context.m_conversion, value, context.m_public_names, context.m_registration);
                    if (!destination)
                        return std::unexpected(std::format(R"(its turret weapon "{}" could not be ported: {})", value, destination.error()));
                    newValue = std::move(*destination);
                }
                else if (light && SameKey(key, "def"))
                {
                    if (!value.empty())
                    {
                        auto definition = context.m_conversion.PortIsolatedNamedDependency<IW3::AssetLightDef, IW4::AssetLightDef>(
                            value, LightDefIsolation(), context.m_registration);
                        if (!definition)
                            return std::unexpected(std::format(R"(its light definition "{}" could not be ported: {})", value, definition.error()));
                        newValue = *definition;
                    }
                }
                else if (light && SameKey(key, "pl#"))
                {
                    if (auto error = CheckPrimaryLight(value, context.m_com_world))
                        return std::unexpected(std::move(*error));
                }
                converted.m_properties.emplace_back(key, std::move(newValue));
            }
            return converted;
        }
    } // namespace

    std::vector<std::pair<asset_type_t, std::string>> MapEntsConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto& mapEnts = *static_cast<const IW3::MapEnts*>(sourceAsset.m_ptr);
        if (!mapEnts.entityString)
            return dependencies;
        const auto entities =
            ParseEntityString(std::string_view(mapEnts.entityString, mapEnts.numEntityChars > 0 ? static_cast<std::size_t>(mapEnts.numEntityChars - 1) : 0u));
        if (!entities)
            return dependencies;

        const auto add = [&dependencies](const asset_type_t type, const std::string& name)
        {
            std::pair<asset_type_t, std::string> dependency(type, name);
            if (std::ranges::find(dependencies, dependency) == dependencies.end())
                dependencies.emplace_back(std::move(dependency));
        };
        for (const auto& entity : *entities)
        {
            const auto classname = entity.Classname();
            if (classname.starts_with("weapon_"))
                add(IW3::ASSET_TYPE_WEAPON, classname.substr(7u));
            const auto light = SameKey(classname, "light") || SameKey(classname, "light_spot") || SameKey(classname, "light_omni");
            const auto* rule = FindClassRule(classname);
            const auto turret = rule && rule->m_kind == EntityKind::TURRET;
            for (const auto& [key, value] : entity.m_properties)
            {
                if (SameKey(key, "model") && !value.empty() && !value.starts_with('*') && !value.starts_with('?'))
                    add(IW3::ASSET_TYPE_XMODEL, value);
                else if (turret && SameKey(key, "weaponinfo") && !value.empty())
                    add(IW3::ASSET_TYPE_WEAPON, value);
                else if (light && SameKey(key, "def") && !value.empty())
                    add(IW3::ASSET_TYPE_LIGHT_DEF, value);
            }
        }
        return dependencies;
    }

    bool MapEntsConverterIW3ToIW4::IsMapOwned() const
    {
        return true;
    }

    std::expected<XAssetInfo<IW4::MapEnts>*, std::string> MapEntsConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::MapEnts>& sourceAsset,
                                                                                                 ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        auto entities = SourceEntities(source);
        if (!entities)
            return std::unexpected(std::format("its entity string can't be read: {}", entities.error()));
        if (entities->empty() || !SameKey(entities->front().Classname(), "worldspawn"))
            return std::unexpected("its first entity is not worldspawn, which both engines require (SP_worldspawn)");

        const auto* clipMap = FindSourceClipMap(conversion, sourceAsset.m_name);
        if (!clipMap)
            return std::unexpected("no source zone holds the clip map of the same map, whose brush models its entities name");
        if (clipMap->mapEnts != &source)
            return std::unexpected("its map's clip map names other map entities");
        const auto* comWorldAsset = conversion.SourceLookup()(IW3::ASSET_TYPE_COMWORLD, sourceAsset.m_name);
        if (!comWorldAsset || comWorldAsset->IsReference())
            return std::unexpected("no source zone holds the ComWorld of the same map, whose primary lights its stage and lights name");
        const auto& comWorld = *static_cast<const IW3::ComWorld*>(comWorldAsset->m_ptr);
        if (comWorld.primaryLightCount <= SUN_PRIMARY_LIGHT || comWorld.primaryLights[SUN_PRIMARY_LIGHT].type != PRIMARY_LIGHT_SUN)
            return std::unexpected("its ComWorld has no sun at primary light 1, which IW4's single stage of an IW3 map names");

        const auto plan = WorldBrushPlan::Make(*clipMap, &*entities, FindSourceGfxWorld(conversion, sourceAsset.m_name));
        if (!plan)
            return std::unexpected(std::format("its brush models can't be planned: {}", plan.error()));
        auto geometry = BuildTriggerGeometry(*clipMap, plan->TriggerSourceModels());
        if (!geometry)
            return std::unexpected(std::format("its trigger geometry can't be built: {}", geometry.error()));

        AssetRegistration<IW4::AssetMapEnts> registration(conversion.GetDestinationName());
        const PublicWorldNames publicNames(&source, conversion.SourceZones());
        EntityContext context{conversion, registration, *plan, comWorld, publicNames};
        std::vector<MapEntity> converted;
        converted.reserve(entities->size());
        for (auto i = 0u; i < entities->size(); i++)
        {
            auto entity = ConvertEntity((*entities)[i], context);
            if (!entity)
                return std::unexpected(std::format("its entity {} ({}): {}", i, (*entities)[i].Classname(), entity.error()));
            converted.emplace_back(std::move(*entity));
        }

        if (const auto carePackage = plan->CarePackageModel())
        {
            auto model = conversion.UseDestinationStock<IW4::AssetXModel>(
                CARE_PACKAGE_MODEL,
                [](const IW4::XModel&, const AssetLookup&)
                {
                    return std::optional<std::string>();
                },
                registration,
                StockUse::REFER);
            if (!model)
                return std::unexpected(std::format("the model of the care package IW4's airdrop script needs could not be referenced: {}", model.error()));
            for (auto& entity : CarePackageEntities(*carePackage, CarePackageOrigin(*clipMap)))
                converted.emplace_back(std::move(entity));
        }

        auto text = SerializeEntities(converted);
        if (!text)
            return std::unexpected(std::format("its converted entities can't be written: {}", text.error()));

        auto& memory = conversion.GetMemory();
        auto* mapEnts = memory.Alloc<IW4::MapEnts>();
        mapEnts->name = memory.Dup(conversion.GetDestinationName().c_str());
        mapEnts->entityString = memory.Dup(text->c_str());
        mapEnts->numEntityChars = static_cast<int>(text->size() + 1u);

        const auto copy = [&memory]<typename T>(const std::vector<T>& values) -> T*
        {
            if (values.empty())
                return nullptr;
            auto* array = memory.Alloc<T>(values.size());
            std::memcpy(array, values.data(), sizeof(T) * values.size());
            return array;
        };
        mapEnts->trigger.count = static_cast<unsigned>(geometry->m_models.size());
        mapEnts->trigger.models = copy(geometry->m_models);
        mapEnts->trigger.hullCount = static_cast<unsigned>(geometry->m_hulls.size());
        mapEnts->trigger.hulls = copy(geometry->m_hulls);
        mapEnts->trigger.slabCount = static_cast<unsigned>(geometry->m_slabs.size());
        mapEnts->trigger.slabs = copy(geometry->m_slabs);

        mapEnts->stageCount = 1;
        mapEnts->stages = memory.Alloc<IW4::Stage>(1u);
        mapEnts->stages[0].name = memory.Dup("stage 0");
        mapEnts->stages[0].triggerIndex = static_cast<std::uint16_t>(NO_STAGE_TRIGGER);
        mapEnts->stages[0].sunPrimaryLightIndex = static_cast<char>(SUN_PRIMARY_LIGHT);

        registration.SetAsset(mapEnts);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> MapEntsConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_LIGHT_DEF)
            return {Isolated(LightDefNaming())};
        if (dependencyType == IW3::ASSET_TYPE_XMODEL)
            return {WorldModelIdentity(dependencyName, PublicNamesOf(query, sourceAsset.m_name))};
        if (dependencyType == IW3::ASSET_TYPE_WEAPON)
            return {EntityWeaponIdentity(dependencyName, PublicNamesOf(query, sourceAsset.m_name))};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
