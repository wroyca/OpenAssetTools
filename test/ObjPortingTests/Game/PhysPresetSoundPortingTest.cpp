#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3/MaterialConstantsIW3.h"
#include "Game/IW3IW4/PhysicsSoundTransfer.h"
#include "Game/IW3IW4/StreamedSoundTransfer.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/MaterialConstantsIW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/SearchPaths.h"
#include "SoundTestUtils.h"
#include "StockMaterialUtils.h"
#include "StockTestUtils.h"
#include "ZoneWriting.h"

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;
using namespace sound_test;

namespace
{
    template<typename List_t> struct PhysicsGame;

    template<> struct PhysicsGame<IW3::snd_alias_list_t>
    {
        using SoundAsset = IW3::AssetSound;
        using PresetAsset = IW3::AssetPhysPreset;
        static constexpr auto GAME = GameId::IW3;
        static constexpr std::span<const char* const> SURFACES{IW3::surfaceTypeNames};

        static int Flags(const unsigned type = 1u)
        {
            return Iw3Flags("physics", 0u, type);
        }

        static XAssetInfoGeneric* Preset(Zone& zone, const std::string& name, const char* prefix, bool)
        {
            return AddIW3PhysPreset(zone, name, 10.0f, prefix, false);
        }
    };

    template<> struct PhysicsGame<IW4::snd_alias_list_t>
    {
        using SoundAsset = IW4::AssetSound;
        using PresetAsset = IW4::AssetPhysPreset;
        static constexpr auto GAME = GameId::IW4;
        static constexpr std::span<const char* const> SURFACES{IW4::surfaceTypeNames};

        static int Flags(const unsigned type = 1u)
        {
            return Iw4Flags("physics", 0u, type);
        }

        static XAssetInfoGeneric* Preset(Zone& zone, const std::string& name, const char* prefix, const bool perSurface)
        {
            return AddIW4PhysPreset(zone, name, 10.0f, prefix, perSurface, false);
        }
    };

    template<typename List_t> class PhysicsSource
    {
        using Game = PhysicsGame<List_t>;

    public:
        explicit PhysicsSource(const std::string& zoneName)
            : m_builder(Game::GAME, zoneName),
              m_curve(m_builder.Curve(zoneName + "_curve",
                                      {
                                          {0.0f, 1.0f},
                                          {1.0f, 0.0f}
        })),
              m_map(m_builder.Map("physics_map", false, DEFAULT_ROUTING))
        {
        }

        typename GameTypes<List_t>::Alias Entry(const std::string& listName, const std::string& soundName)
        {
            auto* sound = m_sounds[soundName];
            if (!sound)
                sound = m_sounds[soundName] = m_builder.Sound(soundName);
            return m_builder.Entry(listName, sound, m_curve, m_map, Game::Flags());
        }

        List_t* List(const std::string& name, const std::vector<std::string>& sounds, const char* secondary = nullptr)
        {
            std::vector<typename GameTypes<List_t>::Alias> entries;
            for (const auto& sound : sounds)
            {
                entries.emplace_back(Entry(name, sound));
                if (secondary)
                    entries.back().secondaryAliasName = m_builder.m_zone->Memory().Dup(secondary);
            }
            return m_builder.List(name, entries);
        }

        XAssetInfoGeneric* Preset(const std::string& name, const char* prefix, const bool perSurface = false)
        {
            return Game::Preset(*m_builder.m_zone, name, prefix, perSurface);
        }

        Zone& GetZone()
        {
            return *m_builder.m_zone;
        }

        void Reset()
        {
            m_builder.m_zone.reset();
        }

        SourceBuilder<List_t> m_builder;

    private:
        typename GameTypes<List_t>::SndCurve* m_curve;
        typename GameTypes<List_t>::SpeakerMap* m_map;
        std::map<std::string, typename GameTypes<List_t>::LoadedSound*> m_sounds;
    };

    template<typename Preset_t> const Preset_t& PresetIn(const Zone& zone, const asset_type_t type, const std::string& name)
    {
        const auto* asset = zone.m_pools.GetAsset(type, name);
        REQUIRE(asset);
        return *static_cast<const Preset_t*>(asset->m_ptr);
    }

