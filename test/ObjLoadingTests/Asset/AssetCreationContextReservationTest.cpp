#include "Asset/AssetCreationContext.h"
#include "Asset/AssetCreatorCollection.h"
#include "Asset/IDefaultAssetCreator.h"
#include "Game/IW4/IW4.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace IW4;

namespace
{
    class RecordingCreator final : public IAssetCreator
    {
    public:
        RecordingCreator(Zone& zone, std::string content)
            : m_zone(zone),
              m_content(std::move(content))
        {
        }

        [[nodiscard]] std::optional<asset_type_t> GetHandlingAssetType() const override
        {
            return ASSET_TYPE_RAWFILE;
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            m_requests.emplace_back(assetName);

            if (m_on_create)
                m_on_create(assetName, context);

            if (m_no_action)
                return AssetCreationResult::NoAction();

            auto& memory = m_zone.Memory();
            const auto name = m_added_name.value_or(assetName);
            auto* rawFile = memory.Alloc<RawFile>();
            rawFile->name = memory.Dup(name.c_str());
            rawFile->len = static_cast<int>(m_content.size());
            rawFile->data.buffer = memory.Dup(m_content.c_str());

            auto* assetInfo = context.AddAsset<AssetRawFile>(name, rawFile);
            if (!assetInfo)
                return AssetCreationResult::Failure();

            return AssetCreationResult::Success(assetInfo);
        }

        Zone& m_zone;
        std::string m_content;
        std::vector<std::string> m_requests;
        std::function<void(const std::string&, AssetCreationContext&)> m_on_create;
        std::optional<std::string> m_added_name;
        bool m_no_action = false;
    };

    class ReservationFixture
    {
    public:
        ReservationFixture()
            : m_zone("ReservationTest", 0, GameId::IW4, GamePlatform::PC),
              m_creators(m_zone),
              m_context(m_zone, &m_creators, &m_ignored),
              m_owner(m_zone, "owner")
        {
            auto collectionCreator = std::make_unique<RecordingCreator>(m_zone, "collection");
            m_collection_creator = collectionCreator.get();
            m_creators.AddAssetCreator(std::move(collectionCreator));
            m_creators.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetRawFile>>(m_zone.Memory()));
        }

        [[nodiscard]] std::string ContentOf(const XAssetInfoGeneric* asset) const
        {
            REQUIRE(asset);
            const auto* rawFile = static_cast<const RawFile*>(asset->m_ptr);
            return rawFile->data.buffer ? rawFile->data.buffer : "";
        }

