#include "Porting/AssetPorter.h"

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Pool/GlobalAssetPool.h"
#include "PortingTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <format>
#include <string>

using namespace porting_test;

namespace
{
    const IW4::PhysPreset& PresetOf(const XAssetInfoGeneric* asset)
    {
        REQUIRE(asset);
        return *static_cast<const IW4::PhysPreset*>(asset->m_ptr);
    }

    std::string RawIW4PhysPreset(const float mass)
    {
        return std::format(R"(PHYSIC\mass\{}\bounce\0.1\friction\0.3\isFrictionInfinity\0\bulletForceScale\0.5\explosiveForceScale\0.15\)"
                           R"(sndAliasPrefix\physics_wood\piecesSpreadFraction\0\piecesUpwardVelocity\0\tempDefaultToCylinder\0\perSurfaceSndAlias\0)",
                           mass);
    }

    TEST_CASE("Repeated requests for one source asset produce one destination asset", "[porting][identity]")
    {
        auto source = CreateSourceZone(GameId::IW3, "RepeatedSource");
        auto* sourceAsset = AddIW3PhysPreset(*source, "barrel", 18.0f, "physics_metal");

        Destination destination(GameId::IW4, "Repeated");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto first = porter.Port<IW3::AssetPhysPreset>("barrel");
        const auto second = porter.Port<IW3::AssetPhysPreset>("barrel");
        const auto third = porter.Port(*sourceAsset);
        REQUIRE(first);
        REQUIRE(second);
        REQUIRE(third);
        CHECK(*first == *second);
        CHECK(*first == *third);

        porting::AssetPorter otherPorter(porting::SourceScope(*source), destination.m_context);
        const auto fourth = otherPorter.Port<IW3::AssetPhysPreset>("barrel");
        REQUIRE(fourth);
        CHECK(*first == *fourth);

        CHECK(destination.m_context.LoadDependency<IW4::AssetPhysPreset>("barrel") == *first);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 4u);
        CHECK(destination.m_zone->IsValid());
    }

    TEST_CASE("Source resolution follows the scope order rather than the load order", "[porting][scope]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "ScopePrimary");
        auto loadedFirst = CreateSourceZone(GameId::IW3, "ScopeLoadedFirst");
        AddIW3PhysPreset(*loadedFirst, "duplicate", 2.0f, "physics_wood");
        auto loadedSecond = CreateSourceZone(GameId::IW3, "ScopeLoadedSecond");
        AddIW3PhysPreset(*loadedSecond, "duplicate", 1.0f, "physics_wood");

        const auto* globalAsset = GameGlobalAssetPools::GetGlobalPoolsForGame(GameId::IW3)->GetAsset(IW3::ASSET_TYPE_PHYSPRESET, "duplicate");
        REQUIRE(globalAsset);
        CHECK(globalAsset->m_zone == loadedFirst.get());

        Destination secondFirst(GameId::IW4, "ScopeSecondFirst");
        porting::AssetPorter secondFirstPorter(porting::SourceScope(*primary, {loadedSecond.get(), loadedFirst.get()}), secondFirst.m_context);
        const auto fromSecond = secondFirstPorter.Port<IW3::AssetPhysPreset>("duplicate");
        REQUIRE(fromSecond);
        CHECK(PresetOf(*fromSecond).mass == 1.0f);

        Destination firstFirst(GameId::IW4, "ScopeFirstFirst");
        porting::AssetPorter firstFirstPorter(porting::SourceScope(*primary, {loadedFirst.get(), loadedSecond.get()}), firstFirst.m_context);
        const auto fromFirst = firstFirstPorter.Port<IW3::AssetPhysPreset>("duplicate");
        REQUIRE(fromFirst);
        CHECK(PresetOf(*fromFirst).mass == 2.0f);
    }

    TEST_CASE("The primary zone takes precedence over dependency zones", "[porting][scope]")
    {
        auto dependency = CreateSourceZone(GameId::IW3, "PrecedenceDependency");
        AddIW3PhysPreset(*dependency, "duplicate", 2.0f, "physics_wood");
        auto primary = CreateSourceZone(GameId::IW3, "PrecedencePrimary");
        AddIW3PhysPreset(*primary, "duplicate", 1.0f, "physics_wood");

        Destination destination(GameId::IW4, "Precedence");
        porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context);

        const auto ported = porter.Port<IW3::AssetPhysPreset>("duplicate");
        REQUIRE(ported);
        CHECK(PresetOf(*ported).mass == 1.0f);
    }

    TEST_CASE("A reference in the primary zone resolves to the full asset of a dependency zone", "[porting][scope]")
    {
        auto dependency = CreateSourceZone(GameId::IW3, "ReferenceDependency");
        AddIW3PhysPreset(*dependency, "shared", 3.0f, "physics_wood");
        auto primary = CreateSourceZone(GameId::IW3, "ReferencePrimary");
        auto* reference = AddIW3PhysPresetReference(*primary, "shared");

        Destination destination(GameId::IW4, "Reference");
        porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context);

        const auto byName = porter.Port<IW3::AssetPhysPreset>("shared");
        const auto byReference = porter.Port(*reference);
        REQUIRE(byName);
        REQUIRE(byReference);
        CHECK(*byName == *byReference);
        CHECK(PresetOf(*byName).mass == 3.0f);
    }

    TEST_CASE("A reference without a full asset in scope fails to port", "[porting][scope]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "UnresolvedPrimary");
        auto* reference = AddIW3PhysPresetReference(*primary, "elsewhere");

        Destination destination(GameId::IW4, "Unresolved");
        porting::AssetPorter porter(porting::SourceScope(*primary), destination.m_context);

        const auto ported = porter.Port(*reference);
        REQUIRE(!ported);
        CHECK(ported.error().find("no zone of the source scope") != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
    }

    TEST_CASE("An asset of a zone outside the scope fails to port", "[porting][scope]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "OutsidePrimary");
        auto outside = CreateSourceZone(GameId::IW3, "OutsideOther");
        auto* outsideAsset = AddIW3PhysPreset(*outside, "barrel", 18.0f, "physics_metal");

        Destination destination(GameId::IW4, "Outside");
        porting::AssetPorter porter(porting::SourceScope(*primary), destination.m_context);

        const auto ported = porter.Port(*outsideAsset);
        REQUIRE(!ported);
        CHECK(ported.error().find("not part of the source scope") != std::string::npos);
    }

    TEST_CASE("Two source assets cannot share one destination identity", "[porting][identity]")
    {
        auto dependency = CreateSourceZone(GameId::IW3, "CollisionDependency");
        auto* dependencyAsset = AddIW3PhysPreset(*dependency, "duplicate", 2.0f, "physics_wood");
        auto primary = CreateSourceZone(GameId::IW3, "CollisionPrimary");
        AddIW3PhysPreset(*primary, "duplicate", 1.0f, "physics_wood");

        Destination destination(GameId::IW4, "Collision");
        porting::AssetPorter porter(porting::SourceScope(*primary, {dependency.get()}), destination.m_context);

        const auto first = porter.Port<IW3::AssetPhysPreset>("duplicate");
        REQUIRE(first);

        const auto second = porter.Port(*dependencyAsset);
        REQUIRE(!second);
        CHECK(second.error().find("is already the port of") != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
    }

    TEST_CASE("A destination asset that already exists is not replaced", "[porting][identity]")
    {
        auto source = CreateSourceZone(GameId::IW3, "ExistingSource");
        AddIW3PhysPreset(*source, "taken", 5.0f, "physics_wood");

        Destination destination(GameId::IW4, "Existing");
        destination.m_search_path.AddFileData("physic/taken", RawIW4PhysPreset(99.0f));
        const auto* existing = destination.m_context.LoadDependency<IW4::AssetPhysPreset>("taken");
        REQUIRE(existing);

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto ported = porter.Port<IW3::AssetPhysPreset>("taken");
        REQUIRE(!ported);
        CHECK(ported.error().find("already contains") != std::string::npos);
        CHECK(PresetOf(existing).mass == 99.0f);
    }

    TEST_CASE("An ignored destination asset cannot be ported", "[porting][identity]")
    {
        auto source = CreateSourceZone(GameId::IW3, "IgnoredSource");
        AddIW3PhysPreset(*source, "ignored", 5.0f, "physics_wood");

        Destination destination(GameId::IW4, "Ignored");
        destination.m_ignored.Ignore<IW4::AssetPhysPreset>("ignored");

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto ported = porter.Port<IW3::AssetPhysPreset>("ignored");
        REQUIRE(!ported);
        CHECK(ported.error().find("is ignored") != std::string::npos);
    }

    TEST_CASE("A ported destination asset is not taken from other creators", "[porting][identity]")
    {
        auto source = CreateSourceZone(GameId::IW3, "ContestedSource");
        AddIW3PhysPreset(*source, "contested", 5.0f, "physics_wood");

        Destination destination(GameId::IW4, "Contested");
        destination.m_search_path.AddFileData("physic/contested", RawIW4PhysPreset(99.0f));
        destination.m_search_path.AddFileData("physic/plain", RawIW4PhysPreset(7.0f));

        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        const auto ported = porter.Port<IW3::AssetPhysPreset>("contested");
        REQUIRE(ported);
        CHECK(PresetOf(*ported).mass == 5.0f);
        CHECK(destination.m_context.LoadDependency<IW4::AssetPhysPreset>("contested") == *ported);
        CHECK(destination.m_context.LoadDependency<IW4::AssetPhysPreset>(",contested") == *ported);

        const auto* plain = destination.m_context.LoadDependency<IW4::AssetPhysPreset>("plain");
        REQUIRE(plain);
        CHECK(PresetOf(plain).mass == 7.0f);

        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 5u);
        CHECK(destination.m_zone->IsValid());
    }

    TEST_CASE("An asset type without a conversion fails to port", "[porting]")
    {
        auto source = CreateSourceZone(GameId::IW3, "UnconvertedSource");
        auto& memory = source->Memory();
        auto* rawFile = memory.Alloc<IW3::RawFile>();
        rawFile->name = memory.Dup("script.gsc");
        rawFile->buffer = memory.Dup("");
        source->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, "script.gsc", rawFile, {}, {}, {});

        Destination destination(GameId::IW4, "Unconverted");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto ported = porter.Port<IW3::AssetRawFile>("script.gsc");
        REQUIRE(!ported);
        CHECK(ported.error().find("no conversion") != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
    }
} // namespace

