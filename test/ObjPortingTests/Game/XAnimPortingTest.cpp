#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "XAnimTestUtils.h"
#include "ZoneWriting.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sstream>
#include <string>

using namespace porting_test;
using namespace xanim_test;

namespace
{
    size_t Keys(const size_t wanted, const size_t numFrames)
    {
        return std::min(wanted, numFrames + 1);
    }

    Animation MakeAnimation(const size_t numFrames, const bool looped, const bool delta)
    {
        Animation animation;
        animation.m_num_frames = numFrames;
        animation.m_looped = looped;
        animation.m_asset_type = delta ? 2 : 1;

        xanim::BoneTrack origin;
        origin.m_name = "tag_origin";
        origin.m_quat.m_type = xanim::QuatType::NO_QUAT;
        SetConstantTrans(origin, {0.0f, 1.5f, -2.25f});
        animation.m_bones.emplace_back(origin);

        auto spine = HalfQuatBone("j_spine", Keys(65, numFrames), numFrames);
        SetSmallTrans(spine, Keys(10, numFrames), numFrames);
        animation.m_bones.emplace_back(spine);

        animation.m_bones.emplace_back(HalfQuatBone("j_neck", Keys(64, numFrames), numFrames));

        auto head = FullQuatBone("j_head", Keys(5, numFrames), numFrames);
        SetFullTrans(head, Keys(3, numFrames), numFrames);
        animation.m_bones.emplace_back(head);

        xanim::BoneTrack hip;
        hip.m_name = "j_hip";
        hip.m_quat.m_type = xanim::QuatType::HALF_QUAT_NO_SIZE;
        hip.m_quat.m_frames2.emplace_back(static_cast<int16_t>(-7), static_cast<int16_t>(31000));
        hip.m_trans.m_type = xanim::TransType::NO_TRANS;
        animation.m_bones.emplace_back(hip);

        xanim::BoneTrack knee;
        knee.m_name = "j_knee";
        knee.m_quat.m_type = xanim::QuatType::FULL_QUAT_NO_SIZE;
        knee.m_quat.m_frames.emplace_back(static_cast<int16_t>(1), static_cast<int16_t>(2), static_cast<int16_t>(3), static_cast<int16_t>(4));
        SetConstantTrans(knee, {9.0f, 8.0f, 7.0f});
        animation.m_bones.emplace_back(knee);

        animation.m_notifies = {
            {"footstep_left", 0.25f},
            {std::nullopt,    0.5f },
            {"end",           1.0f },
        };

        if (delta)
        {
            animation.m_delta_trans = MakeDeltaTrans(false, Keys(12, numFrames), numFrames);
            animation.m_delta_quat = MakeDeltaQuat2(Keys(7, numFrames), numFrames);
        }

        return animation;
    }

    void PrefillScriptStrings(Zone& zone)
    {
        for (const auto* value : {"end", "unused_a", "j_head", "unused_b", "footstep_left", "unused_c", "j_spine", "unused_d", "tag_origin"})
            zone.m_script_strings.AddOrGetScriptString(value);
    }

    template<typename Parts> void CheckTranslatedByValue(const Zone& sourceZone, const Parts& source, const Zone& destinationZone, const auto& destination)
    {
        auto anyIndexDiffers = false;
        for (auto i = 0u; i < source.boneCount[9]; i++)
        {
            CHECK(destinationZone.m_script_strings.Value(destination.names[i]) == sourceZone.m_script_strings.Value(source.names[i]));
            anyIndexDiffers |= destination.names[i] != source.names[i];
        }

        for (auto i = 0u; i < source.notifyCount; i++)
        {
            bool sourceNull = false;
            bool destinationNull = false;
            const auto& sourceValue = sourceZone.m_script_strings.Value(source.notify[i].name, sourceNull);
            const auto& destinationValue = destinationZone.m_script_strings.Value(destination.notify[i].name, destinationNull);
            CHECK(sourceNull == destinationNull);
            CHECK(sourceValue == destinationValue);
            anyIndexDiffers |= destination.notify[i].name != source.notify[i].name;
        }

        CHECK(anyIndexDiffers);
    }

