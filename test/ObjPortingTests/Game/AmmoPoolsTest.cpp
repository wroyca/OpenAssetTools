#include "Game/IW3IW4/AmmoPools.h"

#include "PortingTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <string>
#include <vector>

using namespace porting::iw3_iw4;
using namespace porting_test;

namespace
{
    struct Iw4Variant
    {
        std::string m_name;
        IW4::WeaponDef* m_def;
    };

    IW4::WeaponDef* NewIw4Def(Zone& zone, const char* ammo, const char* clip, const char* cap, const int capValue, const bool shared)
    {
        auto& memory = zone.Memory();
        auto* def = memory.Alloc<IW4::WeaponDef>();
        def->szAmmoName = memory.Dup(ammo);
        def->szClipName = memory.Dup(clip);
        def->szSharedAmmoCapName = memory.Dup(cap);
        def->iSharedAmmoCap = capValue;
        def->sharedAmmo = shared;
        return def;
    }

    IW4::WeaponCompleteDef* AddIw4Variant(Zone& zone, const std::string& name, IW4::WeaponDef* def)
    {
        auto& memory = zone.Memory();
        auto* complete = memory.Alloc<IW4::WeaponCompleteDef>();
        complete->szInternalName = memory.Dup(name.c_str());
        complete->weapDef = def;
        zone.m_pools.AddAsset(IW4::ASSET_TYPE_WEAPON, name, complete, {}, {}, {});
        return complete;
    }

    const IW4::WeaponCompleteDef& Variant(const Zone& zone, const std::string& name)
    {
        const auto* asset = zone.m_pools.GetAsset<IW4::AssetWeapon>(name);
        REQUIRE(asset);
        return *asset->Asset();
    }

    AmmoPoolScope Scope()
    {
        return AmmoPoolScope{.m_source_game = "iw4", .m_destination_zone = "mod", .m_namespace_zones = {"mod_base"}};
    }

    Iw4AmmoPools Names(const Zone& zone, const std::string& name)
    {
        const std::vector<const Zone*> zones{&zone};
        auto names = Iw4AmmoPoolNames(Variant(zone, name), zones, Scope());
        if (!names)
            FAIL(names.error());
        return *names;
    }

    struct Fixture
    {
        std::unique_ptr<Zone> m_zone;

        explicit Fixture(const bool reversed)
            : m_zone(CreateSourceZone(GameId::IW4, "source"))
        {
            auto& zone = *m_zone;
            auto* m4 = NewIw4Def(zone, "m4", "m4", "", 0, false);
            auto* other = NewIw4Def(zone, "m4", "m4", "", 0, false);
            auto* sharedA = NewIw4Def(zone, "rifle", "rifle_a", "", 0, true);
            auto* sharedB = NewIw4Def(zone, "rifle", "rifle_b", "", 0, true);
            auto* fragA = NewIw4Def(zone, "frag_a", "frag_a", "WEAPON_FRAGGRENADE", 4, false);
            auto* fragB = NewIw4Def(zone, "frag_b", "frag_b", "weapon_fraggrenade", 4, false);

            std::vector<Iw4Variant> variants{
                {"m4_mp",        m4     },
                {"m4_reflex_mp", m4     },
                {"m4_acog_mp",   m4     },
                {"other_m4_mp",  other  },
                {"rifle_a_mp",   sharedA},
                {"rifle_b_mp",   sharedB},
                {"frag_a_mp",    fragA  },
                {"frag_b_mp",    fragB  },
            };
            if (reversed)
                std::ranges::reverse(variants);
            for (const auto& variant : variants)
                AddIw4Variant(zone, variant.m_name, variant.m_def);
        }
    };
} // namespace

namespace
{
    TEST_CASE("Variants of one IW4 weapon definition share their IW3 ammunition and clip pools", "[porting][iw4][iw3][weapon][ammo]")
    {
        const Fixture fixture(false);
        const auto base = Names(*fixture.m_zone, "m4_mp");
        for (const auto* name : {"m4_reflex_mp", "m4_acog_mp"})
        {
            INFO(name);
            const auto variant = Names(*fixture.m_zone, name);
            CHECK(variant.m_ammo == base.m_ammo);
            CHECK(variant.m_clip == base.m_clip);
        }
        CHECK(base.m_ammo != base.m_clip);
        CHECK(base.m_shared_ammo_cap.empty());
    }

    TEST_CASE("Separate IW4 definitions with the same ammunition name keep separate IW3 pools unless they share ammunition",
              "[porting][iw4][iw3][weapon][ammo]")
    {
        const Fixture fixture(false);
        const auto m4 = Names(*fixture.m_zone, "m4_mp");
        const auto other = Names(*fixture.m_zone, "other_m4_mp");
        CHECK(m4.m_ammo != other.m_ammo);
        CHECK(m4.m_clip != other.m_clip);

        const auto rifleA = Names(*fixture.m_zone, "rifle_a_mp");
        const auto rifleB = Names(*fixture.m_zone, "rifle_b_mp");
        CHECK(rifleA.m_ammo == rifleB.m_ammo);
        CHECK(rifleA.m_clip != rifleB.m_clip);
    }