        Zone m_zone;
        IgnoredAssetLookup m_ignored;
        AssetCreatorCollection m_creators;
        AssetCreationContext m_context;
        RecordingCreator m_owner;
        RecordingCreator* m_collection_creator;
    };

    TEST_CASE("AssetCreationContext: a reserved asset is created by its owner only", "[assets][reservation]")
    {
        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "Maps\\Thing.gsc", fixture.m_owner) == AssetReservationResult::RESERVED);

        auto* first = fixture.m_context.LoadDependency<AssetRawFile>("maps/thing.gsc");
        auto* second = fixture.m_context.LoadDependency<AssetRawFile>("MAPS/THING.GSC");

        CHECK(fixture.ContentOf(first) == "owner");
        CHECK(first == second);
        CHECK(fixture.m_owner.m_requests == std::vector<std::string>{"maps/thing.gsc"});
        CHECK(fixture.m_collection_creator->m_requests.empty());
    }

    TEST_CASE("AssetCreationContext: every kind of request for a reserved asset reaches its owner", "[assets][reservation]")
    {
        const std::string requestedName = GENERATE("thing", ",thing", " Thing ", ", thing");
        const auto kind = GENERATE(0, 1, 2, 3, 4);
        CAPTURE(requestedName, kind);

        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        switch (kind)
        {
        case 0:
            CHECK(fixture.m_context.LoadDependency<AssetRawFile>(requestedName));
            break;
        case 1:
            CHECK(fixture.m_context.LoadReferenceDependency<AssetRawFile>(requestedName));
            break;
        case 2:
            fixture.m_context.LoadIndirectAssetReference<AssetRawFile>(requestedName);
            break;
        case 3:
            fixture.m_context.LoadUnreferencedAsset<AssetRawFile>(requestedName);
            break;
        default:
            CHECK(fixture.m_context.ForceLoadDependency<AssetRawFile>(requestedName));
            break;
        }

        const auto* asset = fixture.m_zone.m_pools.GetAsset(ASSET_TYPE_RAWFILE, "thing");
        CHECK(fixture.ContentOf(asset) == "owner");
        CHECK(!asset->IsReference());
        CHECK(fixture.m_zone.m_pools.GetAsset(ASSET_TYPE_RAWFILE, ",thing") == nullptr);
        CHECK(fixture.m_owner.m_requests.size() == 1u);
        CHECK(fixture.m_collection_creator->m_requests.empty());
    }

    TEST_CASE("AssetCreationContext: an asset of another zone does not turn a reserved asset into an ignored one", "[assets][reservation]")
    {
        Zone otherZone("ReservationOther", 0, GameId::IW4, GamePlatform::PC);
        auto* otherRawFile = otherZone.Memory().Alloc<RawFile>();
        otherRawFile->name = otherZone.Memory().Dup("thing");
        otherZone.m_pools.AddAsset(ASSET_TYPE_RAWFILE, "thing", otherRawFile, {}, {}, {});

        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        fixture.m_context.LoadUnreferencedAsset<AssetRawFile>("thing");
        CHECK(fixture.ContentOf(fixture.m_zone.m_pools.GetAsset(ASSET_TYPE_RAWFILE, "thing")) == "owner");

        fixture.m_context.LoadIndirectAssetReference<AssetRawFile>("thing");
        CHECK(fixture.m_owner.m_requests.size() == 1u);
    }

    TEST_CASE("AssetCreationContext: other creators cannot add a reserved asset", "[assets][reservation]")
    {
        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        const auto result = fixture.m_creators.CreateAsset(ASSET_TYPE_RAWFILE, "Thing", fixture.m_context);
        CHECK(result.HasFailed());

        auto* reference = fixture.m_zone.Memory().Alloc<RawFile>();
        reference->name = fixture.m_zone.Memory().Dup(",thing");
        CHECK(fixture.m_context.AddAsset<AssetRawFile>(",thing", reference) == nullptr);

        CHECK(fixture.m_zone.m_pools.GetAssetOrAssetReference(ASSET_TYPE_RAWFILE, "thing") == nullptr);

        CHECK(fixture.ContentOf(fixture.m_context.LoadDependency<AssetRawFile>("thing")) == "owner");
    }

    TEST_CASE("AssetCreationContext: a reserved asset requested by another creator reaches its owner", "[assets][reservation]")
    {
        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        const XAssetInfoGeneric* dependency = nullptr;
        fixture.m_collection_creator->m_on_create = [&dependency](const std::string& assetName, AssetCreationContext& context)
        {
            if (assetName == "outer")
                dependency = context.LoadDependency<AssetRawFile>("Thing");
        };

        CHECK(fixture.ContentOf(fixture.m_context.LoadDependency<AssetRawFile>("outer")) == "collection");
        CHECK(fixture.ContentOf(dependency) == "owner");
        CHECK(fixture.m_collection_creator->m_requests == std::vector<std::string>{"outer"});
    }

    TEST_CASE("AssetCreationContext: an owner cannot request its reserved asset while creating it", "[assets][reservation]")
    {
        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        std::optional<const XAssetInfoGeneric*> recursiveResult;
        fixture.m_owner.m_on_create = [&recursiveResult](const std::string&, AssetCreationContext& context)
        {
            recursiveResult = context.LoadDependency<AssetRawFile>("thing");
        };

        CHECK(fixture.m_context.LoadDependency<AssetRawFile>("thing"));
        REQUIRE(recursiveResult.has_value());
        CHECK(*recursiveResult == nullptr);
        CHECK(fixture.m_owner.m_requests.size() == 1u);
    }

    TEST_CASE("AssetCreationContext: an owner that does not add the reserved asset fails the request", "[assets][reservation]")
    {
        ReservationFixture fixture;
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        SECTION("no action")
        {
            fixture.m_owner.m_no_action = true;
        }

        SECTION("another name")
        {
            fixture.m_owner.m_added_name = "elsewhere";
        }

        CHECK(fixture.m_context.LoadDependency<AssetRawFile>("thing") == nullptr);
        CHECK(fixture.m_zone.m_pools.GetAssetOrAssetReference(ASSET_TYPE_RAWFILE, "thing") == nullptr);
        CHECK(fixture.m_collection_creator->m_requests.empty());
    }

    TEST_CASE("AssetCreationContext: a reservation is refused for an existing, ignored or reserved asset", "[assets][reservation]")
    {
        ReservationFixture fixture;
        fixture.m_ignored.Ignore<AssetRawFile>("ignored");
        REQUIRE(fixture.m_context.LoadDependency<AssetRawFile>("existing"));
        REQUIRE(fixture.m_context.LoadReferenceDependency<AssetRawFile>("referenced"));
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        RecordingCreator other(fixture.m_zone, "other");
        CHECK(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "Existing", other) == AssetReservationResult::ALREADY_EXISTS);
        CHECK(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "referenced", other) == AssetReservationResult::ALREADY_EXISTS);
        CHECK(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "ignored", other) == AssetReservationResult::IGNORED);
        CHECK(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, ", THING", other) == AssetReservationResult::ALREADY_RESERVED);
        CHECK(fixture.m_context.ReserveAsset(ASSET_TYPE_STRINGTABLE, "thing", other) == AssetReservationResult::RESERVED);
    }

    TEST_CASE("AssetCreationContext: a reserved asset is not created while force loading", "[assets][reservation]")
    {
        ReservationFixture fixture;
        fixture.m_ignored.Ignore<AssetRawFile>("forced");
        REQUIRE(fixture.m_context.ReserveAsset(ASSET_TYPE_RAWFILE, "thing", fixture.m_owner) == AssetReservationResult::RESERVED);

        std::optional<const XAssetInfoGeneric*> dependency;
        fixture.m_collection_creator->m_on_create = [&dependency](const std::string& assetName, AssetCreationContext& context)
        {
            if (assetName == "forced")
                dependency = context.LoadDependency<AssetRawFile>("thing");
        };

        CHECK(fixture.m_context.ForceLoadDependency<AssetRawFile>("forced"));
        REQUIRE(dependency.has_value());
        CHECK(*dependency == nullptr);
        CHECK(fixture.m_owner.m_requests.empty());

        CHECK(fixture.ContentOf(fixture.m_context.LoadDependency<AssetRawFile>("thing")) == "owner");
    }
} // namespace
