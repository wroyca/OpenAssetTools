#include "Game/IW5/IW5.h"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>

namespace test::game::iw5::retail_asset_sizes
{
    TEST_CASE("IW5: asset sizes match DB_GetXAssetTypeSize", "[iw5][retail]")
    {
        using namespace IW5;

        REQUIRE(sizeof(PhysPreset) == 80u);
        REQUIRE(sizeof(PhysCollmap) == 88u);
        REQUIRE(sizeof(XAnimParts) == 136u);
        REQUIRE(sizeof(XModelSurfs) == 48u);
        REQUIRE(sizeof(XModel) == 416u);
        REQUIRE(sizeof(Material) == 128u);
        REQUIRE(sizeof(MaterialPixelShader) == 32u);
        REQUIRE(sizeof(MaterialVertexShader) == 32u);
        REQUIRE(sizeof(MaterialVertexDeclaration) == 176u);
        REQUIRE(sizeof(MaterialTechniqueSet) == 456u);
        REQUIRE(sizeof(GfxImage) == 40u);
        REQUIRE(sizeof(snd_alias_list_t) == 24u);
        REQUIRE(sizeof(SndCurve) == 144u);
        REQUIRE(sizeof(LoadedSound) == 64u);
        REQUIRE(sizeof(clipMap_t) == 512u);
        REQUIRE(sizeof(ComWorld) == 24u);
        REQUIRE(sizeof(GlassWorld) == 16u);
        REQUIRE(sizeof(PathData) == 88u);
        REQUIRE(sizeof(VehicleTrack) == 24u);
        REQUIRE(sizeof(MapEnts) == 192u);
        REQUIRE(sizeof(FxWorld) == 176u);
        REQUIRE(sizeof(GfxWorld) == 968u);
        REQUIRE(sizeof(GfxLightDef) == 48u);
    }

    TEST_CASE("IW5: nested structure sizes match the retail loaders", "[iw5][retail]")
    {
        using namespace IW5;

        REQUIRE(sizeof(PhysGeomInfo) == 72u);
        REQUIRE(sizeof(BrushWrapper) == 88u);
        REQUIRE(sizeof(cbrush_t) == 48u);
        REQUIRE(sizeof(ClipInfo) == 128u);
        REQUIRE(sizeof(MaterialInfo) == 32u);
        REQUIRE(sizeof(water_t) == 96u);
        REQUIRE(sizeof(snd_alias_t) == 152u);
        REQUIRE(sizeof(SoundFile) == 24u);
        REQUIRE(sizeof(SpeakerMap) == 64u);
        REQUIRE(sizeof(MSSChannelMap) == 24u);
        REQUIRE(sizeof(MSSSpeakerLevels) == 12u);
        REQUIRE(sizeof(MssSound) == 56u);
        REQUIRE(sizeof(FxGlassPieceDynamics) == 48u);
    }

    TEST_CASE("IW5: structure offsets match the retail loaders", "[iw5][retail]")
    {
        using namespace IW5;

        REQUIRE(offsetof(PhysCollmap, count) == 8u);
        REQUIRE(offsetof(PhysCollmap, geoms) == 16u);
        REQUIRE(offsetof(BrushWrapper, brush) == 24u);
        REQUIRE(offsetof(BrushWrapper, planes) == 80u);

        REQUIRE(offsetof(Material, textureCount) == 86u);
        REQUIRE(offsetof(Material, constantCount) == 87u);
        REQUIRE(offsetof(Material, stateBitsCount) == 88u);
        REQUIRE(offsetof(Material, techniqueSet) == 96u);
        REQUIRE(offsetof(Material, textureTable) == 104u);
        REQUIRE(offsetof(Material, constantTable) == 112u);
        REQUIRE(offsetof(Material, stateBitsTable) == 120u);

        REQUIRE(offsetof(water_t, H0Part0) == 8u);
        REQUIRE(offsetof(water_t, H0Part1) == 16u);
        REQUIRE(offsetof(water_t, wTerm) == 24u);
        REQUIRE(offsetof(water_t, M) == 32u);
        REQUIRE(offsetof(water_t, N) == 36u);
        REQUIRE(offsetof(water_t, image) == 88u);

        REQUIRE(offsetof(XModel, boneNames) == 40u);
        REQUIRE(offsetof(XModel, lodInfo) == 96u);
        REQUIRE(offsetof(XModel, collSurfs) == 328u);
        REQUIRE(offsetof(XModel, boneInfo) == 344u);
        REQUIRE(offsetof(XModel, physPreset) == 392u);
        REQUIRE(offsetof(XModel, physCollmap) == 400u);

        REQUIRE(offsetof(clipMap_t, info) == 16u);
        REQUIRE(offsetof(clipMap_t, pInfo) == 144u);
        REQUIRE(offsetof(clipMap_t, staticModelList) == 160u);
        REQUIRE(offsetof(clipMap_t, cmodels) == 296u);
        REQUIRE(offsetof(clipMap_t, stages) == 312u);
        REQUIRE(offsetof(clipMap_t, smodelNodes) == 384u);
        REQUIRE(offsetof(clipMap_t, dynEntCount) == 392u);
        REQUIRE(offsetof(clipMap_t, dynEntCollList) == 448u);

        REQUIRE(offsetof(snd_alias_t, soundFile) == 40u);
        REQUIRE(offsetof(snd_alias_t, volumeFalloffCurve) == 120u);
        REQUIRE(offsetof(snd_alias_t, speakerMap) == 144u);
        REQUIRE(offsetof(SpeakerMap, name) == 8u);
        REQUIRE(offsetof(SpeakerMap, channelMaps) == 16u);
        REQUIRE(offsetof(MSSSpeakerLevels, levels) == 4u);
        REQUIRE(offsetof(MssSound, data_len) == 24u);
        REQUIRE(offsetof(MssSound, data) == 48u);
    }
} // namespace test::game::iw5::retail_asset_sizes