    TEST_CASE("IW4 shared ammunition caps group by name without case, apart from ammunition and clips", "[porting][iw4][iw3][weapon][ammo]")
    {
        const Fixture fixture(false);
        const auto fragA = Names(*fixture.m_zone, "frag_a_mp");
        const auto fragB = Names(*fixture.m_zone, "frag_b_mp");
        CHECK(!fragA.m_shared_ammo_cap.empty());
        CHECK(fragA.m_shared_ammo_cap == fragB.m_shared_ammo_cap);
        CHECK(fragA.m_ammo != fragB.m_ammo);
        CHECK(fragA.m_clip != fragB.m_clip);
    }

    TEST_CASE("IW3 ammunition pool names don't depend on the order of the IW4 weapons", "[porting][iw4][iw3][weapon][ammo]")
    {
        const Fixture forward(false);
        const Fixture reversed(true);
        for (const auto* name : {"m4_mp", "m4_reflex_mp", "m4_acog_mp", "other_m4_mp", "rifle_a_mp", "rifle_b_mp", "frag_a_mp", "frag_b_mp"})
        {
            INFO(name);
            const auto first = Names(*forward.m_zone, name);
            const auto second = Names(*reversed.m_zone, name);
            CHECK(first.m_ammo == second.m_ammo);
            CHECK(first.m_clip == second.m_clip);
            CHECK(first.m_shared_ammo_cap == second.m_shared_ammo_cap);
        }
    }

    TEST_CASE("IW3 ammunition pool names stay distinct after IW3 folds their case", "[porting][iw4][iw3][weapon][ammo]")
    {
        const Fixture fixture(false);
        std::set<std::string> folded;
        auto count = 0uz;
        for (const auto* name : {"m4_mp", "other_m4_mp", "rifle_a_mp", "rifle_b_mp", "frag_a_mp", "frag_b_mp"})
        {
            const auto names = Names(*fixture.m_zone, name);
            for (const auto* pool : {&names.m_ammo, &names.m_clip, &names.m_shared_ammo_cap})
            {
                if (pool->empty())
                    continue;
                INFO(*pool);
                CHECK(*pool == FoldPoolName(*pool));
                CHECK(pool->size() < 64u);
                folded.emplace(FoldPoolName(*pool));
                count++;
            }
        }
        CHECK(folded.size() == 12u);
        CHECK(count == 14u);
    }

    TEST_CASE("IW3 ammunition pool names depend on the destination", "[porting][iw4][iw3][weapon][ammo]")
    {
        const Fixture fixture(false);
        const std::vector<const Zone*> zones{fixture.m_zone.get()};
        const auto& weapon = Variant(*fixture.m_zone, "m4_mp");
        auto scope = Scope();
        const auto first = Iw4AmmoPoolNames(weapon, zones, scope);
        REQUIRE(first);
        scope.m_destination_zone = "other_mod";
        const auto second = Iw4AmmoPoolNames(weapon, zones, scope);
        REQUIRE(second);
        CHECK(first->m_ammo != second->m_ammo);

        scope = Scope();
        scope.m_namespace_zones = {"mod_base", "mod_extra"};
        const auto third = Iw4AmmoPoolNames(weapon, zones, scope);
        REQUIRE(third);
        scope.m_namespace_zones = {"mod_extra", "mod_base"};
        const auto fourth = Iw4AmmoPoolNames(weapon, zones, scope);
        REQUIRE(fourth);
        CHECK(third->m_ammo != first->m_ammo);
        CHECK(third->m_ammo == fourth->m_ammo);
    }

    TEST_CASE("IW4 ammunition grouped by registration order is refused", "[porting][iw4][iw3][weapon][ammo]")
    {
        auto zone = CreateSourceZone(GameId::IW4, "source");
        AddIw4Variant(*zone, "shared_mp", NewIw4Def(*zone, "m4", "shared", "", 0, true));
        AddIw4Variant(*zone, "own_mp", NewIw4Def(*zone, "m4", "own", "", 0, false));
        AddIw4Variant(*zone, "empty_mp", NewIw4Def(*zone, "", "empty", "", 0, true));
        const std::vector<const Zone*> zones{zone.get()};

        for (const auto* name : {"shared_mp", "own_mp"})
        {
            INFO(name);
            const auto names = Iw4AmmoPoolNames(Variant(*zone, name), zones, Scope());
            REQUIRE(!names);
            CHECK(names.error().find("ammoName \"m4\"") != std::string::npos);
        }

        const auto empty = Iw4AmmoPoolNames(Variant(*zone, "empty_mp"), zones, Scope());
        REQUIRE(!empty);
        CHECK(empty.error().find("its ammoName is empty while it shares ammunition") != std::string::npos);
    }

    TEST_CASE("IW4 shared ammunition caps with different values are refused", "[porting][iw4][iw3][weapon][ammo]")
    {
        auto zone = CreateSourceZone(GameId::IW4, "source");
        AddIw4Variant(*zone, "claymore_mp", NewIw4Def(*zone, "claymore", "claymore", "weapon_claymore", 1, false));
        AddIw4Variant(*zone, "claymore_sp", NewIw4Def(*zone, "claymore_sp", "claymore_sp", "WEAPON_CLAYMORE", 9, false));
        const std::vector<const Zone*> zones{zone.get()};

        const auto names = Iw4AmmoPoolNames(Variant(*zone, "claymore_mp"), zones, Scope());
        REQUIRE(!names);
        CHECK(names.error().find("of 1 is 9 in \"claymore_sp\"") != std::string::npos);
    }
} // namespace
