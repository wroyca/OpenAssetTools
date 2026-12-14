#pragma once

#include "XAnim/FlatXAnimDataWriter.h"
#include "XAnim/FlatXAnimReader.h"
#include "XAnim/XAnimCommon.h"
#include "Zone/Zone.h"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace xanim_test
{
    struct Notify
    {
        std::optional<std::string> m_name;
        float m_time;
    };

    struct DeltaTrans
    {
        bool m_small;
        std::vector<uint16_t> m_indices;
        std::array<float, 3> m_mins;
        std::array<float, 3> m_size;
        std::vector<std::array<uint16_t, 3>> m_frames;
        std::array<float, 3> m_constant;
    };

    struct DeltaQuat2
    {
        std::vector<uint16_t> m_indices;
        std::vector<std::array<int16_t, 2>> m_frames;
    };

    struct Animation
    {
        size_t m_num_frames = 0;
        bool m_looped = false;
        unsigned char m_asset_type = 1;
        float m_frame_rate = 30.0f;
        std::vector<xanim::BoneTrack> m_bones;
        std::vector<Notify> m_notifies;
        std::optional<DeltaTrans> m_delta_trans;
        std::optional<DeltaQuat2> m_delta_quat;
    };

    inline std::vector<uint16_t> KeyIndices(const size_t keyCount, const size_t numFrames)
    {
        std::vector<uint16_t> indices(keyCount);
        for (size_t i = 0; i < keyCount; i++)
            indices[i] = static_cast<uint16_t>(keyCount == 1 ? 0 : (i * numFrames) / (keyCount - 1));
        return indices;
    }

    inline xanim::BoneTrack HalfQuatBone(std::string name, const size_t keyCount, const size_t numFrames)
    {
        xanim::BoneTrack bone;
        bone.m_name = std::move(name);
        bone.m_quat.m_type = xanim::QuatType::HALF_QUAT;
        bone.m_quat.m_indices = KeyIndices(keyCount, numFrames);
        for (size_t i = 0; i < keyCount; i++)
            bone.m_quat.m_frames2.emplace_back(static_cast<int16_t>(100 + i), static_cast<int16_t>(-200 - static_cast<int>(i)));
        bone.m_trans.m_type = xanim::TransType::NO_TRANS;
        return bone;
    }

    inline xanim::BoneTrack FullQuatBone(std::string name, const size_t keyCount, const size_t numFrames)
    {
        xanim::BoneTrack bone;
        bone.m_name = std::move(name);
        bone.m_quat.m_type = xanim::QuatType::FULL_QUAT;
        bone.m_quat.m_indices = KeyIndices(keyCount, numFrames);
        for (size_t i = 0; i < keyCount; i++)
            bone.m_quat.m_frames.emplace_back(static_cast<int16_t>(i), static_cast<int16_t>(2 * i), static_cast<int16_t>(-3), static_cast<int16_t>(30000));
        bone.m_trans.m_type = xanim::TransType::NO_TRANS;
        return bone;
    }

    inline void SetSmallTrans(xanim::BoneTrack& bone, const size_t keyCount, const size_t numFrames)
    {
        bone.m_trans.m_type = xanim::TransType::SMALL_TRANS;
        bone.m_trans.m_indices = KeyIndices(keyCount, numFrames);
        bone.m_trans.m_mins = {-1.0f, 2.5f, 0.125f};
        bone.m_trans.m_size = {0.5f, 0.25f, 4.0f};
        for (size_t i = 0; i < keyCount; i++)
            bone.m_trans.m_frames_u8.emplace_back(static_cast<uint8_t>(i), static_cast<uint8_t>(255 - i), static_cast<uint8_t>(7));
    }

    inline void SetFullTrans(xanim::BoneTrack& bone, const size_t keyCount, const size_t numFrames)
    {
        bone.m_trans.m_type = xanim::TransType::FULL_TRANS;
        bone.m_trans.m_indices = KeyIndices(keyCount, numFrames);
        bone.m_trans.m_mins = {10.0f, -20.0f, 30.0f};
        bone.m_trans.m_size = {0.001f, 0.002f, 0.003f};
        for (size_t i = 0; i < keyCount; i++)
            bone.m_trans.m_frames_u16.emplace_back(static_cast<uint16_t>(i * 100), static_cast<uint16_t>(65535 - i), static_cast<uint16_t>(42));
    }

    inline void SetConstantTrans(xanim::BoneTrack& bone, const std::array<float, 3> value)
    {
        bone.m_trans.m_type = xanim::TransType::TRANS_NO_SIZE;
        bone.m_trans.m_constant = value;
    }

    template<typename T> T* CopyToZone(Zone& zone, const std::vector<T>& values)
    {
        if (values.empty())
            return nullptr;

        auto* result = zone.Memory().Alloc<T>(values.size());
        std::memcpy(result, values.data(), values.size() * sizeof(T));
        return result;
    }

    template<typename Trans> Trans* BuildDeltaTrans(Zone& zone, const DeltaTrans& delta, const bool useByteIndices)
    {
        auto& memory = zone.Memory();
        using Data = decltype(Trans::u);
        using Frames = decltype(Data::frames);

        if (delta.m_indices.empty())
        {
            auto* trans = static_cast<Trans*>(memory.AllocRaw(offsetof(Trans, u) + sizeof(Data::frame0)));
            std::memcpy(&trans->u.frame0, delta.m_constant.data(), sizeof(trans->u.frame0));
            return trans;
        }

        const auto count = delta.m_indices.size();
        auto* trans = static_cast<Trans*>(memory.AllocRaw(offsetof(Trans, u) + offsetof(Frames, indices) + count * (useByteIndices ? 1u : 2u)));
        trans->size = static_cast<uint16_t>(count - 1);
        trans->smallTrans = delta.m_small;
        std::memcpy(&trans->u.frames.mins, delta.m_mins.data(), sizeof(trans->u.frames.mins));
        std::memcpy(&trans->u.frames.size, delta.m_size.data(), sizeof(trans->u.frames.size));
        for (size_t i = 0; i < count; i++)
        {
            if (useByteIndices)
                trans->u.frames.indices._1[i] = static_cast<uint8_t>(delta.m_indices[i]);
            else
                trans->u.frames.indices._2[i] = delta.m_indices[i];
        }

        if (delta.m_small)
        {
            trans->u.frames.frames._1 = memory.Alloc<std::remove_pointer_t<decltype(trans->u.frames.frames._1)>>(count);
            for (size_t i = 0; i < count; i++)
            {
                for (size_t c = 0; c < 3; c++)
                    trans->u.frames.frames._1[i][c] = static_cast<uint8_t>(delta.m_frames[i][c]);
            }
        }
        else
        {
            trans->u.frames.frames._2 = memory.Alloc<std::remove_pointer_t<decltype(trans->u.frames.frames._2)>>(count);
            for (size_t i = 0; i < count; i++)
            {
                for (size_t c = 0; c < 3; c++)
                    trans->u.frames.frames._2[i][c] = delta.m_frames[i][c];
            }
        }

        return trans;
    }

    template<typename Quat2> Quat2* BuildDeltaQuat2(Zone& zone, const DeltaQuat2& delta, const bool useByteIndices)
    {
        auto& memory = zone.Memory();
        using Data = decltype(Quat2::u);
        using Frames = decltype(Data::frames);

        if (delta.m_indices.empty())
        {
            auto* quat = static_cast<Quat2*>(memory.AllocRaw(offsetof(Quat2, u) + sizeof(Data::frame0)));
            quat->u.frame0.value[0] = delta.m_frames[0][0];
            quat->u.frame0.value[1] = delta.m_frames[0][1];
            return quat;
        }

        const auto count = delta.m_indices.size();
        auto* quat = static_cast<Quat2*>(memory.AllocRaw(offsetof(Quat2, u) + offsetof(Frames, indices) + count * (useByteIndices ? 1u : 2u)));
        quat->size = static_cast<uint16_t>(count - 1);
        for (size_t i = 0; i < count; i++)
        {
            if (useByteIndices)
                quat->u.frames.indices._1[i] = static_cast<uint8_t>(delta.m_indices[i]);
            else
                quat->u.frames.indices._2[i] = delta.m_indices[i];
        }

        quat->u.frames.frames = memory.Alloc<std::remove_pointer_t<decltype(quat->u.frames.frames)>>(count);
        for (size_t i = 0; i < count; i++)
        {
            quat->u.frames.frames[i].value[0] = delta.m_frames[i][0];
            quat->u.frames.frames[i].value[1] = delta.m_frames[i][1];
        }

        return quat;
    }

    template<typename Parts> Parts* BuildParts(Zone& zone, const std::string& name, const Animation& animation)
    {
        auto& memory = zone.Memory();

        xanim::CommonXAnimParts common;
        common.m_num_frames = animation.m_num_frames;
        for (const auto& bone : animation.m_bones)
            common.m_bone_tracks.emplace_back(bone);
        common.SortBoneTracksForQuats();
        const auto flat = xanim::CreateFlatDataFromCommonXAnim(common);

        auto* parts = memory.Alloc<Parts>();
        parts->name = memory.Dup(name.c_str());
        parts->numframes = static_cast<uint16_t>(animation.m_num_frames);
        parts->assetType = animation.m_asset_type;
        parts->framerate = animation.m_frame_rate;
        parts->frequency = animation.m_num_frames > 0 ? animation.m_frame_rate / static_cast<float>(animation.m_num_frames) : 0.0f;

        for (const auto& bone : common.m_bone_tracks)
        {
            parts->boneCount[static_cast<size_t>(bone.m_quat.m_type)]++;
            parts->boneCount[static_cast<size_t>(bone.m_trans.m_type)]++;
        }
        parts->boneCount[9] = static_cast<unsigned char>(common.m_bone_tracks.size());

        parts->names = memory.Alloc<std::remove_pointer_t<decltype(parts->names)>>(common.m_bone_tracks.size());
        for (size_t i = 0; i < common.m_bone_tracks.size(); i++)
            parts->names[i] = zone.m_script_strings.AddOrGetScriptString(common.m_bone_tracks[i].m_name);

        parts->notifyCount = static_cast<unsigned char>(animation.m_notifies.size());
        parts->notify = memory.Alloc<std::remove_pointer_t<decltype(parts->notify)>>(animation.m_notifies.size());
        for (size_t i = 0; i < animation.m_notifies.size(); i++)
        {
            const auto& notify = animation.m_notifies[i];
            parts->notify[i].name =
                notify.m_name ? zone.m_script_strings.AddOrGetScriptString(*notify.m_name) : zone.m_script_strings.AddOrGetScriptString(nullptr);
            parts->notify[i].time = notify.m_time;
        }

        parts->dataByteCount = static_cast<uint16_t>(flat.m_data_byte.size());
        parts->dataByte = CopyToZone(zone, flat.m_data_byte);
        parts->dataShortCount = static_cast<uint16_t>(flat.m_data_short.size());
        parts->dataShort = CopyToZone(zone, flat.m_data_short);
        parts->dataIntCount = static_cast<uint16_t>(flat.m_data_int.size());
        parts->dataInt = CopyToZone(zone, flat.m_data_int);
        parts->randomDataByteCount = static_cast<uint16_t>(flat.m_random_data_byte.size());
        parts->randomDataByte = CopyToZone(zone, flat.m_random_data_byte);
        parts->randomDataShortCount = static_cast<unsigned int>(flat.m_random_data_short.size());
        parts->randomDataShort = CopyToZone(zone, flat.m_random_data_short);
        parts->indexCount = static_cast<unsigned int>(flat.m_indices.size());
        parts->indices._2 = CopyToZone(zone, flat.m_indices);

        return parts;
    }

    template<typename Parts> std::vector<xanim::BoneTrack> DecodeBones(const Zone& zone, const Parts& parts)
    {
        std::vector<std::string> names;
        for (auto i = 0u; i < parts.boneCount[9]; i++)
            names.emplace_back(zone.m_script_strings.Value(parts.names[i]));

        const xanim::XAnimBoneCounts counts(parts.boneCount[0],
                                            parts.boneCount[1],
                                            parts.boneCount[2],
                                            parts.boneCount[3],
                                            parts.boneCount[4],
                                            parts.boneCount[5],
                                            parts.boneCount[6],
                                            parts.boneCount[7],
                                            parts.boneCount[8]);

        xanim::FlatXAnimReadCursor cursor(parts.dataByte,
                                          parts.dataByteCount,
                                          parts.dataShort,
                                          parts.dataShortCount,
                                          parts.dataInt,
                                          parts.dataIntCount,
                                          parts.randomDataByte,
                                          parts.randomDataByteCount,
                                          parts.randomDataShort,
                                          parts.randomDataShortCount,
                                          parts.indices._2,
                                          parts.numframes < 256 ? 0u : parts.indexCount);

        auto tracks = xanim::CreateBoneTracksFromFlatData(std::move(names), counts, cursor, parts.numframes < 256);
        REQUIRE(tracks);
        return std::move(*tracks);
    }

    inline void CheckSameBones(const std::vector<xanim::BoneTrack>& actual, const std::vector<xanim::BoneTrack>& expected)
    {
        REQUIRE(actual.size() == expected.size());
        for (size_t i = 0; i < expected.size(); i++)
        {
            const auto& a = actual[i];
            const auto& e = expected[i];
            CAPTURE(e.m_name);
            CHECK(a.m_name == e.m_name);

            CHECK(a.m_quat.m_type == e.m_quat.m_type);
            CHECK(a.m_quat.m_indices == e.m_quat.m_indices);
            REQUIRE(a.m_quat.m_frames.size() == e.m_quat.m_frames.size());
            for (size_t f = 0; f < e.m_quat.m_frames.size(); f++)
                CHECK(std::memcmp(a.m_quat.m_frames[f].value, e.m_quat.m_frames[f].value, sizeof(e.m_quat.m_frames[f].value)) == 0);
            REQUIRE(a.m_quat.m_frames2.size() == e.m_quat.m_frames2.size());
            for (size_t f = 0; f < e.m_quat.m_frames2.size(); f++)
                CHECK(std::memcmp(a.m_quat.m_frames2[f].value, e.m_quat.m_frames2[f].value, sizeof(e.m_quat.m_frames2[f].value)) == 0);

            CHECK(a.m_trans.m_type == e.m_trans.m_type);
            CHECK(a.m_trans.m_indices == e.m_trans.m_indices);
            if (e.m_trans.m_type == xanim::TransType::SMALL_TRANS || e.m_trans.m_type == xanim::TransType::FULL_TRANS)
            {
                CHECK(a.m_trans.m_mins == e.m_trans.m_mins);
                CHECK(a.m_trans.m_size == e.m_trans.m_size);
            }
            if (e.m_trans.m_type == xanim::TransType::TRANS_NO_SIZE)
                CHECK(a.m_trans.m_constant == e.m_trans.m_constant);
            REQUIRE(a.m_trans.m_frames_u8.size() == e.m_trans.m_frames_u8.size());
            for (size_t f = 0; f < e.m_trans.m_frames_u8.size(); f++)
                CHECK(std::memcmp(a.m_trans.m_frames_u8[f].value, e.m_trans.m_frames_u8[f].value, 3) == 0);
            REQUIRE(a.m_trans.m_frames_u16.size() == e.m_trans.m_frames_u16.size());
            for (size_t f = 0; f < e.m_trans.m_frames_u16.size(); f++)
                CHECK(std::memcmp(a.m_trans.m_frames_u16[f].value, e.m_trans.m_frames_u16[f].value, 6) == 0);
        }
    }

    inline std::vector<xanim::BoneTrack> SortedBones(const Animation& animation)
    {
        xanim::CommonXAnimParts common;
        common.m_bone_tracks = animation.m_bones;
        common.SortBoneTracksForQuats();
        return common.m_bone_tracks;
    }

    template<typename Parts> void CheckSameNotifies(const Zone& zone, const Parts& parts, const Animation& animation)
    {
        REQUIRE(parts.notifyCount == animation.m_notifies.size());
        for (size_t i = 0; i < animation.m_notifies.size(); i++)
        {
            bool isNull = false;
            const auto& value = zone.m_script_strings.Value(parts.notify[i].name, isNull);
            if (animation.m_notifies[i].m_name)
            {
                CHECK(!isNull);
                CHECK(value == *animation.m_notifies[i].m_name);
            }
            else
                CHECK(isNull);
            CHECK(parts.notify[i].time == animation.m_notifies[i].m_time);
        }
    }

    template<typename Trans> void CheckSameDeltaTrans(const Trans& trans, const DeltaTrans& expected, const bool useByteIndices)
    {
        if (expected.m_indices.empty())
        {
            CHECK(trans.size == 0);
            CHECK(std::memcmp(&trans.u.frame0, expected.m_constant.data(), sizeof(trans.u.frame0)) == 0);
            return;
        }

        REQUIRE(trans.size == expected.m_indices.size() - 1);
        CHECK(static_cast<bool>(trans.smallTrans) == expected.m_small);
        CHECK(std::memcmp(&trans.u.frames.mins, expected.m_mins.data(), sizeof(trans.u.frames.mins)) == 0);
        CHECK(std::memcmp(&trans.u.frames.size, expected.m_size.data(), sizeof(trans.u.frames.size)) == 0);
        for (size_t i = 0; i < expected.m_indices.size(); i++)
        {
            CHECK((useByteIndices ? trans.u.frames.indices._1[i] : trans.u.frames.indices._2[i]) == expected.m_indices[i]);
            for (size_t c = 0; c < 3; c++)
                CHECK((expected.m_small ? trans.u.frames.frames._1[i][c] : trans.u.frames.frames._2[i][c]) == expected.m_frames[i][c]);
        }
    }

    template<typename Quat2> void CheckSameDeltaQuat2(const Quat2& quat, const DeltaQuat2& expected, const bool useByteIndices)
    {
        if (expected.m_indices.empty())
        {
            CHECK(quat.size == 0);
            CHECK(quat.u.frame0.value[0] == expected.m_frames[0][0]);
            CHECK(quat.u.frame0.value[1] == expected.m_frames[0][1]);
            return;
        }

        REQUIRE(quat.size == expected.m_indices.size() - 1);
        for (size_t i = 0; i < expected.m_indices.size(); i++)
        {
            CHECK((useByteIndices ? quat.u.frames.indices._1[i] : quat.u.frames.indices._2[i]) == expected.m_indices[i]);
            CHECK(quat.u.frames.frames[i].value[0] == expected.m_frames[i][0]);
            CHECK(quat.u.frames.frames[i].value[1] == expected.m_frames[i][1]);
        }
    }

    inline DeltaTrans MakeDeltaTrans(const bool small, const size_t keyCount, const size_t numFrames)
    {
        DeltaTrans delta{};
        delta.m_small = small;
        if (keyCount < 2)
        {
            delta.m_constant = {1.0f, -2.0f, 3.5f};
            return delta;
        }

        delta.m_indices = KeyIndices(keyCount, numFrames);
        delta.m_mins = {-4.0f, 5.0f, -6.0f};
        delta.m_size = {0.5f, 0.75f, 1.0f};
        for (size_t i = 0; i < keyCount; i++)
            delta.m_frames.push_back(
                {static_cast<uint16_t>(small ? i % 256 : i * 7), static_cast<uint16_t>(small ? 200 : 60000), static_cast<uint16_t>(small ? 1 : 3)});
        return delta;
    }

    inline DeltaQuat2 MakeDeltaQuat2(const size_t keyCount, const size_t numFrames)
    {
        DeltaQuat2 delta;
        if (keyCount < 2)
        {
            delta.m_frames.push_back({-1234, 32000});
            return delta;
        }

        delta.m_indices = KeyIndices(keyCount, numFrames);
        for (size_t i = 0; i < keyCount; i++)
            delta.m_frames.push_back({static_cast<int16_t>(i * 3), static_cast<int16_t>(-static_cast<int>(i))});
        return delta;
    }
} // namespace xanim_test