    template<typename List_t> const List_t* ListIn(const Zone& zone, const std::vector<const Zone*>& stock, const asset_type_t type, const std::string& name)
    {
        if (const auto* asset = zone.m_pools.GetAsset(type, name); asset && !asset->IsReference())
            return static_cast<const List_t*>(asset->m_ptr);
        for (const auto* stockZone : stock)
        {
            if (const auto* asset = stockZone->m_pools.GetAsset(type, name); asset && !asset->IsReference())
                return static_cast<const List_t*>(asset->m_ptr);
        }
        return nullptr;
    }

    template<typename List_t>
    std::string SelectedSound(const Zone& zone,
                              const std::vector<const Zone*>& stock,
                              const std::string& prefix,
                              const bool perSurface,
                              const std::size_t surface,
                              const std::span<const char* const> surfaces)
    {
        const auto type = PhysicsGame<List_t>::SoundAsset::EnumEntry;
        const auto* list = perSurface && surface > 0u ? ListIn<List_t>(zone, stock, type, std::format("{}_{}", prefix, surfaces[surface])) : nullptr;
        if (!list)
            list = ListIn<List_t>(zone, stock, type, std::format("{}_default", prefix));
        if (!list)
            return "(none)";
        std::string sounds;
        for (auto i = 0; i < list->count; i++)
            sounds += std::format("{}{}", i ? "," : "", list->head[i].soundFile->u.loadSnd->name);
        return sounds;
    }

    std::vector<std::string> SoundNames(const Zone& zone, const asset_type_t soundType)
    {
        std::vector<std::string> names;
        for (const auto* asset : zone.m_pools)
        {
            if (asset->m_type == soundType)
                names.emplace_back(asset->m_name);
        }
        std::ranges::sort(names);
        return names;
    }

    TEST_CASE("An IW4 preset playing its default alias everywhere ports to IW3 under a generated prefix the stock can't reach",
              "[porting][iw4][iw3][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsSoundSource");
        source.List("physics_metal_default", {"iw4_metal_1.wav", "iw4_metal_2.wav"});
        source.List("physics_metal_wood", {"iw4_metal_wood.wav"});
        source.Preset("barrel", "physics_metal", false);

        PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsSoundStock");
        stockSource.List("physics_metal_default", {"iw3_metal.wav"});
        stockSource.List("physics_metal_wood", {"iw3_metal_wood.wav"});
        stockSource.Preset("stock_barrel", "physics_metal");

        Destination destination(GameId::IW3, "mod", true);
        {
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto ported = porter.Port<IW4::AssetPhysPreset>("barrel");
            if (!ported)
                FAIL(ported.error());
            CHECK(destination.m_context.LoadDependency<IW3::AssetSound>("porting_iw4_physics_metal_wood") == nullptr);
            porter.Complete();
        }
        source.Reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& preset = PresetIn<IW3::PhysPreset>(*loaded, IW3::ASSET_TYPE_PHYSPRESET, "barrel");
        REQUIRE(std::string(preset.sndAliasPrefix) == "porting_iw4_physics_metal");
        CHECK(preset.mass == 10.0f);
        CHECK(SoundNames(*loaded, IW3::ASSET_TYPE_SOUND) == std::vector<std::string>{"porting_iw4_physics_metal_default"});

        const std::vector<const Zone*> stock{&stockSource.GetZone()};
        for (auto surface = 0uz; surface < std::size(IW3::surfaceTypeNames); surface++)
        {
            CAPTURE(IW3::surfaceTypeNames[surface]);
            CHECK(SelectedSound<IW3::snd_alias_list_t>(*loaded, stock, preset.sndAliasPrefix, true, surface, IW3::surfaceTypeNames)
                  == "iw4_metal_1.wav,iw4_metal_2.wav");
        }