    IW3::XAnimParts* AddIW3Animation(Zone& zone, const std::string& name, const Animation& animation)
    {
        auto* parts = BuildParts<IW3::XAnimParts>(zone, name, animation);
        parts->bLoop = animation.m_looped;
        parts->bDelta = animation.m_delta_trans || animation.m_delta_quat;
        if (parts->bDelta)
        {
            const auto useByteIndices = animation.m_num_frames < 256;
            parts->deltaPart = zone.Memory().Alloc<IW3::XAnimDeltaPart>();
            if (animation.m_delta_trans)
                parts->deltaPart->trans = BuildDeltaTrans<IW3::XAnimPartTrans>(zone, *animation.m_delta_trans, useByteIndices);
            if (animation.m_delta_quat)
                parts->deltaPart->quat = BuildDeltaQuat2<IW3::XAnimDeltaPartQuat>(zone, *animation.m_delta_quat, useByteIndices);
        }

        zone.m_pools.AddAsset(IW3::ASSET_TYPE_XANIMPARTS, name, parts, {}, {}, {});
        return parts;
    }

    IW4::XAnimParts* AddIW4Animation(Zone& zone, const std::string& name, const Animation& animation)
    {
        auto* parts = BuildParts<IW4::XAnimParts>(zone, name, animation);
        const auto delta = animation.m_delta_trans || animation.m_delta_quat;
        parts->flags = static_cast<unsigned char>((animation.m_looped ? IW4::ANIM_LOOP : 0) | (delta ? IW4::ANIM_DELTA : 0));
        if (delta)
        {
            const auto useByteIndices = animation.m_num_frames < 256;
            parts->deltaPart = zone.Memory().Alloc<IW4::XAnimDeltaPart>();
            if (animation.m_delta_trans)
                parts->deltaPart->trans = BuildDeltaTrans<IW4::XAnimPartTrans>(zone, *animation.m_delta_trans, useByteIndices);
            if (animation.m_delta_quat)
                parts->deltaPart->quat2 = BuildDeltaQuat2<IW4::XAnimDeltaPartQuat2>(zone, *animation.m_delta_quat, useByteIndices);
        }

        zone.m_pools.AddAsset(IW4::ASSET_TYPE_XANIMPARTS, name, parts, {}, {}, {});
        return parts;
    }

    template<typename Parts> void CheckSameAnimation(const Zone& zone, const Parts& parts, const Animation& animation)
    {
        CHECK(parts.numframes == animation.m_num_frames);
        CHECK(parts.framerate == animation.m_frame_rate);
        CHECK(parts.frequency == (animation.m_num_frames > 0 ? animation.m_frame_rate / static_cast<float>(animation.m_num_frames) : 0.0f));
        CHECK(parts.assetType == animation.m_asset_type);
        CHECK(!parts.isDefault);
        CheckSameBones(DecodeBones(zone, parts), SortedBones(animation));
        CheckSameNotifies(zone, parts, animation);
    }

    TEST_CASE("IW3 xanim ports to IW4", "[porting][iw3][iw4][xanim]")
    {
        const auto numFrames = GENERATE(as<size_t>{}, 0u, 40u, 255u, 256u, 1000u);
        const auto looped = GENERATE(false, true);
        const auto delta = GENERATE(false, true);
        CAPTURE(numFrames, looped, delta);
        const auto animation = MakeAnimation(numFrames, looped, delta);

        auto source = CreateSourceZone(GameId::IW3, "XAnimIW3ToIW4Source");
        const auto* sourceParts = AddIW3Animation(*source, "walk", animation);

        Destination destination(GameId::IW4, "XAnimIW3ToIW4");
        PrefillScriptStrings(*destination.m_zone);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto ported = porter.Port<IW3::AssetXAnim>("walk");
        REQUIRE(ported);
        const auto& converted = *static_cast<const IW4::XAnimParts*>((*ported)->m_ptr);
        CheckTranslatedByValue(*source, *sourceParts, *destination.m_zone, converted);

        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetXAnim>("walk");
        REQUIRE(loaded);
        const auto& parts = *loaded->Asset();

        CheckSameAnimation(*loadedZone, parts, animation);
        CHECK(parts.flags == ((looped ? IW4::ANIM_LOOP : 0) | (delta ? IW4::ANIM_DELTA : 0)));

        if (delta)
        {
            REQUIRE(parts.deltaPart);
            REQUIRE(parts.deltaPart->trans);
            REQUIRE(parts.deltaPart->quat2);
            CHECK(!parts.deltaPart->quat);
            CheckSameDeltaTrans(*parts.deltaPart->trans, *animation.m_delta_trans, numFrames < 256);
            CheckSameDeltaQuat2(*parts.deltaPart->quat2, *animation.m_delta_quat, numFrames < 256);
        }
        else
            CHECK(!parts.deltaPart);
    }

