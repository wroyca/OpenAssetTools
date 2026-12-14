#pragma once

#include "EntityString.h"
#include "Game/IW3/IW3.h"
#include "Porting/ConversionContext.h"

#include <array>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr unsigned NO_STAGE_TRIGGER = 1024u;

    constexpr auto CARE_PACKAGE_TARGETNAME = "care_package";
    constexpr auto AIRDROP_CRATE_TARGETNAME = "airdrop_crate";
    constexpr auto CARE_PACKAGE_COLLISION_TARGETNAME = "iw3_care_package_collision";
    constexpr auto CARE_PACKAGE_GAMEOBJECT = "airdrop_pallet";
    constexpr auto CARE_PACKAGE_MODEL = "com_plasticcase_friendly";
    constexpr auto CARE_PACKAGE_MATERIAL = "clip_nosight_metal";
    constexpr int CARE_PACKAGE_SURFACE_FLAGS = 0xD440A0;
    constexpr int CARE_PACKAGE_CONTENTS = 0x8031640;
    constexpr float CARE_PACKAGE_MIDPOINT[3]{-1.0f, 0.25f, 15.0f};
    constexpr float CARE_PACKAGE_HALF_SIZE[3]{29.0f, 16.75f, 15.0f};
    constexpr float CARE_PACKAGE_DEPTH = 2048.0f;

    [[nodiscard]] bool NamesCarePackage(const std::vector<MapEntity>& entities);
    [[nodiscard]] std::array<float, 3> CarePackageOrigin(const IW3::clipMap_t& clipMap);
    [[nodiscard]] std::vector<MapEntity> CarePackageEntities(unsigned brushModel, const std::array<float, 3>& origin);

    [[nodiscard]] bool IsBrushTriggerClass(std::string_view classname);
    [[nodiscard]] std::expected<std::optional<unsigned>, std::string> InlineModelOf(const MapEntity& entity);

    class WorldBrushPlan
    {
    public:
        [[nodiscard]] static std::expected<WorldBrushPlan, std::string>
            Make(const IW3::clipMap_t& clipMap, const std::vector<MapEntity>* entities, const IW3::GfxWorld* world);

        [[nodiscard]] unsigned SourceModelCount() const;
        [[nodiscard]] unsigned BrushModelCount() const;
        [[nodiscard]] unsigned SourceModelOf(unsigned brushModel) const;
        [[nodiscard]] std::optional<unsigned> CarePackageModel() const;
        [[nodiscard]] std::optional<unsigned> BrushModelOf(unsigned sourceModel) const;
        [[nodiscard]] std::optional<unsigned> TriggerModelOf(unsigned sourceModel) const;
        [[nodiscard]] const std::vector<unsigned>& TriggerSourceModels() const;
        [[nodiscard]] bool IsIdentity() const;

    private:
        unsigned m_source_model_count = 0u;
        std::vector<unsigned> m_kept;
        std::vector<std::optional<unsigned>> m_brush_of_source;
        std::vector<std::optional<unsigned>> m_trigger_of_source;
        std::vector<unsigned> m_triggers;
        bool m_care_package = false;
    };

    [[nodiscard]] const IW3::clipMap_t* FindSourceClipMap(const ConversionContext& conversion, const std::string& bspName);
    [[nodiscard]] const IW3::GfxWorld* FindSourceGfxWorld(const ConversionContext& conversion, const std::string& bspName);
    [[nodiscard]] std::expected<std::vector<MapEntity>, std::string> SourceEntities(const IW3::MapEnts& entities);
    [[nodiscard]] std::expected<WorldBrushPlan, std::string> PlanWorldBrushModels(const ConversionContext& conversion, const std::string& bspName);
} // namespace porting::iw3_iw4