namespace
{
    TEST_CASE("Conversions outlive the porter that requested them", "[porting][lifetime]")
    {
        auto source = CreateSourceZone(GameId::IW3, "LifetimeSource");
        AddIW3PhysPreset(*source, "barrel", 18.0f, "physics_metal");

        Destination destination(GameId::IW4, "Lifetime");
        const XAssetInfoGeneric* first;
        {
            porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
            const auto ported = porter.Port<IW3::AssetPhysPreset>("barrel");
            REQUIRE(ported);
            first = *ported;
        }

        CHECK(destination.m_context.LoadDependency<IW4::AssetPhysPreset>("barrel") == first);
        CHECK(destination.m_context.LoadReferenceDependency<IW4::AssetPhysPreset>(",Barrel") == first);
        CHECK(destination.m_context.ForceLoadDependency<IW4::AssetPhysPreset>("barrel") == first);

        porting::AssetPorter secondPorter(porting::SourceScope(*source), destination.m_context);
        const auto second = secondPorter.Port<IW3::AssetPhysPreset>("barrel");
        REQUIRE(second);
        CHECK(*second == first);

        source.reset();
        CHECK(destination.m_context.LoadDependency<IW4::AssetPhysPreset>("barrel") == first);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 4u);
        CHECK(destination.m_zone->IsValid());
    }

    TEST_CASE("A destination context ports from a single source scope", "[porting][lifetime]")
    {
        auto primary = CreateSourceZone(GameId::IW3, "SingleScopePrimary");
        AddIW3PhysPreset(*primary, "barrel", 18.0f, "physics_metal");
        auto other = CreateSourceZone(GameId::IW3, "SingleScopeOther");
        AddIW3PhysPreset(*other, "crate", 20.0f, "physics_wood");

        Destination destination(GameId::IW4, "SingleScope");
        porting::AssetPorter porter(porting::SourceScope(*primary), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetPhysPreset>("barrel"));

        porting::AssetPorter otherPorter(porting::SourceScope(*other), destination.m_context);
        const auto ported = otherPorter.Port<IW3::AssetPhysPreset>("crate");
        REQUIRE(!ported);
        CHECK(ported.error().find("another source scope") != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->m_pools.GetAsset<IW4::AssetPhysPreset>("crate") == nullptr);
    }

    TEST_CASE("An invalid destination keeps its first failure and is left unchanged", "[porting][invalidation]")
    {
        auto source = CreateSourceZone(GameId::IW4, "InvalidSource");
        AddIW4PhysPreset(*source, "refused", 5.0f, "physics_metal", false);
        AddIW4PhysPreset(*source, "fine", 5.0f, "physics_metal", true);
        AddIW4PhysPreset(*source, "also_refused", 5.0f, "physics_wood", false);

        Destination destination(GameId::IW3, "Invalid");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto first = porter.Port<IW4::AssetPhysPreset>("refused");
        REQUIRE(!first);
        const auto reason = destination.m_zone->InvalidationReason();
        CHECK(reason == first.error());

        const auto fine = porter.Port<IW4::AssetPhysPreset>("fine");
        REQUIRE(!fine);
        CHECK(fine.error().find(reason) != std::string::npos);

        const auto alsoRefused = porter.Port<IW4::AssetPhysPreset>("also_refused");
        REQUIRE(!alsoRefused);
        CHECK(alsoRefused.error().find(reason) != std::string::npos);

        const auto missing = porter.Port<IW4::AssetPhysPreset>("missing");
        REQUIRE(!missing);

        CHECK(destination.m_zone->InvalidationReason() == reason);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
        CHECK(destination.m_context.LoadDependency<IW3::AssetPhysPreset>("fine") == nullptr);
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);
    }
} // namespace
