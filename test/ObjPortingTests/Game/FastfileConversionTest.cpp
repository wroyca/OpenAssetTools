#include "FxTestUtils.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3ToIW4/Fastfile/FastfileConversionIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "ImageTestUtils.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "Porting/ConversionPlan.h"
#include "Porting/FastfileConversion.h"
#include "PortingTestUtils.h"
#include "SearchPath/MockSearchPath.h"
#include "SoundTestUtils.h"
#include "XModelTestUtils.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <format>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace image_test;
using namespace material_test;
using namespace sound_test;
using namespace fx_test;
using namespace xmodel_test;

namespace
{
    constexpr auto MAP_ZONE = "ff_map";
    constexpr auto UNUSED_SCRIPT = "mptype/ff_unused.gsc";

    XAssetInfoGeneric* AddIW3ImageReference(Zone& zone, const std::string& name)
    {
        auto& memory = zone.Memory();
        const auto referenceName = "," + name;
        auto* stub = memory.Alloc<IW3::GfxImage>();
        stub->name = memory.Dup(referenceName.c_str());
        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_IMAGE, referenceName, stub, {}, {}, {});
    }

    XAssetInfoGeneric* AddIW3SoundReference(Zone& zone, const std::string& name)
    {
        auto& memory = zone.Memory();
        const auto referenceName = "," + name;
        auto* stub = memory.Alloc<IW3::snd_alias_list_t>();
        stub->aliasName = memory.Dup(referenceName.c_str());
        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_SOUND, referenceName, stub, {}, {}, {});
    }

    XAssetInfoGeneric* AddIW3RawFile(Zone& zone, const std::string& name, const std::string& text)
    {
        auto& memory = zone.Memory();
        auto* file = memory.Alloc<IW3::RawFile>();
        file->name = memory.Dup(name.c_str());
        file->len = static_cast<int>(text.size());
        file->buffer = memory.Dup(text.c_str());
        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
    }

    ImageSpec ExternalImage()
    {
        ImageSpec spec;
        spec.m_external = true;
        spec.m_seed = 7;
        return spec;
    }

    struct FastfileFixture
    {
        std::unique_ptr<Zone> m_map = CreateSourceZone(GameId::IW3, MAP_ZONE);
        std::unique_ptr<Zone> m_common = CreateSourceZone(GameId::IW3, "ff_common");
        std::unique_ptr<Zone> m_localized = CreateSourceZone(GameId::IW3, "ff_localized");
        std::unique_ptr<MockSearchPath> m_resources = std::make_unique<MockSearchPath>();
        std::unique_ptr<Zone> m_stock = CreateSourceZone(GameId::IW4, "ff_stock");
        std::unique_ptr<Zone> m_supplement;

        [[nodiscard]] porting::SourceScope Scope() const
        {
            std::vector<const Zone*> dependencies{m_common.get(), m_localized.get()};
            if (m_supplement)
                dependencies.emplace_back(m_supplement.get());
            return porting::SourceScope(*m_map, dependencies, m_resources.get());
        }

        [[nodiscard]] porting::DestinationStock Stock() const
        {
            return porting::DestinationStock({m_stock.get()});
        }

        void DestroySources()
        {
            m_map.reset();
            m_common.reset();
            m_localized.reset();
            m_supplement.reset();
            m_resources.reset();
        }
    };

    struct FixtureOptions
    {
        bool m_iwi = true;
        bool m_stock_techset = true;
        bool m_conflicting_common = false;
        bool m_unsupported = false;
        bool m_unresolved_reference = false;
        bool m_refused_sound = false;
        bool m_stock_alias = false;
        bool m_lonely_sound = false;
        std::string m_marker = "";
        std::string m_vehicle = "";
        bool m_stock_vehicle = false;
        bool m_supplement_idle = false;
    };

    constexpr auto VEHICLE_FILE = "vehicles/ff_jeep";
    constexpr auto VEHICLE_NAME = "ff_jeep";

    std::string VehicleText(const std::string& type = "4 wheel", const std::string& turret = "", const std::string& engine = "ff_engine", const std::string& idle = "ff_engine")
    {
        return std::format("VEHICLEFILE\\type\\{}\\steerWheels\\1\\texureScroll\\1\\quadBarrel\\0\\bulletDamage\\1\\armorPiercingDamage\\0"
                           "\\grenadeDamage\\1\\projectileDamage\\0\\projectileSplashDamage\\1\\heavyExplosiveDamage\\1\\texureScrollScale\\2.25"
                           "\\maxSpeed\\40\\accel\\25\\rotRate\\75\\rotAccel\\150\\maxBodyPitch\\3\\maxBodyRoll\\4\\collisionDamage\\120"
                           "\\collisionSpeed\\10\\suspensionTravel\\6\\turretWeapon\\{}\\turretHorizSpanLeft\\90\\turretHorizSpanRight\\100"
                           "\\turretVertSpanUp\\20\\turretVertSpanDown\\10\\turretRotRate\\45\\lowIdleSnd\\{}\\highIdleSnd\\ff_engine_high"
                           "\\lowEngineSnd\\{}\\highEngineSnd\\ff_engine_high\\turretSpinSnd\\ff_cycle_a\\turretStopSnd\\\\engineSndSpeed\\12",
                           type,
                           turret,
                           idle,
                           engine);
    }

    float Iw3Mph(const float value)
    {
        return static_cast<float>(static_cast<double>(value) * static_cast<double>(17.6f));
    }

    void BuildFixture(FastfileFixture& fixture, const FixtureOptions& options = {})
    {
        auto& map = *fixture.m_map;
        auto* techset = AddIW3Techset2d(map);
        auto* image = AddIW3Image(map, "ff_img", ImageSpec{});
        AddIW3Material2d(map, "ff_mat_a", image, techset);
        AddIW3Material2d(map, "ff_mat_b", image, techset);

        const auto external = ExternalImage();
        auto* externalImage = AddIW3Image(map, "ff_ext", external);
        if (options.m_iwi)
            fixture.m_resources->AddFileData("images/ff_ext.iwi", AsString(MakeIwi(external, 6)));
        AddIW3Material2d(map, "ff_mat_ext", externalImage, techset);

        auto commonSpec = ImageSpec{};
        commonSpec.m_seed = 3;
        AddIW3Image(*fixture.m_common, "ff_common_img", commonSpec);
        if (options.m_conflicting_common)
        {
            auto otherSpec = ImageSpec{};
            otherSpec.m_seed = 4;
            AddIW3Image(*fixture.m_localized, "ff_common_img", otherSpec);
        }
        AddIW3Material2d(map, "ff_mat_common", AddIW3ImageReference(map, "ff_common_img"), techset);

        AddDefaultSoundList<IW3::snd_alias_list_t>(*fixture.m_localized, "ff_dialog");
        AddIW3SoundReference(map, "ff_dialog");

        SourceBuilder<IW3::snd_alias_list_t> sounds(map);
        auto* loaded = sounds.Sound("ff/shared.wav");
        auto* curve = sounds.Curve("ff_curve",
                                   {
                                       {0.0f, 1.0f},
                                       {1.0f, 0.0f}
        });
        auto* speakers = sounds.Map("", true, DEFAULT_ROUTING);
        auto first = sounds.Entry("ff_cycle_a", loaded, curve, speakers, Iw3Flags("auto", 0u));
        first.secondaryAliasName = map.Memory().Dup("ff_cycle_b");
        auto second = sounds.Entry("ff_cycle_b", loaded, curve, speakers, Iw3Flags("auto", 0u));
        second.secondaryAliasName = map.Memory().Dup("ff_cycle_a");
        if (options.m_refused_sound)
        {
            second.pitchMin = 0.2f;
            second.pitchMax = 0.6f;
        }
        sounds.List("ff_cycle_a", {first});
        sounds.List("ff_cycle_b", {second});
        if (options.m_lonely_sound)
            sounds.List("ff_lonely", {sounds.Entry("ff_lonely", loaded, curve, speakers, Iw3Flags("auto", 0u))});
        if (!options.m_vehicle.empty())
        {
            sounds.List("ff_engine", {sounds.Entry("ff_engine", loaded, curve, speakers, Iw3Flags("auto", 0u))});
            sounds.List("ff_engine_high", {sounds.Entry("ff_engine_high", loaded, curve, speakers, Iw3Flags("auto", 0u))});
            AddIW3RawFile(map, VEHICLE_FILE, options.m_vehicle);
        }

        AddIW3RawFile(map, MAP_ZONE, options.m_marker);
        AddIW3RawFile(map, UNUSED_SCRIPT, "main()\n{\n}\n");
        if (options.m_unsupported)
            AddIW3RawFile(map, "vehicles/ff_vehicle", "type car\n");
        if (options.m_unresolved_reference)
            AddIW3ImageReference(map, "ff_nowhere");

        if (options.m_supplement_idle)
        {
            fixture.m_supplement = CreateSourceZone(GameId::IW3, "ff_supplement");
            SourceBuilder<IW3::snd_alias_list_t> supplementSounds(*fixture.m_supplement);
            auto* idle = supplementSounds.Sound("ff/shared.wav");
            auto* idleCurve = supplementSounds.Curve("ff_curve",
                                                     {
                                                         {0.0f, 1.0f},
                                                         {1.0f, 0.0f}
            });
            auto* idleSpeakers = supplementSounds.Map("", true, DEFAULT_ROUTING);
            supplementSounds.List("ff_idle", {supplementSounds.Entry("ff_idle", idle, idleCurve, idleSpeakers, Iw3Flags("auto", 0u))});
        }

        auto& stock = *fixture.m_stock;
        if (options.m_stock_techset)
            AddIW4Techset2d(stock);
        SourceBuilder<IW4::snd_alias_list_t> stockSounds(stock);
        stockSounds.Sound("ff/shared.wav");
        if (options.m_stock_alias)
            AddDefaultSoundList<IW4::snd_alias_list_t>(stock, "ff_cycle_a");
        if (options.m_lonely_sound)
            AddDefaultSoundList<IW4::snd_alias_list_t>(stock, "ff_lonely");
        if (options.m_stock_vehicle)
        {
            auto* vehicle = stock.Memory().Alloc<IW4::VehicleDef>();
            vehicle->name = stock.Memory().Dup(VEHICLE_NAME);
            vehicle->type = IW4::VEH_TANK;
            vehicle->health = 7;
            stock.m_pools.AddAsset(IW4::ASSET_TYPE_VEHICLE, VEHICLE_NAME, vehicle, {}, {}, {});
        }
    }

    porting::ConversionResult ConvertFixture(FastfileFixture& fixture, Destination& destination, const porting::iw3_iw4::FastfileRequest& request = {})
    {
        porting::AssetPorter porter(fixture.Scope(), destination.m_context, fixture.Stock());
        return porting::iw3_iw4::ConvertFastfile(porter, *destination.m_zone, request);
    }

    std::string Describe(const porting::ConversionResult& result)
    {
        std::string text;
        for (const auto& diagnostic : result.m_diagnostics)
            text += std::format("[{}] {}\n", porting::FailureKindName(diagnostic.m_kind), diagnostic.m_message);
        return text;
    }

    const porting::EntryAccount* AccountOf(const porting::ConversionResult& result, const asset_type_t type, const std::string& name)
    {
        const auto found = std::ranges::find_if(result.m_entries,
                                                [type, &name](const porting::EntryAccount& entry)
                                                {
                                                    return entry.m_type == type && entry.m_name == name;
                                                });
        return found == result.m_entries.end() ? nullptr : &*found;
    }

    std::set<std::pair<asset_type_t, std::string>> AssetNames(const Zone& zone)
    {
        std::set<std::pair<asset_type_t, std::string>> names;
        for (const auto* asset : zone.m_pools)
            names.emplace(asset->m_type, asset->m_name);
        return names;
    }

    void CheckDependenciesHeld(const Zone& zone)
    {
        for (const auto* asset : zone.m_pools)
        {
            for (const auto* dependency : asset->m_dependencies)
            {
                INFO(std::format("{} -> {}", asset->m_name, dependency->m_name));
                CHECK(zone.m_pools.GetAssetOrAssetReference(dependency->m_type, dependency->m_name) == dependency);
            }
        }
    }

    constexpr auto SHARED_MATERIAL = "ff_shared_mtl";
    constexpr auto SHARED_MODEL = "ff_shared_model";
    constexpr auto SHARED_EFFECT = "fx/ff_shared_sprite";

    struct SharedMaterialFixture
    {
        std::unique_ptr<Zone> m_map = CreateSourceZone(GameId::IW3, MAP_ZONE);
        std::unique_ptr<Zone> m_stock = CreateSourceZone(GameId::IW4, "ff_stock");

        [[nodiscard]] porting::SourceScope Scope() const
        {
            return porting::SourceScope(*m_map);
        }

        [[nodiscard]] porting::DestinationStock Stock() const
        {
            return porting::DestinationStock({m_stock.get()});
        }
    };

    void BuildSharedMaterial(SharedMaterialFixture& fixture, const bool conflicting)
    {
        auto& map = *fixture.m_map;
        auto* techset = AddIW3Techset2d(map);
        auto* image = AddIW3Image(map, "ff_shared_col", ImageSpec{});
        auto* material = AddIW3Material2d(map, SHARED_MATERIAL, image, techset);
        AddIW3Model(map,
                    SHARED_MODEL,
                    ModelSpec{.m_bone_count = 1, .m_root_bone_count = 1, .m_surfaces = {SurfaceSpec{}}, .m_lod_count = 1},
                    {material},
                    nullptr,
                    false);
        auto sprite = MakeElem<IW3::FxEffectDef>(map, FxGame<IW3::FxEffectDef>::SPRITE, 1);
        sprite.visualCount = 1;
        sprite.visuals.instance.material = static_cast<IW3::Material*>(material->m_ptr);
        AddEffect<IW3::FxEffectDef>(map, SHARED_EFFECT, {sprite}, {}, {}, {material});
        AddIW3RawFile(map, MAP_ZONE, "");

        auto& stock = *fixture.m_stock;
        auto* stockTechset = AddIW4Techset2d(stock);
        if (conflicting)
        {
            auto spec = ImageSpec{};
            spec.m_seed = 9;
            AddIW4Material2d(stock, SHARED_MATERIAL, AddIW4Image(stock, "ff_stock_col", spec), stockTechset);
        }
    }

    porting::ConversionResult ConvertShared(SharedMaterialFixture& fixture, Destination& destination, const porting::iw3_iw4::FastfileRequest& request)
    {
        porting::AssetPorter porter(fixture.Scope(), destination.m_context, fixture.Stock());
        return porting::iw3_iw4::ConvertFastfile(porter, *destination.m_zone, request);
    }

    const porting::PlannedAsset* PlannedMaterial(const porting::ConversionResult& result)
    {
        const auto& assets = result.m_plan.Assets();
        const auto found = std::ranges::find_if(assets,
                                                [](const porting::PlannedAsset& planned)
                                                {
                                                    return planned.m_type == IW3::ASSET_TYPE_MATERIAL && planned.m_name == SHARED_MATERIAL;
                                                });
        return found == assets.end() ? nullptr : &*found;
    }

    std::string SharedMaterialName(const Zone& zone)
    {
        const auto* model = zone.m_pools.GetAsset<IW4::AssetXModel>(SHARED_MODEL);
        const auto* effect = zone.m_pools.GetAsset<IW4::AssetFx>(SHARED_EFFECT);
        REQUIRE(model);
        REQUIRE(effect);
        const std::string modelMaterial = model->Asset()->materialHandles[0]->info.name;
        const std::string effectMaterial = effect->Asset()->elemDefs[0].visuals.instance.material->info.name;
        CHECK(modelMaterial == effectMaterial);
        return modelMaterial;
    }

    TEST_CASE("A fastfile's dependency plan is the same in any root order and registers nothing", "[porting][iw3][iw4][fastfile][plan]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture);
        const porting::PlanPolicy policy{.m_destination_game = GameId::IW4, .m_destination_rule_types = {IW3::ASSET_TYPE_TECHNIQUE_SET}};
        std::vector<porting::PlanRoot> roots{
            {IW3::ASSET_TYPE_MATERIAL, "ff_mat_common"},
            {IW3::ASSET_TYPE_SOUND,    "ff_cycle_b"   },
            {IW3::ASSET_TYPE_MATERIAL, "ff_mat_a"     },
            {IW3::ASSET_TYPE_MATERIAL, "ff_mat_b"     },
            {IW3::ASSET_TYPE_SOUND,    "ff_cycle_a"   },
        };
        const auto first = porting::ConversionPlan::Build(fixture.Scope(), fixture.Stock(), roots, policy);
        std::ranges::reverse(roots);
        const auto second = porting::ConversionPlan::Build(fixture.Scope(), fixture.Stock(), roots, policy);

        REQUIRE(first.Assets().size() == second.Assets().size());
        for (auto i = 0uz; i < first.Assets().size(); i++)
        {
            const auto& a = first.Assets()[i];
            const auto& b = second.Assets()[i];
            CHECK(a.m_source == b.m_source);
            CHECK(a.m_parent == b.m_parent);
            CHECK(a.m_identity == b.m_identity);
            CHECK(a.m_destination_name == b.m_destination_name);
            CHECK(a.m_dependencies.size() == b.m_dependencies.size());
        }
        CHECK(first.Failures().empty());

        const auto count = [&first](const asset_type_t type, const std::string& name)
        {
            return std::ranges::count_if(first.Assets(),
                                         [type, &name](const porting::PlannedAsset& asset)
                                         {
                                             return asset.m_type == type && asset.m_name == name;
                                         });
        };
        CHECK(count(IW3::ASSET_TYPE_IMAGE, "ff_img") == 1);
        CHECK(count(IW3::ASSET_TYPE_SOUND, "ff_cycle_a") == 1);
        CHECK(count(IW3::ASSET_TYPE_SOUND, "ff_cycle_b") == 1);

        const auto* common = first.Find(*fixture.m_common->m_pools.GetAsset(IW3::ASSET_TYPE_IMAGE, "ff_common_img"));
        REQUIRE(common);
        CHECK(common->m_reached_by == porting::DependencyKind::POINTER);
        const auto* shared = first.Find(*fixture.m_map->m_pools.GetAsset(IW3::ASSET_TYPE_LOADED_SOUND, "ff/shared.wav"));
        REQUIRE(shared);
        CHECK(shared->m_identity == porting::PlanIdentity::CONTROLLED);
        CHECK(shared->m_destination_name.starts_with("porting_iw3_"));
        const auto techset = std::ranges::find_if(first.Assets(),
                                                   [](const porting::PlannedAsset& asset)
                                                   {
                                                       return asset.m_type == IW3::ASSET_TYPE_TECHNIQUE_SET;
                                                   });
        REQUIRE(techset != first.Assets().end());
        CHECK(techset->m_disposition == porting::PlanDisposition::DESTINATION_RULE);

        Destination destination(GameId::IW4, MAP_ZONE);
        CHECK(AssetNames(*destination.m_zone).empty());
    }

    TEST_CASE("A complete IW3 fastfile converts with every entry accounted for and reloads with its whole dependency graph", "[porting][iw3][iw4][fastfile]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture);
        const auto entryCount = std::ranges::distance(fixture.m_map->m_pools.begin(), fixture.m_map->m_pools.end());
        Destination destination(GameId::IW4, MAP_ZONE, true);
        porting::ConversionResult result;
        {
            result = ConvertFixture(fixture, destination);
            INFO(Describe(result));
            REQUIRE(result.m_success);
        }

        CHECK(static_cast<std::ptrdiff_t>(result.m_entries.size()) == entryCount);
        for (const auto& entry : result.m_entries)
        {
            INFO(std::format("{} {}: {} {}", entry.m_type, entry.m_name, porting::EntryOutcomeName(entry.m_outcome), entry.m_detail));
            CHECK(entry.m_outcome != porting::EntryOutcome::NOT_ATTEMPTED);
            CHECK(entry.m_outcome != porting::EntryOutcome::UNSUPPORTED);
            CHECK(entry.m_outcome != porting::EntryOutcome::FAILED);
        }
        CHECK(AccountOf(result, IW3::ASSET_TYPE_TECHNIQUE_SET, "2d")->m_outcome == porting::EntryOutcome::DESTINATION_RULE);
        CHECK(AccountOf(result, IW3::ASSET_TYPE_RAWFILE, MAP_ZONE)->m_outcome == porting::EntryOutcome::REGENERATED);
        CHECK(AccountOf(result, IW3::ASSET_TYPE_RAWFILE, UNUSED_SCRIPT)->m_outcome == porting::EntryOutcome::OPTIONAL);
        const auto* dialog = AccountOf(result, IW3::ASSET_TYPE_SOUND, "ff_dialog");
        REQUIRE(dialog);
        CHECK(dialog->m_reference);
        CHECK(dialog->m_outcome == porting::EntryOutcome::REFERENCE);
        CHECK(dialog->m_detail.contains("no converted asset needs it"));
        const auto* common = AccountOf(result, IW3::ASSET_TYPE_IMAGE, "ff_common_img");
        REQUIRE(common);
        CHECK(common->m_outcome == porting::EntryOutcome::REFERENCE);
        CHECK(common->m_destination_name == "ff_common_img");
        const auto* shared = AccountOf(result, IW3::ASSET_TYPE_LOADED_SOUND, "ff/shared.wav");
        REQUIRE(shared);
        CHECK(shared->m_outcome == porting::EntryOutcome::CONVERTED);
        CHECK(shared->m_destination_name.starts_with("porting_iw3_"));
        CHECK(result.m_capabilities.empty());

        fixture.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        for (const auto* name : {"ff_mat_a", "ff_mat_b", "ff_mat_ext", "ff_mat_common"})
            CHECK(loaded->m_pools.GetAsset<IW4::AssetMaterial>(name));
        const auto* a = loaded->m_pools.GetAsset<IW4::AssetMaterial>("ff_mat_a");
        const auto* b = loaded->m_pools.GetAsset<IW4::AssetMaterial>("ff_mat_b");
        REQUIRE(a);
        REQUIRE(b);
        CHECK(a->Asset()->textureTable[0].u.image == b->Asset()->textureTable[0].u.image);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetImage>("ff_common_img"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_cycle_a"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_cycle_b"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_dialog") == nullptr);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetLoadedSound>("ff/shared.wav") == nullptr);
        const auto* marker = loaded->m_pools.GetAsset<IW4::AssetRawFile>(MAP_ZONE);
        REQUIRE(marker);
        CHECK(marker->Asset()->len == 0);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetRawFile>(UNUSED_SCRIPT) == nullptr);
        CheckDependenciesHeld(*loaded);

        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        CHECK(iwd->Open("images/ff_ext.iwi").IsOpen());
    }

    TEST_CASE("An unreferenced fastfile entry whose name the destination has converts under a private name and leaves the native asset alone",
              "[porting][iw3][iw4][fastfile]")
    {
        const auto convert = [](FastfileFixture& fixture, Destination& destination)
        {
            BuildFixture(fixture, {.m_lonely_sound = true});
            auto result = ConvertFixture(fixture, destination);
            INFO(Describe(result));
            REQUIRE(result.m_success);
            return result;
        };

        FastfileFixture fixture;
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = convert(fixture, destination);

        REQUIRE(result.m_private_identities.size() == 1u);
        const auto& mapping = result.m_private_identities.front();
        CHECK(mapping.m_type == IW3::ASSET_TYPE_SOUND);
        CHECK(mapping.m_source_name == "ff_lonely");
        CHECK(mapping.m_destination_name.starts_with("porting_iw3_"));
        CHECK(mapping.m_limitation.contains("executable"));
        const auto* account = AccountOf(result, IW3::ASSET_TYPE_SOUND, "ff_lonely");
        REQUIRE(account);
        CHECK(account->m_outcome == porting::EntryOutcome::CONVERTED);
        CHECK(account->m_destination_name == mapping.m_destination_name);
        CHECK(std::ranges::any_of(result.m_plan.Assets(),
                                  [&mapping](const porting::PlannedAsset& asset)
                                  {
                                      return asset.m_root && asset.m_name == "ff_lonely" && asset.m_identity == porting::PlanIdentity::CONTROLLED
                                             && asset.m_destination_name == mapping.m_destination_name;
                                  }));

        FastfileFixture again;
        Destination againDestination(GameId::IW4, MAP_ZONE, true);
        CHECK(convert(again, againDestination).m_private_identities.front().m_destination_name == mapping.m_destination_name);

        const auto* native = fixture.m_stock->m_pools.GetAsset<IW4::AssetSound>("ff_lonely");
        REQUIRE(native);
        CHECK(std::string(native->Asset()->aliasName) == "ff_lonely");

        fixture.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_lonely") == nullptr);
        const auto* privateSound = loaded->m_pools.GetAsset<IW4::AssetSound>(mapping.m_destination_name);
        REQUIRE(privateSound);
        CHECK(std::string(privateSound->Asset()->aliasName) == mapping.m_destination_name);
        REQUIRE(privateSound->Asset()->count == 1u);
        CHECK(std::string(privateSound->Asset()->head[0].aliasName) == mapping.m_destination_name);
        CheckDependenciesHeld(*loaded);
    }

    TEST_CASE("A fastfile entry whose public name the request requires is refused when the destination has the name", "[porting][iw3][iw4][fastfile]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_lonely_sound = true});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        porting::iw3_iw4::FastfileRequest request;
        request.m_public_names = {
            {IW3::ASSET_TYPE_SOUND, "ff_lonely"}
        };
        const auto result = ConvertFixture(fixture, destination, request);

        CHECK(!result.m_success);
        CHECK(result.m_private_identities.empty());
        CHECK(AssetNames(*destination.m_zone).empty());
        CHECK(std::ranges::any_of(result.m_preflight,
                                  [](const porting::ConversionDiagnostic& diagnostic)
                                  {
                                      return diagnostic.m_kind == porting::FailureKind::DESTINATION_NAME_CONFLICT && diagnostic.m_message.contains("ff_lonely");
                                  }));
    }

    TEST_CASE("Explicit roots convert only their dependency closure", "[porting][iw3][iw4][fastfile]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture);
        Destination destination(GameId::IW4, MAP_ZONE, true);
        porting::iw3_iw4::FastfileRequest request;
        request.m_mode = porting::ConversionMode::ROOTS;
        request.m_roots = {
            {IW3::ASSET_TYPE_MATERIAL, "ff_mat_common"},
            {IW3::ASSET_TYPE_SOUND,    "ff_cycle_a"   },
        };
        const auto result = ConvertFixture(fixture, destination, request);
        INFO(Describe(result));
        REQUIRE(result.m_success);
        REQUIRE(result.m_entries.size() == 2u);
        for (const auto& entry : result.m_entries)
            CHECK(entry.m_outcome == porting::EntryOutcome::CONVERTED);

        fixture.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetMaterial>("ff_mat_common"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetImage>("ff_common_img"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_cycle_a"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_cycle_b"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetMaterial>("ff_mat_a") == nullptr);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetImage>("ff_img") == nullptr);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetRawFile>(MAP_ZONE) == nullptr);
        CheckDependenciesHeld(*loaded);
    }

    TEST_CASE("A material an xmodel and an effect both reach takes one planned identity, conflicting or not", "[porting][iw3][iw4][fastfile][plan]")
    {
        const auto conflicting = GENERATE(false, true);
        SharedMaterialFixture fixture;
        BuildSharedMaterial(fixture, conflicting);
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertShared(fixture, destination, {});
        INFO(Describe(result));
        REQUIRE(result.m_success);

        const auto* planned = PlannedMaterial(result);
        REQUIRE(planned);
        REQUIRE(planned->m_identities.size() == 1u);
        const auto& identity = planned->m_identities[0];
        CHECK(identity.m_kind == porting::IdentityKind::ISOLATED);
        if (conflicting)
        {
            CHECK(identity.m_identity == porting::PlanIdentity::CONTROLLED);
            CHECK(identity.m_destination_name.starts_with("porting_iw3_"));
        }
        else
        {
            CHECK(identity.m_identity == porting::PlanIdentity::PUBLIC);
            CHECK(identity.m_destination_name == SHARED_MATERIAL);
        }

        const auto loaded = WriteAndLoad(destination);
        CHECK(SharedMaterialName(*loaded) == identity.m_destination_name);
        auto materials = 0;
        for (const auto* material : loaded->m_pools.PoolAssets<IW4::AssetMaterial>())
            materials += material->IsReference() ? 0 : 1;
        CHECK(materials == 1);
        CheckDependenciesHeld(*loaded);
    }

    TEST_CASE("A material shared by explicit roots gets the same destination in either conversion order", "[porting][iw3][iw4][fastfile][plan]")
    {
        const auto conflicting = GENERATE(false, true);
        std::vector<std::set<std::pair<asset_type_t, std::string>>> results;
        std::vector<std::string> names;
        for (const auto reversed : {false, true})
        {
            SharedMaterialFixture fixture;
            BuildSharedMaterial(fixture, conflicting);
            Destination destination(GameId::IW4, MAP_ZONE, true);
            porting::iw3_iw4::FastfileRequest request;
            request.m_mode = porting::ConversionMode::ROOTS;
            request.m_roots = {
                {IW3::ASSET_TYPE_XMODEL, SHARED_MODEL },
                {IW3::ASSET_TYPE_FX,     SHARED_EFFECT},
            };
            if (reversed)
                std::ranges::reverse(request.m_roots);
            const auto result = ConvertShared(fixture, destination, request);
            INFO(Describe(result));
            REQUIRE(result.m_success);
            const auto loaded = WriteAndLoad(destination);
            names.emplace_back(SharedMaterialName(*loaded));
            results.emplace_back(AssetNames(*loaded));
        }
        CHECK(results[0] == results[1]);
        CHECK(names[0] == names[1]);
        CHECK(names[0].starts_with("porting_iw3_") == conflicting);
    }

    TEST_CASE("A material requested as an explicit root keeps its public name and shares it with the paths that reach it",
              "[porting][iw3][iw4][fastfile][plan]")
    {
        const auto conflicting = GENERATE(false, true);
        const auto materialFirst = GENERATE(false, true);
        SharedMaterialFixture fixture;
        BuildSharedMaterial(fixture, conflicting);
        Destination destination(GameId::IW4, MAP_ZONE, true);
        porting::iw3_iw4::FastfileRequest request;
        request.m_mode = porting::ConversionMode::ROOTS;
        request.m_roots = {
            {IW3::ASSET_TYPE_XMODEL,   SHARED_MODEL   },
            {IW3::ASSET_TYPE_MATERIAL, SHARED_MATERIAL},
            {IW3::ASSET_TYPE_FX,       SHARED_EFFECT  },
        };
        if (materialFirst)
            std::swap(request.m_roots[0], request.m_roots[1]);
        const auto result = ConvertShared(fixture, destination, request);
        INFO(Describe(result));
        if (conflicting)
        {
            REQUIRE(!result.m_success);
            CHECK(Describe(result).contains("[destination name conflict]"));
            CHECK(Describe(result).contains(R"(IW3 material "ff_shared_mtl")"));
            CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetMaterial>(SHARED_MATERIAL) == nullptr);
            std::ostringstream stream;
            CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
            return;
        }

        REQUIRE(result.m_success);
        const auto* planned = PlannedMaterial(result);
        REQUIRE(planned);
        CHECK(planned->m_root);
        CHECK(planned->m_destination_name == SHARED_MATERIAL);
        const auto loaded = WriteAndLoad(destination);
        CHECK(SharedMaterialName(*loaded) == SHARED_MATERIAL);
    }

    TEST_CASE("Explicit roots in any order give the same destination", "[porting][iw3][iw4][fastfile]")
    {
        std::vector<std::set<std::pair<asset_type_t, std::string>>> results;
        for (const auto reversed : {false, true})
        {
            FastfileFixture fixture;
            BuildFixture(fixture);
            Destination destination(GameId::IW4, MAP_ZONE, true);
            porting::iw3_iw4::FastfileRequest request;
            request.m_mode = porting::ConversionMode::ROOTS;
            request.m_roots = {
                {IW3::ASSET_TYPE_SOUND,    "ff_cycle_b"},
                {IW3::ASSET_TYPE_MATERIAL, "ff_mat_ext"},
                {IW3::ASSET_TYPE_MATERIAL, "ff_mat_a"  },
                {IW3::ASSET_TYPE_SOUND,    "ff_cycle_a"},
            };
            if (reversed)
                std::ranges::reverse(request.m_roots);
            const auto result = ConvertFixture(fixture, destination, request);
            INFO(Describe(result));
            REQUIRE(result.m_success);
            fixture.DestroySources();
            results.emplace_back(AssetNames(*WriteAndLoad(destination)));
        }
        CHECK(results[0] == results[1]);
    }

    TEST_CASE("Preflight failures are reported together before anything registers", "[porting][iw3][iw4][fastfile]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_iwi = false, .m_conflicting_common = true, .m_unsupported = true, .m_unresolved_reference = true, .m_stock_alias = true});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        porting::iw3_iw4::FastfileRequest request;
        request.m_public_names = {
            {IW3::ASSET_TYPE_SOUND, "ff_cycle_a"}
        };
        const auto result = ConvertFixture(fixture, destination, request);

        CHECK(!result.m_success);
        CHECK(!destination.m_zone->IsValid());
        CHECK(AssetNames(*destination.m_zone).empty());
        REQUIRE(!result.m_diagnostics.empty());
        CHECK(destination.m_zone->InvalidationReason() == result.m_diagnostics.front().m_message);

        const auto has = [&result](const porting::FailureKind kind, const std::string& part)
        {
            return std::ranges::any_of(result.m_preflight,
                                       [kind, &part](const porting::ConversionDiagnostic& diagnostic)
                                       {
                                           return diagnostic.m_kind == kind && diagnostic.m_message.contains(part);
                                       });
        };
        INFO(Describe(porting::ConversionResult{.m_diagnostics = result.m_preflight}));
        CHECK(has(porting::FailureKind::MISSING_SOURCE, "images/ff_ext.iwi"));
        CHECK(has(porting::FailureKind::CONFLICTING_SOURCE_DEFINITION, "ff_common_img"));
        CHECK(has(porting::FailureKind::UNSUPPORTED_SOURCE, "vehicles/ff_vehicle"));
        CHECK(has(porting::FailureKind::MISSING_SOURCE, "ff_nowhere"));
        CHECK(has(porting::FailureKind::DESTINATION_NAME_CONFLICT, "ff_cycle_a"));

        const auto missing = std::ranges::find_if(result.m_preflight,
                                                  [](const porting::ConversionDiagnostic& diagnostic)
                                                  {
                                                      return diagnostic.m_message.contains("images/ff_ext.iwi");
                                                  });
        REQUIRE(missing != result.m_preflight.end());
        REQUIRE(missing->m_path.size() == 2u);
        CHECK(missing->m_path[0].contains("ff_mat_ext"));
        CHECK(missing->m_path[1].contains("ff_ext"));
    }

    TEST_CASE("A conversion failure invalidates the whole destination with its kind and dependency path", "[porting][iw3][iw4][fastfile]")
    {
        SECTION("a refused source representation")
        {
            FastfileFixture fixture;
            BuildFixture(fixture, {.m_refused_sound = true});
            Destination destination(GameId::IW4, MAP_ZONE, true);
            const auto result = ConvertFixture(fixture, destination);
            REQUIRE(!result.m_success);
            CHECK(result.m_preflight.empty());
            REQUIRE(!result.m_diagnostics.empty());
            const auto& first = result.m_diagnostics.front();
            INFO(first.m_message);
            CHECK(first.m_kind == porting::FailureKind::UNSUPPORTED_SOURCE);
            CHECK(first.m_message.contains("pitch"));
            CHECK(!first.m_path.empty());
            CHECK(!destination.m_zone->IsValid());
            CHECK(std::ranges::any_of(result.m_entries,
                                      [](const porting::EntryAccount& entry)
                                      {
                                          return entry.m_outcome == porting::EntryOutcome::FAILED || entry.m_outcome == porting::EntryOutcome::NOT_ATTEMPTED;
                                      }));
        }

        SECTION("a missing destination stock dependency")
        {
            FastfileFixture fixture;
            BuildFixture(fixture, {.m_stock_techset = false});
            Destination destination(GameId::IW4, MAP_ZONE, true);
            const auto result = ConvertFixture(fixture, destination);
            REQUIRE(!result.m_success);
            REQUIRE(!result.m_diagnostics.empty());
            INFO(result.m_diagnostics.front().m_message);
            CHECK(result.m_diagnostics.front().m_kind == porting::FailureKind::MISSING_DESTINATION_STOCK);
            CHECK(!destination.m_zone->IsValid());
        }
    }

    TEST_CASE("Repeated conversions in one process share no state", "[porting][iw3][iw4][fastfile]")
    {
        std::vector<std::set<std::pair<asset_type_t, std::string>>> names;
        for (auto run = 0; run < 2; run++)
        {
            FastfileFixture fixture;
            BuildFixture(fixture);
            Destination destination(GameId::IW4, MAP_ZONE, true);
            const auto result = ConvertFixture(fixture, destination);
            INFO(Describe(result));
            REQUIRE(result.m_success);
            fixture.DestroySources();
            names.emplace_back(AssetNames(*WriteAndLoad(destination)));
        }
        CHECK(names[0] == names[1]);

        FastfileFixture unrelated;
        auto& zone = *unrelated.m_map;
        AddIW3RawFile(zone, MAP_ZONE, "");
        AddIW4Techset2d(*unrelated.m_stock);
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(unrelated, destination);
        INFO(Describe(result));
        REQUIRE(result.m_success);
        CHECK(result.m_entries.size() == 1u);
        unrelated.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        CHECK(AssetNames(*loaded) == std::set<std::pair<asset_type_t, std::string>>{{IW4::ASSET_TYPE_RAWFILE, MAP_ZONE}});
    }

    TEST_CASE("A map-owned impact table keeps the empty name only for the primary zone of a converting world", "[porting][iw3][iw4][fastfile][impactfx]")
    {
        const auto build = [](Zone& zone, const int seed)
        {
            using Game = FxGame<IW3::FxEffectDef>;
            auto elem = MakeElem<IW3::FxEffectDef>(zone, Game::OMNI, seed);
            AddEffect<IW3::FxEffectDef>(zone, "fx/ff_impact", {}, {elem});
            auto* effect = zone.m_pools.GetAsset(IW3::ASSET_TYPE_FX, "fx/ff_impact");
            auto& memory = zone.Memory();
            auto* table = memory.Alloc<IW3::FxImpactTable>();
            table->name = memory.Dup("");
            table->table = memory.Alloc<IW3::FxImpactEntry>(12u);
            table->table[0].nonflesh[1] = static_cast<IW3::FxEffectDef*>(effect->m_ptr);
            zone.m_pools.AddAsset(IW3::ASSET_TYPE_IMPACT_FX, "", table, {effect}, {}, {});
        };
        const auto stockTable = [](Zone& zone)
        {
            using Game = FxGame<IW4::FxEffectDef>;
            auto elem = MakeElem<IW4::FxEffectDef>(zone, Game::OMNI, 9);
            AddEffect<IW4::FxEffectDef>(zone, "fx/stock_impact", {}, {elem});
            AddStockImpactEffects(zone);
            auto* effect = zone.m_pools.GetAsset(IW4::ASSET_TYPE_FX, "fx/stock_impact");
            auto& memory = zone.Memory();
            auto* table = memory.Alloc<IW4::FxImpactTable>();
            table->name = memory.Dup("");
            table->table = memory.Alloc<IW4::FxImpactEntry>(15u);
            table->table[0].nonflesh[1] = static_cast<IW4::FxEffectDef*>(effect->m_ptr);
            zone.m_pools.AddAsset(IW4::ASSET_TYPE_IMPACT_FX, "", table, {effect}, {}, {});
        };

        auto map = CreateSourceZone(GameId::IW3, "mp_ffmap");
        auto common = CreateSourceZone(GameId::IW3, "ff_common");
        build(*map, 1);
        build(*common, 2);
        auto stock = CreateSourceZone(GameId::IW4, "ff_stock");
        stockTable(*stock);
        const porting::DestinationStock destinationStock({stock.get()});

        SECTION("an ordinary port keeps public-name protection")
        {
            Destination destination(GameId::IW4, "mp_iw3_ffmap");
            porting::AssetPorter porter(porting::SourceScope(*map, {common.get()}), destination.m_context, destinationStock);
            const auto ported = porter.Port<IW3::AssetImpactFx>("");
            REQUIRE(!ported);
            CHECK(ported.error().contains("would replace"));
        }

        SECTION("the permitted singleton of the primary zone registers under the empty name")
        {
            Destination destination(GameId::IW4, "mp_iw3_ffmap");
            {
                porting::AssetPorter porter(porting::SourceScope(*map, {common.get()}), destination.m_context, destinationStock);
                REQUIRE(!porter.RenameMap("mp_ffmap", "mp_iw3_ffmap"));
                REQUIRE(porter.PortPrivate<IW3::AssetFx>({"fx/ff_impact"}));
                porter.PermitMapOwnedSingleton(IW4::ASSET_TYPE_IMPACT_FX, "");
                const auto ported = porter.Port(*map->m_pools.GetAsset(IW3::ASSET_TYPE_IMPACT_FX, ""));
                INFO((ported ? std::string() : ported.error()));
                REQUIRE(ported);
                CHECK(!(*ported)->IsReference());
                porter.Complete();
            }
            map.reset();
            common.reset();
            const auto loaded = WriteAndLoad(destination);
            const auto* table = loaded->m_pools.GetAsset<IW4::AssetImpactFx>("");
            REQUIRE(table);
            const auto* effect = table->Asset()->table[0].nonflesh[1];
            REQUIRE(effect);
            CHECK(loaded->m_pools.GetAsset<IW4::AssetFx>(effect->name));
            CHECK(stock->m_pools.GetAsset<IW4::AssetImpactFx>("")->Asset()->table[0].nonflesh[1]->name == std::string("fx/stock_impact"));
        }

        SECTION("the permission doesn't reach a table of a dependency zone")
        {
            Destination destination(GameId::IW4, "mp_iw3_ffmap");
            porting::AssetPorter porter(porting::SourceScope(*map, {common.get()}), destination.m_context, destinationStock);
            porter.PermitMapOwnedSingleton(IW4::ASSET_TYPE_IMPACT_FX, "");
            const auto ported = porter.Port(*common->m_pools.GetAsset(IW3::ASSET_TYPE_IMPACT_FX, ""));
            REQUIRE(!ported);
            CHECK(ported.error().contains("would replace"));
        }

        SECTION("a fastfile without a world can't carry the map-owned table")
        {
            AddIW3RawFile(*map, "mp_ffmap", "");
            Destination destination(GameId::IW4, "mp_ffmap");
            porting::AssetPorter porter(porting::SourceScope(*map, {common.get()}), destination.m_context, destinationStock);
            const auto result = porting::iw3_iw4::ConvertFastfile(porter, *destination.m_zone, {});
            REQUIRE(!result.m_success);
            CHECK(std::ranges::any_of(result.m_preflight,
                                      [](const porting::ConversionDiagnostic& diagnostic)
                                      {
                                          return diagnostic.m_kind == porting::FailureKind::UNSUPPORTED_SOURCE && diagnostic.m_message.contains("impact table");
                                      }));
            CHECK(AssetNames(*destination.m_zone).empty());
        }
    }

    TEST_CASE("Conversion failures are classified by their innermost cause and keep their dependency path", "[porting][fastfile]")
    {
        const auto classify = [](const std::string& message)
        {
            return porting::ClassifyFailure(message);
        };
        CHECK(classify(R"(Could not port IW3 material "a" of zone "z": no zone of the source scope contains IW3 image "b")").m_kind
              == porting::FailureKind::MISSING_SOURCE);
        CHECK(classify(R"(Could not port IW3 material "a" of zone "z": no zone of the destination stock contains IW4 techniqueset "t")").m_kind
              == porting::FailureKind::MISSING_DESTINATION_STOCK);
        CHECK(classify(R"(Could not port IW3 fx "a" of zone "z": it would replace IW4 fx "a" of zone "s")").m_kind
              == porting::FailureKind::DESTINATION_NAME_CONFLICT);
        CHECK(classify("it requires the IW4x skin technique set capability, which the destination doesn't provide").m_kind
              == porting::FailureKind::INCOMPATIBLE_CAPABILITY);
        CHECK(classify("its entry 0: its pitch range leaves the clamps").m_kind == porting::FailureKind::UNSUPPORTED_SOURCE);

        const auto nested = classify(R"(Could not port IW3 xmodel "m" of zone "z": the material "a" of surface 0 could not be ported: )"
                                     R"(Could not port IW3 material "a" of zone "z": it would replace IW4 material "a" of zone "s", )"
                                     R"(and its image: no zone of the destination stock contains IW4 techniqueset "t")");
        CHECK(nested.m_kind == porting::FailureKind::MISSING_DESTINATION_STOCK);
        REQUIRE(nested.m_path.size() == 2u);
        CHECK(nested.m_path[0] == R"(IW3 xmodel "m" of zone "z")");
        CHECK(nested.m_path[1] == R"(IW3 material "a" of zone "z")");
    }

    TEST_CASE("The capability manifest separates world and dependency requirements and marks those checked too late", "[porting][fastfile]")
    {
        const std::vector<porting::RuntimeRequirement> requirements{
            {porting::RuntimeCapability::IW4X_IW3_REFLECTION_PROBES, IW4::ASSET_TYPE_GFXWORLD, "maps/mp/mp_x.d3dbsp"},
            {porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE,        IW4::ASSET_TYPE_MATERIAL, "mtl_a"              },
            {porting::RuntimeCapability::IW4X_MIXED_LIT_SORT,        IW4::ASSET_TYPE_MATERIAL, "mtl_b"              },
            {porting::RuntimeCapability::IW4X_IW3_DESTRUCTIBLES,     IW4::ASSET_TYPE_RAWFILE,  "maps/mp/mp_x.gsc"   },
            {porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE,        IW4::ASSET_TYPE_MATERIAL, "mtl_a"              },
        };
        const auto manifest = porting::CapabilityManifest(requirements,
                                                          [](const porting::RuntimeRequirement& requirement)
                                                          {
                                                              return requirement.m_asset_name.starts_with("maps/");
                                                          });
        REQUIRE(manifest.size() == 4u);
        for (const auto& record : manifest)
        {
            CHECK(record.m_world == record.m_asset_name.starts_with("maps/"));
            const auto late = record.m_capability == porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE
                              || record.m_capability == porting::RuntimeCapability::IW4X_MIXED_LIT_SORT;
            CHECK(record.m_checked_before_use == !late);
            CHECK(record.m_side == porting::RuntimeCapabilitySide(record.m_capability));
        }
    }

    TEST_CASE("A zone marker's zone builder log is kept in the conversion result and the destination marker is empty", "[porting][iw3][iw4][fastfile][marker]")
    {
        const std::string log = "Sound file 'sound/ff/missing_a.wav' not found\nSound file 'sound/ff/missing_b.wav' not found\n";
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_marker = log});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);
        INFO(Describe(result));
        REQUIRE(result.m_success);

        const auto* marker = AccountOf(result, IW3::ASSET_TYPE_RAWFILE, MAP_ZONE);
        REQUIRE(marker);
        CHECK(marker->m_outcome == porting::EntryOutcome::REGENERATED);
        CHECK(marker->m_destination_name == MAP_ZONE);
        CHECK(marker->m_detail.contains(std::format("{}-byte zone builder log (2 lines)", log.size())));
        REQUIRE(result.m_source_metadata.size() == 1u);
        CHECK(result.m_source_metadata.front().m_type == IW3::ASSET_TYPE_RAWFILE);
        CHECK(result.m_source_metadata.front().m_name == MAP_ZONE);
        CHECK(result.m_source_metadata.front().m_kind == "zone builder log");
        CHECK(result.m_source_metadata.front().m_contents == log);

        fixture.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        const auto* written = loaded->m_pools.GetAsset<IW4::AssetRawFile>(MAP_ZONE);
        REQUIRE(written);
        CHECK(written->Asset()->len == 0);
        CheckDependenciesHeld(*loaded);
    }

    TEST_CASE("An empty zone marker leaves no source metadata", "[porting][iw3][iw4][fastfile][marker]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture);
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);
        INFO(Describe(result));
        REQUIRE(result.m_success);
        CHECK(result.m_source_metadata.empty());
        const auto* marker = AccountOf(result, IW3::ASSET_TYPE_RAWFILE, MAP_ZONE);
        REQUIRE(marker);
        CHECK(marker->m_detail == "the zone's empty marker rawfile, named after the destination zone");
    }

    TEST_CASE("A zone marker whose payload is not text is refused", "[porting][iw3][iw4][fastfile][marker]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_marker = std::string("log\x01\x02", 5u)});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);
        CHECK(!result.m_success);
        CHECK(result.m_source_metadata.empty());
        CHECK(std::ranges::any_of(result.m_diagnostics,
                                  [](const porting::ConversionDiagnostic& diagnostic)
                                  {
                                      return diagnostic.m_message.contains("not the zone builder's text log: byte 3 is 0x01");
                                  }));
        CHECK(!destination.m_zone->IsValid());
    }

    TEST_CASE("A zone marker that would not name the destination zone is refused", "[porting][iw3][iw4][fastfile][marker]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture);
        Destination destination(GameId::IW4, "ff_elsewhere", true);
        const auto result = ConvertFixture(fixture, destination);
        CHECK(!result.m_success);
        CHECK(std::ranges::any_of(result.m_diagnostics,
                                  [](const porting::ConversionDiagnostic& diagnostic)
                                  {
                                      return diagnostic.m_message.contains(R"(would not name the destination zone "ff_elsewhere")");
                                  }));
    }

    TEST_CASE("An IW3 vehicle definition converts to an IW4 vehicle under its vehicle type name with its named sounds", "[porting][iw3][iw4][fastfile][vehicle]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_vehicle = VehicleText()});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);
        INFO(Describe(result));
        REQUIRE(result.m_success);

        const auto* account = AccountOf(result, IW3::ASSET_TYPE_RAWFILE, VEHICLE_FILE);
        REQUIRE(account);
        CHECK(account->m_outcome == porting::EntryOutcome::CONVERTED);
        CHECK(account->m_destination_name == VEHICLE_NAME);
        CHECK(result.m_private_identities.empty());
        const auto* engine = AccountOf(result, IW3::ASSET_TYPE_SOUND, "ff_engine");
        REQUIRE(engine);
        CHECK(engine->m_outcome == porting::EntryOutcome::CONVERTED);

        fixture.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetRawFile>(VEHICLE_FILE) == nullptr);
        const auto* vehicle = loaded->m_pools.GetAsset<IW4::AssetVehicle>(VEHICLE_NAME);
        REQUIRE(vehicle);
        const auto& def = *vehicle->Asset();
        CHECK(std::string(def.name) == VEHICLE_NAME);
        CHECK(def.type == IW4::VEH_WHEELS_4);
        CHECK(def.health == 99999);
        CHECK(def.quadBarrel == 0);
        CHECK(def.texScrollScale == 2.25f);
        CHECK(def.topSpeed == Iw3Mph(40.0f));
        CHECK(def.vehPhysDef.topSpeed == def.topSpeed);
        CHECK(def.accel == Iw3Mph(25.0f));
        CHECK(def.collisionSpeed == Iw3Mph(10.0f));
        CHECK(def.engineSndSpeed == Iw3Mph(12.0f));
        CHECK(def.rotRate == 75.0f);
        CHECK(def.rotAccel == 150.0f);
        CHECK(def.maxBodyPitch == 3.0f);
        CHECK(def.maxBodyRoll == 4.0f);
        CHECK(def.collisionDamage == 120.0f);
        CHECK(def.suspensionTravel == 6.0f);
        CHECK(def.maxSteeringAngle == 45.0f);
        CHECK(def.bulletDamage == 1);
        CHECK(def.armorPiercingDamage == 0);
        CHECK(def.grenadeDamage == 1);
        CHECK(def.projectileDamage == 0);
        CHECK(def.projectileSplashDamage == 1);
        CHECK(def.heavyExplosiveDamage == 1);
        CHECK(def.turretHorizSpanLeft == 90.0f);
        CHECK(def.turretHorizSpanRight == 100.0f);
        CHECK(def.turretVertSpanUp == 20.0f);
        CHECK(def.turretVertSpanDown == 10.0f);
        CHECK(def.turretRotRate == 45.0f);
        CHECK(def.turretWeapon == nullptr);
        CHECK(std::string(def.turretWeaponName ? def.turretWeaponName : "").empty());
        CHECK(def.vehPhysDef.physicsEnabled == 0);
        CHECK(def.vehPhysDef.physPreset == nullptr);
        CHECK(def.trophyEnabled == 0);
        CHECK(def.compassFriendlyIcon == nullptr);
        CHECK(def.killcamOffset[1] == 1000.0f);
        REQUIRE(def.idleLowSnd.name);
        CHECK(std::string(def.idleLowSnd.name->soundName) == "ff_engine");
        REQUIRE(def.idleHighSnd.name);
        CHECK(std::string(def.idleHighSnd.name->soundName) == "ff_engine_high");
        REQUIRE(def.engineLowSnd.name);
        CHECK(std::string(def.engineLowSnd.name->soundName) == "ff_engine");
        REQUIRE(def.engineHighSnd.name);
        CHECK(std::string(def.engineHighSnd.name->soundName) == "ff_engine_high");
        REQUIRE(def.turretSpinSnd.name);
        CHECK(std::string(def.turretSpinSnd.name->soundName) == "ff_cycle_a");
        CHECK(def.turretStopSnd.name == nullptr);
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_engine"));
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_cycle_a"));
        CheckDependenciesHeld(*loaded);
    }

    TEST_CASE("An IW3 vehicle definition keeps its public name and is refused when the destination has a native vehicle of that name",
              "[porting][iw3][iw4][fastfile][vehicle]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_vehicle = VehicleText(), .m_stock_vehicle = true});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);

        CHECK(!result.m_success);
        CHECK(result.m_private_identities.empty());
        CHECK(AssetNames(*destination.m_zone).empty());
        CHECK(std::ranges::any_of(result.m_preflight,
                                  [](const porting::ConversionDiagnostic& diagnostic)
                                  {
                                      return diagnostic.m_kind == porting::FailureKind::DESTINATION_NAME_CONFLICT && diagnostic.m_message.contains(VEHICLE_FILE);
                                  }));
        const auto* native = fixture.m_stock->m_pools.GetAsset<IW4::AssetVehicle>(VEHICLE_NAME);
        REQUIRE(native);
        CHECK(native->Asset()->health == 7);
    }

    TEST_CASE("IW3 vehicle definitions with values IW4 has no established counterpart for are refused before anything registers",
              "[porting][iw3][iw4][fastfile][vehicle]")
    {
        const auto [text, reason] = GENERATE(table<std::string, std::string>({
            {VehicleText("boat"),                                          R"(its type "boat" has no established IW4 counterpart)"},
            {VehicleText("plane"),                                         R"(its type "plane" has no established IW4 counterpart)"},
            {VehicleText("artillery"),                                     R"(its type "artillery" has no established IW4 counterpart)"},
            {VehicleText("hovercraft"),                                    R"(its type "hovercraft" is none of the six IW3 reads)"},
            {"VEHICLEFILE\\type\\tank\\texureScroll\\0",                   "texureScroll 0"},
            {"VEHICLEFILE\\type\\tank\\texureScroll\\1\\quadBarrel\\1",    "quadBarrel"},
            {"VEHICLEFILE\\type\\tank\\texureScroll\\1\\wheelBase\\3",     R"(its key "wheelBase" is none of the 33)"},
            {"VEHICLEFILE\\type\\tank\\texureScroll\\1\\type\\tank",       R"(it sets its key "type" twice)"},
            {"VEHICLEFILE\\type\\tank\\texureScroll\\1\\maxSpeed\\fast",   R"(its maxSpeed "fast" is not a number)"},
            {"VEHICLEFILE\\type\\tank\\texureScroll\\1\\maxSpeed",         R"(its key "maxSpeed" has no value)"},
        }));
        INFO(text);
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_vehicle = text});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);

        CHECK(!result.m_success);
        CHECK(AssetNames(*destination.m_zone).empty());
        CHECK(std::ranges::any_of(result.m_preflight,
                                  [&reason](const porting::ConversionDiagnostic& diagnostic)
                                  {
                                      return diagnostic.m_kind == porting::FailureKind::UNSUPPORTED_SOURCE && diagnostic.m_message.contains(VEHICLE_FILE)
                                             && diagnostic.m_message.contains(reason);
                                  }));
    }

    TEST_CASE("An IW3 vehicle definition whose turret weapon or sound no source zone holds is refused with the missing dependency",
              "[porting][iw3][iw4][fastfile][vehicle]")
    {
        const auto [text, missing] = GENERATE(table<std::string, std::string>({
            {VehicleText("tank", "ff_cannon_mp"),       "ff_cannon_mp"},
            {VehicleText("helicopter", "", "ff_rotor"), "ff_rotor"    },
            {VehicleText("helicopter", "", "ff_engine", "ff_idle"), "ff_idle"},
        }));
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_vehicle = text});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);

        INFO(Describe(result));
        CHECK(!result.m_success);
        CHECK(AssetNames(*destination.m_zone).empty());
        REQUIRE(!result.m_diagnostics.empty());
        CHECK(result.m_diagnostics.front().m_kind == porting::FailureKind::MISSING_SOURCE);
        CHECK(result.m_diagnostics.front().m_message.contains(missing));
        CHECK(std::ranges::any_of(result.m_diagnostics.front().m_path,
                                  [](const std::string& step)
                                  {
                                      return step.contains(VEHICLE_FILE);
                                  }));
    }

    TEST_CASE("An IW3 vehicle definition whose sound only a supplementary source zone holds converts with it from that zone", "[porting][iw3][iw4][fastfile][vehicle]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_vehicle = VehicleText("helicopter", "", "ff_engine", "ff_idle"), .m_supplement_idle = true});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);
        INFO(Describe(result));
        REQUIRE(result.m_success);

        const auto* account = AccountOf(result, IW3::ASSET_TYPE_RAWFILE, VEHICLE_FILE);
        REQUIRE(account);
        CHECK(account->m_outcome == porting::EntryOutcome::CONVERTED);
        CHECK(AccountOf(result, IW3::ASSET_TYPE_SOUND, "ff_idle") == nullptr);

        fixture.DestroySources();
        const auto loaded = WriteAndLoad(destination);
        const auto* vehicle = loaded->m_pools.GetAsset<IW4::AssetVehicle>(VEHICLE_NAME);
        REQUIRE(vehicle);
        REQUIRE(vehicle->Asset()->idleLowSnd.name);
        CHECK(std::string(vehicle->Asset()->idleLowSnd.name->soundName) == "ff_idle");
        CHECK(loaded->m_pools.GetAsset<IW4::AssetSound>("ff_idle"));
        CheckDependenciesHeld(*loaded);
    }

    TEST_CASE("An IW3 vehicle definition whose low and high sounds can't be blended is refused and invalidates the destination", "[porting][iw3][iw4][fastfile][vehicle]")
    {
        FastfileFixture fixture;
        BuildFixture(fixture, {.m_vehicle = VehicleText("4 wheel", "", "ff_engine", "ff_cycle_a")});
        Destination destination(GameId::IW4, MAP_ZONE, true);
        const auto result = ConvertFixture(fixture, destination);

        INFO(Describe(result));
        CHECK(!result.m_success);
        CHECK(!destination.m_zone->IsValid());
        CHECK(std::ranges::any_of(result.m_diagnostics,
                                  [](const porting::ConversionDiagnostic& diagnostic)
                                  {
                                      return diagnostic.m_message.contains(VEHICLE_FILE)
                                             && diagnostic.m_message.contains(R"(its lowIdleSnd and highIdleSnd can't be blended: the engine blends "ff_cycle_a" with "ff_engine_high")")
                                             && diagnostic.m_message.contains("one or both has a secondary alias");
                                  }));
        const auto* account = AccountOf(result, IW3::ASSET_TYPE_RAWFILE, VEHICLE_FILE);
        REQUIRE(account);
        CHECK(account->m_outcome == porting::EntryOutcome::FAILED);
    }
} // namespace