        const auto* list = loaded->m_pools.GetAsset<IW3::AssetSound>("porting_iw4_physics_metal_default");
        REQUIRE(list);
        CHECK(std::string(list->Asset()->aliasName) == "porting_iw4_physics_metal_default");
        for (auto i = 0; i < list->Asset()->count; i++)
            CHECK(std::string(list->Asset()->head[i].aliasName) == "porting_iw4_physics_metal_default");
    }

    TEST_CASE("An IW4 preset keeps its prefix in IW3 when the destination stock neither defines nor plays it", "[porting][iw4][iw3][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsKeptSource");
        source.List("phy_cargocontainer_default", {"container.wav"});
        source.Preset("container", "phy_cargocontainer", false);

        PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsKeptStock");
        stockSource.List("physics_metal_default", {"iw3_metal.wav"});
        stockSource.Preset("stock_barrel", "physics_metal");

        Destination destination(GameId::IW3, "PhysicsKept");
        {
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            REQUIRE(porter.Port<IW4::AssetPhysPreset>("container"));
            porter.Complete();
        }
        source.Reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& preset = PresetIn<IW3::PhysPreset>(*loaded, IW3::ASSET_TYPE_PHYSPRESET, "container");
        CHECK(std::string(preset.sndAliasPrefix) == "phy_cargocontainer");
        CHECK(SoundNames(*loaded, IW3::ASSET_TYPE_SOUND) == std::vector<std::string>{"phy_cargocontainer_default"});
    }

    template<typename SourceList_t, typename DestinationList_t> void CheckSurfaceDependentPreset(const std::string& expectedPrefix)
    {
        using Source = PhysicsGame<SourceList_t>;
        using Target = PhysicsGame<DestinationList_t>;

        PhysicsSource<SourceList_t> source("PhysicsSurfaceSource");
        source.List("physics_wood_default", {"default.wav"});
        source.List("physics_wood_metal", {"metal.wav"});
        source.List("physics_wood_paintedmetal", {"paintedmetal_1.wav", "paintedmetal_2.wav"});
        if constexpr (Source::GAME == GameId::IW4)
            source.List("physics_wood_riotshield", {"riotshield.wav"});
        source.Preset("crate", "physics_wood", true);

        PhysicsSource<DestinationList_t> stockSource("PhysicsSurfaceStock");
        stockSource.List("physics_wood_default", {"stock_default.wav"});

        Destination destination(Target::GAME, "PhysicsSurface");
        {
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto ported = porter.Port<typename Source::PresetAsset>("crate");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }
        source.Reset();

        const auto loaded = WriteAndLoad(destination);
        const auto* presetAsset = loaded->m_pools.GetAsset(Target::PresetAsset::EnumEntry, "crate");
        REQUIRE(presetAsset);
        const auto& preset = *static_cast<const typename Target::PresetAsset::Type*>(presetAsset->m_ptr);
        CHECK(std::string(preset.sndAliasPrefix) == expectedPrefix);
        auto perSurface = true;
        if constexpr (requires { preset.perSurfaceSndAlias; })
        {
            CHECK(preset.perSurfaceSndAlias);
            perSurface = preset.perSurfaceSndAlias;
        }

        const std::vector<const Zone*> stock{&stockSource.GetZone()};
        for (auto surface = 0uz; surface < Target::SURFACES.size(); surface++)
        {
            const std::string name = Target::SURFACES[surface];
            CAPTURE(name);
            const auto expected = name == "metal" ? "metal.wav" : (name == "paintedmetal" ? "paintedmetal_1.wav,paintedmetal_2.wav" : "default.wav");
            CHECK(SelectedSound<DestinationList_t>(*loaded, stock, preset.sndAliasPrefix, perSurface, surface, Target::SURFACES) == expected);
        }
    }

    TEST_CASE("An IW3 preset with surface aliases ports to IW4 with the same alias for every surface", "[porting][iw3][iw4][physpreset][sound]")
    {
        CheckSurfaceDependentPreset<IW3::snd_alias_list_t, IW4::snd_alias_list_t>("porting_iw3_physics_wood");
    }

    TEST_CASE("An IW4 preset with surface aliases ports to IW3 with the same alias for every IW3 surface", "[porting][iw4][iw3][physpreset][sound]")
    {
        CheckSurfaceDependentPreset<IW4::snd_alias_list_t, IW3::snd_alias_list_t>("porting_iw4_physics_wood");
    }

    TEST_CASE("A preset whose default alias the source scope lacks is refused instead of made silent", "[porting][iw3][iw4][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsMissingSource");
        source.List("physics_metal_wood", {"wood.wav"});
        source.Preset("barrel", "physics_metal", false);

        Destination destination(GameId::IW3, "PhysicsMissing");
        porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context);
        const auto ported = porter.Port<IW4::AssetPhysPreset>("barrel");
        REQUIRE(!ported);
        CHECK(ported.error().contains(R"(its sound alias "physics_metal_default" is not in the source scope)"));
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);

        PhysicsSource<IW4::snd_alias_list_t> other("PhysicsOtherZone");
        other.List("physics_metal_default", {"metal.wav"});
        Destination complete(GameId::IW3, "PhysicsComplete");
        porting::AssetPorter completePorter(porting::SourceScope(source.GetZone(), {&other.GetZone()}), complete.m_context);
        CHECK(completePorter.Port<IW4::AssetPhysPreset>("barrel"));
    }

    TEST_CASE("IW4 presets sharing a sound prefix with different surface flags are refused", "[porting][iw4][iw3][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsMixedSource");
        source.List("physics_metal_default", {"metal.wav"});
        source.Preset("barrel", "physics_metal", false);
        source.Preset("crate", "Physics_Metal", true);

        Destination destination(GameId::IW3, "PhysicsMixed");
        porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context);
        const auto ported = porter.Port<IW4::AssetPhysPreset>("barrel");
        REQUIRE(!ported);
        CHECK(ported.error().contains(R"(IW4 preset "crate" shares its sound prefix "physics_metal" with perSurfaceSndAlias on)"));
    }

    TEST_CASE("Presets sharing a sound set share one generated prefix whatever the conversion order", "[porting][iw4][iw3][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsSharedSource");
        source.List("physics_wood_default", {"wood.wav"});
        source.Preset("crate", "physics_wood", false);
        source.Preset("pallet", "PHYSICS_WOOD", false);
        PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsSharedStock");
        stockSource.List("physics_wood_default", {"stock_wood.wav"});

        std::vector<std::vector<std::string>> results;
        for (const auto& order : {
                 std::vector<std::string>{"crate",  "pallet"},
                 std::vector<std::string>{"pallet", "crate" }
        })
        {
            Destination destination(GameId::IW3, "PhysicsShared");
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            for (const auto& name : order)
                REQUIRE(porter.Port<IW4::AssetPhysPreset>(name));
            porter.Complete();

            const auto loaded = WriteAndLoad(destination);
            auto names = SoundNames(*loaded, IW3::ASSET_TYPE_SOUND);
            for (const auto* preset : {"crate", "pallet"})
                names.emplace_back(PresetIn<IW3::PhysPreset>(*loaded, IW3::ASSET_TYPE_PHYSPRESET, preset).sndAliasPrefix);
            results.emplace_back(std::move(names));
        }

        CHECK(results[0] == std::vector<std::string>{"porting_iw4_physics_wood_default", "porting_iw4_physics_wood", "porting_iw4_physics_wood"});
        CHECK(results[0] == results[1]);
    }

    TEST_CASE("A source alias ports under its own name and a generated one in one destination", "[porting][iw4][iw3][physpreset][sound][identity]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsTwiceSource");
        source.List("physics_metal_default", {"metal_1.wav", "metal_2.wav"});
        source.List("physics_wood_default", {"wood_1.wav", "wood_2.wav", "wood_3.wav"});
        source.Preset("barrel", "physics_metal", false);
        source.Preset("crate", "physics_wood", false);
        PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsTwiceStock");
        stockSource.List("physics_metal_wood", {"stock.wav"});
        stockSource.List("physics_wood_metal", {"stock.wav"});

        Destination destination(GameId::IW3, "PhysicsTwice");
        {
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto original = porter.Port<IW4::AssetSound>("physics_metal_default");
            REQUIRE(original);
            const auto again = porter.Port<IW4::AssetSound>("physics_metal_default");
            REQUIRE(again);
            CHECK(*again == *original);
            REQUIRE(porter.Port<IW4::AssetPhysPreset>("barrel"));
            REQUIRE(porter.Port<IW4::AssetPhysPreset>("barrel"));
            CHECK(destination.m_zone->IsValid());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        CHECK(SoundNames(*loaded, IW3::ASSET_TYPE_SOUND) == std::vector<std::string>{"physics_metal_default", "porting_iw4_physics_metal_default"});

        Destination shared(GameId::IW3, "PhysicsTwiceShared");
        porting::AssetPorter porter(porting::SourceScope(source.GetZone()), shared.m_context, porting::DestinationStock({&stockSource.GetZone()}));
        REQUIRE(porter.Port<IW4::AssetPhysPreset>("crate"));
        const auto split = porter.Port<IW4::AssetSound>("physics_wood_default");
        REQUIRE(!split);
        CHECK(split.error().contains(R"(its 3 entries avoid the one played last through selection state kept in the list)"));
        CHECK(!shared.m_zone->IsValid());
    }

    TEST_CASE("Secondary aliases of a generated sound set follow it, cycles included", "[porting][iw3][iw4][physpreset][sound]")
    {
        PhysicsSource<IW3::snd_alias_list_t> source("PhysicsCycleSource");
        source.List("physics_brick_default", {"brick.wav"}, "physics_brick_wood");
        source.List("physics_brick_wood", {"brick_wood.wav"}, "physics_brick_default");
        source.List("physics_brick_metal", {"brick_metal.wav"}, "physics_brick_metal");
        source.List("physics_brick_dirt", {"brick_dirt.wav"}, "debris_layer");
        source.List("debris_layer", {"debris.wav"});
        source.Preset("brick", "physics_brick");
        PhysicsSource<IW4::snd_alias_list_t> stockSource("PhysicsCycleStock");
        stockSource.List("physics_brick_default", {"stock.wav"});

        Destination destination(GameId::IW4, "PhysicsCycle");
        {
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto ported = porter.Port<IW3::AssetPhysPreset>("brick");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }
        source.Reset();

        const auto loaded = WriteAndLoad(destination);
        CHECK(SoundNames(*loaded, IW4::ASSET_TYPE_SOUND)
              == std::vector<std::string>{"debris_layer",
                                          "porting_iw3_physics_brick_default",
                                          "porting_iw3_physics_brick_dirt",
                                          "porting_iw3_physics_brick_metal",
                                          "porting_iw3_physics_brick_wood"});
        const std::map<std::string, std::string> secondaries{
            {"porting_iw3_physics_brick_default", "porting_iw3_physics_brick_wood"   },
            {"porting_iw3_physics_brick_wood",    "porting_iw3_physics_brick_default"},
            {"porting_iw3_physics_brick_metal",   "porting_iw3_physics_brick_metal"  },
            {"porting_iw3_physics_brick_dirt",    "debris_layer"                     },
        };
        for (const auto& [name, secondary] : secondaries)
        {
            CAPTURE(name);
            const auto* list = loaded->m_pools.GetAsset<IW4::AssetSound>(name);
            REQUIRE(list);
            CHECK(std::string(list->Asset()->head[0].secondaryAliasName) == secondary);
        }
    }

    TEST_CASE("A failure reached through a generated alias invalidates the destination with the first diagnostic", "[porting][iw4][iw3][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsFailSource");
        auto* list = source.List("physics_glass_default", {"glass.wav"});
        list->head[0].pitchMin = 3.0f;
        list->head[0].pitchMax = 3.0f;
        source.Preset("bottle", "physics_glass", false);
        source.Preset("tv", "physics_glass", false);

        Destination destination(GameId::IW3, "PhysicsFail", true);
        porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context);
        const auto first = porter.Port<IW4::AssetPhysPreset>("bottle");
        REQUIRE(!first);
        CHECK(first.error().contains(R"(its sound alias "physics_glass_default" can't be ported as "physics_glass_default")"));
        CHECK(first.error().contains("its pitch range 3 to 3"));
        const auto reason = destination.m_zone->InvalidationReason();
        CHECK(reason.starts_with(R"(Could not port IW4 sound "physics_glass_default")"));
        CHECK(first.error().ends_with(reason));

        const auto second = porter.Port<IW4::AssetPhysPreset>("tv");
        REQUIRE(!second);
        CHECK(destination.m_zone->InvalidationReason() == reason);

        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
    }

    TEST_CASE("Generated sound names that are taken or reserved are refused", "[porting][iw4][iw3][physpreset][sound]")
    {
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsTakenSource");
        source.List("physics_metal_default", {"metal.wav"});
        source.List("porting_iw4_physics_metal_wood", {"impostor.wav"});
        source.Preset("barrel", "physics_metal", false);

        SECTION("the destination stock has a generated name")
        {
            PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsTakenStock");
            stockSource.List("physics_metal_default", {"stock.wav"});
            stockSource.List("porting_iw4_physics_metal_rock", {"stock_rock.wav"});
            Destination destination(GameId::IW3, "PhysicsTaken");
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto ported = porter.Port<IW4::AssetPhysPreset>("barrel");
            REQUIRE(!ported);
            CHECK(ported.error().contains(
                R"(its sound aliases can't take the prefix "porting_iw4_physics_metal": the destination stock already has IW3 sound "porting_iw4_physics_metal_rock")"));
        }

        SECTION("the destination stock has presets with the generated prefix")
        {
            PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsPrefixStock");
            stockSource.List("physics_metal_default", {"stock.wav"});
            stockSource.Preset("other", "porting_iw4_physics_metal");
            Destination destination(GameId::IW3, "PhysicsPrefix");
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto ported = porter.Port<IW4::AssetPhysPreset>("barrel");
            REQUIRE(!ported);
            CHECK(ported.error().contains(
                R"(its sound prefix would become "porting_iw4_physics_metal", which shares its sound set with the destination namespace's preset "other" of zone "PhysicsPrefixStock")"));
        }

        SECTION("a later conversion wants a reserved surface name")
        {
            PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsReservedStock");
            stockSource.List("physics_metal_default", {"stock.wav"});
            Destination destination(GameId::IW3, "PhysicsReserved");
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            REQUIRE(porter.Port<IW4::AssetPhysPreset>("barrel"));
            const auto impostor = porter.Port<IW4::AssetSound>("porting_iw4_physics_metal_wood");
            REQUIRE(!impostor);
            CHECK(impostor.error().contains(R"(IW3 sound "porting_iw4_physics_metal_wood" is reserved for the physics sounds "porting_iw4_physics_metal")"));
            CHECK(!destination.m_zone->IsValid());
        }

        SECTION("an earlier conversion took a surface name")
        {
            PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsEarlierStock");
            stockSource.List("physics_metal_default", {"stock.wav"});
            Destination destination(GameId::IW3, "PhysicsEarlier");
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            REQUIRE(porter.Port<IW4::AssetSound>("porting_iw4_physics_metal_wood"));
            const auto ported = porter.Port<IW4::AssetPhysPreset>("barrel");
            REQUIRE(!ported);
            CHECK(ported.error().contains(R"(IW3 sound "porting_iw4_physics_metal_wood" is already the port of IW4 sound "porting_iw4_physics_metal_wood")"));
        }
    }

    TEST_CASE("Generated physics prefixes stay within what both engines share between presets", "[porting][iw3][iw4][physpreset][sound]")
    {
        CHECK(porting::iw3_iw4::GeneratedPhysicsSoundPrefix(GameId::IW4, "Physics_Metal") == "porting_iw4_physics_metal");
        CHECK(porting::iw3_iw4::GeneratedPhysicsSoundPrefix(GameId::IW3, "phy_pipe") == "porting_iw3_phy_pipe");

        const std::string longPrefix(52, 'p');
        PhysicsSource<IW4::snd_alias_list_t> source("PhysicsLongSource");
        source.List(longPrefix + "_default", {"long.wav"});
        source.Preset("long", longPrefix.c_str(), false);
        PhysicsSource<IW3::snd_alias_list_t> stockSource("PhysicsLongStock");
        stockSource.List(longPrefix + "_default", {"stock.wav"});

        Destination destination(GameId::IW3, "PhysicsLong");
        porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
        const auto ported = porter.Port<IW4::AssetPhysPreset>("long");
        REQUIRE(!ported);
        CHECK(ported.error().contains("longer than the 63 characters both engines keep"));
    }

    TEST_CASE("Physics sounds with loaded and streamed entries reach the destination fastfile and iwd", "[porting][iw3][iw4][physpreset][sound][streamed]")
    {
        PhysicsSource<IW3::snd_alias_list_t> source("PhysicsStreamSource");
        auto* list = source.List("physics_tire_default", {"tire_loaded.wav", "tire_streamed.wav"});
        source.m_builder.Stream(list->head[1], "physics", "tire_bounce.wav");
        list->head[1].flags = PhysicsGame<IW3::snd_alias_list_t>::Flags(2u);
        source.Preset("tire", "physics_tire");
        PhysicsSource<IW4::snd_alias_list_t> stockSource("PhysicsStreamStock");
        stockSource.List("physics_tire_default", {"stock_tire.wav"});

        const auto wave = MakeWave(1u, 22050u, 64u, false);
        SearchPaths resources;
        MockSearchPath files;
        files.AddFileData("sound/physics/tire_bounce.wav", std::string(wave.begin(), wave.end()));
        resources.IncludeSearchPath(&files);

        Destination destination(GameId::IW4, "mod", true);
        {
            porting::AssetPorter porter(
                porting::SourceScope(source.GetZone(), {}, &resources), destination.m_context, porting::DestinationStock({&stockSource.GetZone()}));
            const auto ported = porter.Port<IW3::AssetPhysPreset>("tire");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }
        source.Reset();

        const auto loaded = WriteAndLoad(destination);
        const auto& preset = PresetIn<IW4::PhysPreset>(*loaded, IW4::ASSET_TYPE_PHYSPRESET, "tire");
        CHECK(std::string(preset.sndAliasPrefix) == "porting_iw3_physics_tire");
        CHECK(!preset.perSurfaceSndAlias);
        CHECK(preset.mass == 10.0f);
        CHECK(preset.bounce == 0.25f);
        CHECK(preset.friction == 0.5f);

        const auto* converted = loaded->m_pools.GetAsset<IW4::AssetSound>("porting_iw3_physics_tire_default");
        REQUIRE(converted);
        REQUIRE(converted->Asset()->count == 2);
        const auto& loadedEntry = converted->Asset()->head[0];
        REQUIRE(loadedEntry.soundFile->type == IW4::SAT_LOADED);
        CHECK(std::string(loadedEntry.soundFile->u.loadSnd->name) == "tire_loaded.wav");
        CHECK(loaded->m_pools.GetAsset<IW4::AssetLoadedSound>("tire_loaded.wav"));
        CHECK(std::string(loadedEntry.volumeFalloffCurve->filename) == "PhysicsStreamSource_curve");
        const auto& streamedEntry = converted->Asset()->head[1];
        REQUIRE(streamedEntry.soundFile->type == IW4::SAT_STREAMED);
        CHECK(std::string(streamedEntry.soundFile->u.streamSnd.name) == "tire_bounce.wav");

        const auto iwd = LoadWrittenIwd(destination);
        REQUIRE(iwd);
        CHECK(ReadResource(*iwd, "sound/physics/tire_bounce.wav") == wave);
    }

    TEST_CASE("Sound restrictions reached through a preset still refuse it", "[porting][iw3][iw4][physpreset][sound]")
    {
        SECTION("mixer group")
        {
            PhysicsSource<IW4::snd_alias_list_t> source("PhysicsMixerSource");
            auto* list = source.List("physics_plant_default", {"plant.wav"});
            list->head[0].mixerGroup = source.GetZone().Memory().Dup("ambience");
            source.Preset("plant", "physics_plant", false);
            Destination destination(GameId::IW3, "PhysicsMixer");
            porting::AssetPorter porter(porting::SourceScope(source.GetZone()), destination.m_context);
            const auto ported = porter.Port<IW4::AssetPhysPreset>("plant");
            REQUIRE(!ported);
            CHECK(ported.error().contains(R"(its mixer group "ambience" has no IW3 counterpart)"));
        }

        SECTION("streamed resource collision, relocated")
        {
            PhysicsSource<IW3::snd_alias_list_t> source("PhysicsCollisionSource");
            auto* list = source.List("physics_pipe_default", {"pipe.wav"});
            source.m_builder.Stream(list->head[0], "physics", "pipe.wav");
            list->head[0].flags = PhysicsGame<IW3::snd_alias_list_t>::Flags(2u);
            source.Preset("pipe", "physics_pipe");

            const auto wave = MakeWave(1u, 22050u, 64u, false);
            const auto other = MakeWave(1u, 22050u, 32u, false);
            MockSearchPath files;
            files.AddFileData("sound/physics/pipe.wav", std::string(wave.begin(), wave.end()));
            MockSearchPath stockFiles;
            stockFiles.AddFileData("sound/physics/pipe.wav", std::string(other.begin(), other.end()));

            Destination destination(GameId::IW4, "PhysicsCollision", true);
            porting::AssetPorter porter(porting::SourceScope(source.GetZone(), {}, &files), destination.m_context, porting::DestinationStock({}, &stockFiles));
            const auto ported = porter.Port<IW3::AssetPhysPreset>("pipe");
            REQUIRE(ported);
            const auto relocated = porting::iw3_iw4::RelocatedStreamedSound(GameId::IW3, "pipe.wav", wave);
            const auto* converted = destination.m_zone->m_pools.GetAsset<IW4::AssetSound>("physics_pipe_default");
            REQUIRE(converted);
            CHECK(std::string(converted->Asset()->head[0].soundFile->u.streamSnd.name) == relocated.m_name);
        }
    }

    TEST_CASE("Stock IW4 presets that play their default alias everywhere port to IW3 with their models",
              "[porting][iw4][iw3][physpreset][sound][xmodel][stockzones]")
    {
        if (!stock_material_test::HasStock())
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const stock_test::fs::path iw4Zones = stock_test::fs::path(std::getenv("OAT_IW4_PATH")) / "zone" / "english";
        const stock_test::fs::path iw3Zones = stock_test::fs::path(std::getenv("OAT_IW3_PATH")) / "zone" / "english";
        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stock;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        {
            stockZones.emplace_back(stock_test::LoadStockZone(iw3Zones, name));
            stock.emplace_back(stockZones.back().get());
        }

        Destination destination(GameId::IW3, "mod", true);
        std::string modelPreset;
        {
            const auto resources = stock_test::LoadResources(stock_test::fs::path(std::getenv("OAT_IW4_PATH")) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : stock_test::DependencyZones("mp_brecourt"))
            {
                dependencies.emplace_back(stock_test::LoadStockZone(iw4Zones, name));
                dependencyPointers.emplace_back(dependencies.back().get());
            }
            const auto source = stock_test::LoadStockZone(iw4Zones, "mp_brecourt");
            const auto* model = source->m_pools.GetAsset<IW4::AssetXModel>("com_barrel_green_dirt");
            REQUIRE(model);
            REQUIRE(model->Asset()->physPreset);
            modelPreset = model->Asset()->physPreset->name;
            CHECK(!model->Asset()->physPreset->perSurfaceSndAlias);

            porting::AssetPorter porter(
                porting::SourceScope(*source, dependencyPointers, resources.get()), destination.m_context, porting::DestinationStock(stock));
            const auto ported = porter.Port<IW4::AssetXModel>("com_barrel_green_dirt");
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto& preset = PresetIn<IW3::PhysPreset>(*loaded, IW3::ASSET_TYPE_PHYSPRESET, modelPreset);
        const std::string prefix = preset.sndAliasPrefix;
        CHECK(prefix.starts_with("porting_iw4_"));
        const auto* list = loaded->m_pools.GetAsset<IW3::AssetSound>(prefix + "_default");
        REQUIRE(list);
        CHECK(list->Asset()->count > 0);
        for (auto surface = 0uz; surface < std::size(IW3::surfaceTypeNames); surface++)
            CHECK(SelectedSound<IW3::snd_alias_list_t>(*loaded, stock, prefix, true, surface, IW3::surfaceTypeNames)
                  == SelectedSound<IW3::snd_alias_list_t>(*loaded, stock, prefix, true, 0u, IW3::surfaceTypeNames));
    }
} // namespace