    TEST_CASE("IW4 xanim ports to IW3", "[porting][iw4][iw3][xanim]")
    {
        const auto numFrames = GENERATE(as<size_t>{}, 0u, 40u, 255u, 256u, 1000u);
        const auto looped = GENERATE(false, true);
        const auto delta = GENERATE(false, true);
        CAPTURE(numFrames, looped, delta);
        const auto animation = MakeAnimation(numFrames, looped, delta);

        auto source = CreateSourceZone(GameId::IW4, "XAnimIW4ToIW3Source");
        const auto* sourceParts = AddIW4Animation(*source, "walk", animation);

        Destination destination(GameId::IW3, "XAnimIW4ToIW3");
        PrefillScriptStrings(*destination.m_zone);
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);

        const auto ported = porter.Port<IW4::AssetXAnim>("walk");
        REQUIRE(ported);
        const auto& converted = *static_cast<const IW3::XAnimParts*>((*ported)->m_ptr);
        CheckTranslatedByValue(*source, *sourceParts, *destination.m_zone, converted);

        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW3::AssetXAnim>("walk");
        REQUIRE(loaded);
        const auto& parts = *loaded->Asset();

        CheckSameAnimation(*loadedZone, parts, animation);
        CHECK(parts.bLoop == looped);
        CHECK(parts.bDelta == delta);

