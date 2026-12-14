#include "WorldBrushPlan.h"

#include <array>
#include <charconv>
#include <cmath>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::array BRUSH_TRIGGER_CLASSES{
            std::string_view("trigger_use"),
            std::string_view("trigger_use_touch"),
            std::string_view("trigger_multiple"),
            std::string_view("trigger_hurt"),
            std::string_view("trigger_once"),
            std::string_view("trigger_damage"),
        };

        enum class Use : unsigned char
        {
            NONE = 0,
            BRUSH = 1,
            TRIGGER = 2,
        };
    } // namespace

    bool IsBrushTriggerClass(const std::string_view classname)
    {
        for (const auto name : BRUSH_TRIGGER_CLASSES)
        {
            if (SameKey(name, classname))
                return true;
        }
        return false;
    }

    std::expected<std::optional<unsigned>, std::string> InlineModelOf(const MapEntity& entity)
    {
        const auto* model = entity.Last("model");
        if (!model || !model->starts_with('*'))
            return std::nullopt;

        unsigned index = 0u;
        const auto* begin = model->data() + 1;
        const auto* end = model->data() + model->size();
        const auto [last, error] = std::from_chars(begin, end, index);
        if (error != std::errc() || last != end || begin == end)
            return std::unexpected(std::format(R"(its model "{}" is not "*" followed by a brush model number)", *model));
        return index;
    }

    bool NamesCarePackage(const std::vector<MapEntity>& entities)
    {
        for (const auto& entity : entities)
        {
            const auto* name = entity.Last("targetname");
            if (name && (*name == CARE_PACKAGE_TARGETNAME || *name == AIRDROP_CRATE_TARGETNAME))
                return true;
        }
        return false;
    }

    std::array<float, 3> CarePackageOrigin(const IW3::clipMap_t& clipMap)
    {
        const auto& world = clipMap.cmodels[0];
        return {
            std::round((world.mins[0] + world.maxs[0]) * 0.5f),
            std::round((world.mins[1] + world.maxs[1]) * 0.5f),
            std::round(world.mins[2] - CARE_PACKAGE_DEPTH),
        };
    }

    std::vector<MapEntity> CarePackageEntities(const unsigned brushModel, const std::array<float, 3>& origin)
    {
        const auto position = std::format("{} {} {}", origin[0], origin[1], origin[2]);
        return {
            MapEntity{.m_properties = {{"classname", "script_brushmodel"},
                                       {"origin", position},
                                       {"model", std::format("*{}", brushModel)},
                                       {"targetname", CARE_PACKAGE_COLLISION_TARGETNAME},
                                       {"script_gameobjectname", CARE_PACKAGE_GAMEOBJECT}}},
            MapEntity{.m_properties = {{"classname", "script_model"},
                                       {"origin", position},
                                       {"model", CARE_PACKAGE_MODEL},
                                       {"targetname", CARE_PACKAGE_TARGETNAME},
                                       {"target", CARE_PACKAGE_COLLISION_TARGETNAME}}},
        };
    }

    std::expected<WorldBrushPlan, std::string>
        WorldBrushPlan::Make(const IW3::clipMap_t& clipMap, const std::vector<MapEntity>* entities, const IW3::GfxWorld* world)
    {
        WorldBrushPlan plan;
        plan.m_source_model_count = clipMap.numSubModels;
        std::vector<unsigned char> uses(clipMap.numSubModels, static_cast<unsigned char>(Use::NONE));

        if (entities)
        {
            for (auto i = 0u; i < entities->size(); i++)
            {
                const auto& entity = (*entities)[i];
                auto model = InlineModelOf(entity);
                if (!model)
                    return std::unexpected(std::format("its entity {} ({}): {}", i, entity.Classname(), model.error()));
                if (!*model)
                    continue;
                const auto index = **model;
                if (index == 0u || index >= clipMap.numSubModels)
                    return std::unexpected(std::format("its entity {} ({}) names brush model {}, and its clip map has brush models 1 to {}",
                                                       i,
                                                       entity.Classname(),
                                                       index,
                                                       clipMap.numSubModels > 0u ? clipMap.numSubModels - 1u : 0u));
                if (IsBrushTriggerClass(entity.Classname()))
                {
                    if ((uses[index] & static_cast<unsigned char>(Use::TRIGGER)) == 0u)
                        plan.m_triggers.emplace_back(index);
                    uses[index] |= static_cast<unsigned char>(Use::TRIGGER);
                }
                else
                    uses[index] |= static_cast<unsigned char>(Use::BRUSH);
            }
        }

        for (auto list = 0u; list < 2u; list++)
        {
            for (auto i = 0u; i < clipMap.dynEntCount[list] && clipMap.dynEntDefList[list]; i++)
            {
                const auto brushModel = clipMap.dynEntDefList[list][i].brushModel;
                if (brushModel != 0u && brushModel < clipMap.numSubModels)
                    uses[brushModel] |= static_cast<unsigned char>(Use::BRUSH);
            }
        }

        plan.m_brush_of_source.assign(clipMap.numSubModels, std::nullopt);
        plan.m_trigger_of_source.assign(clipMap.numSubModels, std::nullopt);
        for (auto i = 0u; i < clipMap.numSubModels; i++)
        {
            const auto use = uses[i];
            const auto triggerOnly = i != 0u && use == static_cast<unsigned char>(Use::TRIGGER);
            if (triggerOnly && world && static_cast<int>(i) < world->modelCount && world->models[i].surfaceCount != 0u)
            {
                return std::unexpected(
                    std::format("its brush model {} is named only by triggers, which IW4 builds from trigger models, and it draws {} surfaces, "
                                "which IW4 would then keep without a brush model",
                                i,
                                world->models[i].surfaceCount));
            }
            if (!triggerOnly)
            {
                plan.m_brush_of_source[i] = static_cast<unsigned>(plan.m_kept.size());
                plan.m_kept.emplace_back(i);
            }
        }
        for (auto i = 0u; i < plan.m_triggers.size(); i++)
            plan.m_trigger_of_source[plan.m_triggers[i]] = i;
        plan.m_care_package = entities && clipMap.numSubModels > 0u && !NamesCarePackage(*entities);
        return plan;
    }

    unsigned WorldBrushPlan::SourceModelCount() const
    {
        return m_source_model_count;
    }

    unsigned WorldBrushPlan::BrushModelCount() const
    {
        return static_cast<unsigned>(m_kept.size()) + (m_care_package ? 1u : 0u);
    }

    unsigned WorldBrushPlan::SourceModelOf(const unsigned brushModel) const
    {
        return m_kept.at(brushModel);
    }

    std::optional<unsigned> WorldBrushPlan::CarePackageModel() const
    {
        if (!m_care_package)
            return std::nullopt;
        return static_cast<unsigned>(m_kept.size());
    }

    std::optional<unsigned> WorldBrushPlan::BrushModelOf(const unsigned sourceModel) const
    {
        return sourceModel < m_brush_of_source.size() ? m_brush_of_source[sourceModel] : std::nullopt;
    }

    std::optional<unsigned> WorldBrushPlan::TriggerModelOf(const unsigned sourceModel) const
    {
        return sourceModel < m_trigger_of_source.size() ? m_trigger_of_source[sourceModel] : std::nullopt;
    }

    const std::vector<unsigned>& WorldBrushPlan::TriggerSourceModels() const
    {
        return m_triggers;
    }

    bool WorldBrushPlan::IsIdentity() const
    {
        return !m_care_package && m_kept.size() == m_source_model_count;
    }

    const IW3::clipMap_t* FindSourceClipMap(const ConversionContext& conversion, const std::string& bspName)
    {
        const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_CLIPMAP_PVS, bspName);
        if (!asset || asset->IsReference())
            return nullptr;
        return static_cast<const IW3::clipMap_t*>(asset->m_ptr);
    }

    const IW3::GfxWorld* FindSourceGfxWorld(const ConversionContext& conversion, const std::string& bspName)
    {
        const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_GFXWORLD, bspName);
        if (!asset || asset->IsReference())
            return nullptr;
        return static_cast<const IW3::GfxWorld*>(asset->m_ptr);
    }

    std::expected<std::vector<MapEntity>, std::string> SourceEntities(const IW3::MapEnts& entities)
    {
        if (!entities.entityString || entities.numEntityChars <= 0)
            return std::unexpected("it has no entity string");
        return ParseEntityString(std::string_view(entities.entityString, static_cast<std::size_t>(entities.numEntityChars)));
    }

    std::expected<WorldBrushPlan, std::string> PlanWorldBrushModels(const ConversionContext& conversion, const std::string& bspName)
    {
        const auto* clipMap = FindSourceClipMap(conversion, bspName);
        if (!clipMap)
            return std::unexpected(std::format(R"(no source zone holds the clip map "{}")", bspName));

        std::optional<std::vector<MapEntity>> entities;
        if (clipMap->mapEnts)
        {
            auto parsed = SourceEntities(*clipMap->mapEnts);
            if (!parsed)
                return std::unexpected(std::format("its map entities can't be read: {}", parsed.error()));
            entities = std::move(*parsed);
        }
        return WorldBrushPlan::Make(*clipMap, entities ? &*entities : nullptr, FindSourceGfxWorld(conversion, bspName));
    }
} // namespace porting::iw3_iw4