        if (delta)
        {
            REQUIRE(parts.deltaPart);
            REQUIRE(parts.deltaPart->trans);
            REQUIRE(parts.deltaPart->quat);
            CheckSameDeltaTrans(*parts.deltaPart->trans, *animation.m_delta_trans, numFrames < 256);
            CheckSameDeltaQuat2(*parts.deltaPart->quat, *animation.m_delta_quat, numFrames < 256);
        }
        else
            CHECK(!parts.deltaPart);
    }

    TEST_CASE("Constant and small delta tracks port between IW3 and IW4", "[porting][iw3][iw4][xanim]")
    {
        const auto numFrames = GENERATE(as<size_t>{}, 30u, 300u);
        const auto transKeys = GENERATE(as<size_t>{}, 0u, 9u);
        CAPTURE(numFrames, transKeys);

        auto animation = MakeAnimation(numFrames, false, true);
        animation.m_delta_trans = MakeDeltaTrans(true, transKeys, numFrames);
        animation.m_delta_quat = MakeDeltaQuat2(0, numFrames);

        auto source = CreateSourceZone(GameId::IW3, "XAnimDeltaKindsSource");
        AddIW3Animation(*source, "turn", animation);

        Destination destination(GameId::IW4, "XAnimDeltaKinds");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        REQUIRE(porter.Port<IW3::AssetXAnim>("turn"));
        source.reset();

        const auto loadedZone = WriteAndLoad(destination);
        const auto* loaded = loadedZone->m_pools.GetAsset<IW4::AssetXAnim>("turn");
        REQUIRE(loaded);
        const auto& parts = *loaded->Asset();
        REQUIRE(parts.deltaPart);
        CheckSameDeltaTrans(*parts.deltaPart->trans, *animation.m_delta_trans, numFrames < 256);
        CheckSameDeltaQuat2(*parts.deltaPart->quat2, *animation.m_delta_quat, numFrames < 256);
    }

    TEST_CASE("An xanim ported from IW3 to IW4 and back is unchanged", "[porting][iw3][iw4][xanim]")
    {
        const auto numFrames = GENERATE(as<size_t>{}, 255u, 256u);
        CAPTURE(numFrames);
        const auto animation = MakeAnimation(numFrames, true, true);

        auto iw3Source = CreateSourceZone(GameId::IW3, "XAnimRoundTripIW3");
        AddIW3Animation(*iw3Source, "run", animation);

        Destination toIW4(GameId::IW4, "XAnimRoundTripIW4");
        porting::AssetPorter porterToIW4(porting::SourceScope(*iw3Source), toIW4.m_context);
        REQUIRE(porterToIW4.Port<IW3::AssetXAnim>("run"));
        iw3Source.reset();
        const auto iw4Zone = WriteAndLoad(toIW4);

        Destination toIW3(GameId::IW3, "XAnimRoundTripBack");
        PrefillScriptStrings(*toIW3.m_zone);
        porting::AssetPorter porterToIW3(porting::SourceScope(*iw4Zone), toIW3.m_context);
        REQUIRE(porterToIW3.Port<IW4::AssetXAnim>("run"));
        const auto iw3Zone = WriteAndLoad(toIW3);

        const auto* loaded = iw3Zone->m_pools.GetAsset<IW3::AssetXAnim>("run");
        REQUIRE(loaded);
        const auto& parts = *loaded->Asset();
        CheckSameAnimation(*iw3Zone, parts, animation);
        CHECK(parts.bLoop);
        CHECK(parts.bDelta);
        CheckSameDeltaTrans(*parts.deltaPart->trans, *animation.m_delta_trans, numFrames < 256);
        CheckSameDeltaQuat2(*parts.deltaPart->quat, *animation.m_delta_quat, numFrames < 256);
    }

    void CheckRefused(Destination& destination, const std::expected<XAssetInfoGeneric*, std::string>& ported, const std::string& expectedError)
    {
        REQUIRE(!ported);
        CAPTURE(ported.error());
        CHECK(ported.error().find(expectedError) != std::string::npos);
        CHECK(!destination.m_zone->IsValid());
        CHECK(destination.m_zone->InvalidationReason() == ported.error());
        CHECK(destination.m_zone->m_pools.GetTotalAssetCount() == 0u);

        std::ostringstream stream;
        CHECK(!ZoneWriting::WriteZone(stream, *destination.m_zone));
        CHECK(stream.str().empty());
    }

    TEST_CASE("IW4 xanim features IW3 cannot represent are refused", "[porting][iw4][iw3][xanim]")
    {
        auto source = CreateSourceZone(GameId::IW4, "XAnimRefusedIW4Source");
        auto* parts = AddIW4Animation(*source, "anim", MakeAnimation(20, false, false));

        std::string expectedError;
        SECTION("3D delta rotation")
        {
            parts->flags = IW4::ANIM_DELTA_3D;
            parts->deltaPart = source->Memory().Alloc<IW4::XAnimDeltaPart>();
            parts->deltaPart->quat = static_cast<IW4::XAnimDeltaPartQuat*>(
                source->Memory().AllocRaw(offsetof(IW4::XAnimDeltaPartQuat, u) + sizeof(IW4::XAnimDeltaPartQuatData::frame0)));
            expectedError = "ANIM_DELTA_3D";
        }

        SECTION("unknown flag")
        {
            parts->flags = IW4::ANIM_LOOP | 0x8;
            expectedError = "meaning is unknown";
        }

        SECTION("asset type of IW4 only")
        {
            parts->assetType = 7;
            expectedError = "assetType 7";
        }

        SECTION("delta flag without delta part")
        {
            parts->flags = IW4::ANIM_DELTA;
            expectedError = "ANIM_DELTA is set without a delta part";
        }

        Destination destination(GameId::IW3, "XAnimRefusedIW4");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        CheckRefused(destination, porter.Port<IW4::AssetXAnim>("anim"), expectedError);
    }

    TEST_CASE("Inconsistent IW3 xanims are refused", "[porting][iw3][iw4][xanim]")
    {
        auto source = CreateSourceZone(GameId::IW3, "XAnimRefusedIW3Source");
        auto* parts = AddIW3Animation(*source, "anim", MakeAnimation(20, false, false));

        std::string expectedError;
        SECTION("delta flag without delta part")
        {
            parts->bDelta = true;
            expectedError = "bDelta is set without a delta part";
        }

        SECTION("default asset")
        {
            parts->isDefault = true;
            expectedError = "isDefault";
        }

        SECTION("script string outside the zone")
        {
            parts->names[0] = static_cast<scr_string_t>(source->m_script_strings.Count());
            expectedError = "outside the";
        }

        Destination destination(GameId::IW4, "XAnimRefusedIW3");
        porting::AssetPorter porter(porting::SourceScope(*source), destination.m_context);
        CheckRefused(destination, porter.Port<IW3::AssetXAnim>("anim"), expectedError);
    }
} // namespace
