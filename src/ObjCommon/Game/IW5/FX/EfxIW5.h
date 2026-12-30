#pragma once

#include "Game/IW5/IW5.h"
#include "Utils/MemoryManager.h"

#include <cstdint>
#include <functional>
#include <istream>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace IW5::efx
{
    inline constexpr int FORMAT_VERSION = 2;
    inline constexpr unsigned char ELEM_TYPE_NONE = 13;
    inline constexpr auto MAX_ELEMS = 32u;
    inline constexpr auto MAX_VISUALS = 32u;
    inline constexpr auto MAX_DECAL_VISUALS = 16u;
    inline constexpr auto MAX_TRAIL_VERTS = 64u;
    inline constexpr auto MAX_TRAIL_INDS = 128u;

    enum EditorFlag : uint32_t
    {
        ED_LOOPING = 0x1u,
        ED_USE_RAND_COLOR = 0x2u,
        ED_USE_RAND_ALPHA = 0x4u,
        ED_USE_RAND_SIZE_0 = 0x8u,
        ED_USE_RAND_SIZE_1 = 0x10u,
        ED_USE_RAND_SCALE = 0x20u,
        ED_USE_RAND_ROT_DELTA = 0x40u,
        ED_MOD_COLOR_BY_ALPHA = 0x80u,
        ED_USE_RAND_VEL_0 = 0x100u,
        ED_USE_RAND_VEL_1 = 0x200u,
        ED_USE_BACK_COMPAT_VEL = 0x400u,
        ED_ABS_VEL_0 = 0x800u,
        ED_ABS_VEL_1 = 0x1000u,
        ED_PLAY_ON_TOUCH = 0x2000u,
        ED_PLAY_ON_DEATH = 0x4000u,
        ED_PLAY_ON_RUN = 0x8000u,
        ED_BOUNDING_SPHERE = 0x10000u,
        ED_USE_ITEM_CLIP = 0x20000u,
        ED_DECAL_FADE_IN = 0x40000u,
        ED_DISABLED = 0x80000000u,
    };

    enum FlagGroup : unsigned
    {
        FLAG_GROUP_EDITOR,
        FLAG_GROUP_ELEM,
        FLAG_GROUP_ATLAS,
    };

    struct FlagName
    {
        const char* name;
        FlagGroup group;
        uint32_t mask;
        uint32_t value;
    };

    inline constexpr FlagName FLAG_NAMES[]{
        {"looping",                  FLAG_GROUP_EDITOR, 0x1u,        0x1u       },
        {"useRandColor",             FLAG_GROUP_EDITOR, 0x2u,        0x2u       },
        {"useRandAlpha",             FLAG_GROUP_EDITOR, 0x4u,        0x4u       },
        {"useRandSize0",             FLAG_GROUP_EDITOR, 0x8u,        0x8u       },
        {"useRandSize1",             FLAG_GROUP_EDITOR, 0x10u,       0x10u      },
        {"useRandScale",             FLAG_GROUP_EDITOR, 0x20u,       0x20u      },
        {"useRandRotDelta",          FLAG_GROUP_EDITOR, 0x40u,       0x40u      },
        {"modColorByAlpha",          FLAG_GROUP_EDITOR, 0x80u,       0x80u      },
        {"useRandVel0",              FLAG_GROUP_EDITOR, 0x100u,      0x100u     },
        {"useRandVel1",              FLAG_GROUP_EDITOR, 0x200u,      0x200u     },
        {"useBackCompatVel",         FLAG_GROUP_EDITOR, 0x400u,      0x400u     },
        {"absVel0",                  FLAG_GROUP_EDITOR, 0x800u,      0x800u     },
        {"absVel1",                  FLAG_GROUP_EDITOR, 0x1000u,     0x1000u    },
        {"playOnTouch",              FLAG_GROUP_EDITOR, 0x2000u,     0x2000u    },
        {"playOnDeath",              FLAG_GROUP_EDITOR, 0x4000u,     0x4000u    },
        {"playOnRun",                FLAG_GROUP_EDITOR, 0x8000u,     0x8000u    },
        {"boundingSphere",           FLAG_GROUP_EDITOR, 0x10000u,    0x10000u   },
        {"useItemClip",              FLAG_GROUP_EDITOR, 0x20000u,    0x20000u   },
        {"disabled",                 FLAG_GROUP_EDITOR, 0x80000000u, 0x80000000u},
        {"decalFadeIn",              FLAG_GROUP_EDITOR, 0x40000u,    0x40000u   },
        {"spawnRelative",            FLAG_GROUP_ELEM,   0x2u,        0x2u       },
        {"spawnFrustumCull",         FLAG_GROUP_ELEM,   0x4u,        0x4u       },
        {"runnerUsesRandRot",        FLAG_GROUP_ELEM,   0x8u,        0x8u       },
        {"spawnOffsetNone",          FLAG_GROUP_ELEM,   0x30u,       0x0u       },
        {"spawnOffsetSphere",        FLAG_GROUP_ELEM,   0x30u,       0x10u      },
        {"spawnOffsetCylinder",      FLAG_GROUP_ELEM,   0x30u,       0x20u      },
        {"runRelToWorld",            FLAG_GROUP_ELEM,   0xC0u,       0x0u       },
        {"runRelToSpawn",            FLAG_GROUP_ELEM,   0xC0u,       0x40u      },
        {"runRelToEffect",           FLAG_GROUP_ELEM,   0xC0u,       0x80u      },
        {"runRelToOffset",           FLAG_GROUP_ELEM,   0xC0u,       0xC0u      },
        {"useCollision",             FLAG_GROUP_ELEM,   0x100u,      0x100u     },
        {"dieOnTouch",               FLAG_GROUP_ELEM,   0x200u,      0x200u     },
        {"drawPastFog",              FLAG_GROUP_ELEM,   0x400u,      0x400u     },
        {"drawWithViewModel",        FLAG_GROUP_ELEM,   0x800u,      0x800u     },
        {"blocksSight",              FLAG_GROUP_ELEM,   0x1000u,     0x1000u    },
        {"modelUsesPhysics",         FLAG_GROUP_ELEM,   0x8000000u,  0x8000000u },
        {"nonUniformScale",          FLAG_GROUP_ELEM,   0x10000000u, 0x10000000u},
        {"cloudShapeCube",           FLAG_GROUP_ELEM,   0x60000000u, 0x0u       },
        {"cloudShapeSphereLarge",    FLAG_GROUP_ELEM,   0x60000000u, 0x20000000u},
        {"cloudShapeSphereMedium",   FLAG_GROUP_ELEM,   0x60000000u, 0x40000000u},
        {"cloudShapeSphereSmall",    FLAG_GROUP_ELEM,   0x60000000u, 0x60000000u},
        {"fountainDisableCollision", FLAG_GROUP_ELEM,   0x80000000u, 0x80000000u},
        {"drawInThermalOnly",        FLAG_GROUP_ELEM,   0x2000u,     0x2000u    },
        {"trailOrientByVelocity",    FLAG_GROUP_ELEM,   0x4000u,     0x4000u    },
        {"emitOrientByElem",         FLAG_GROUP_ELEM,   0x8000u,     0x8000u    },
        {"unknownFlag16",            FLAG_GROUP_ELEM,   0x10000u,    0x10000u   },
        {"unknownFlag18",            FLAG_GROUP_ELEM,   0x40000u,    0x40000u   },
        {"startFixed",               FLAG_GROUP_ATLAS,  0x3u,        0x0u       },
        {"startRandom",              FLAG_GROUP_ATLAS,  0x3u,        0x1u       },
        {"startIndexed",             FLAG_GROUP_ATLAS,  0x3u,        0x2u       },
        {"playOverLife",             FLAG_GROUP_ATLAS,  0x4u,        0x4u       },
        {"loopOnlyNTimes",           FLAG_GROUP_ATLAS,  0x8u,        0x8u       },
    };

    inline constexpr const char* VISUAL_KEYWORDS[]{
        "billboardSprite",
        "orientedSprite",
        "tail",
        "trail",
        "cloud",
        "sparkCloud",
        "sparkFountain",
        "model",
        "light",
        "spotLight",
        "sound",
        "decal",
        "runner",
    };

    enum Route : int
    {
        ROUTE_RGBA = 0,
        ROUTE_SIZE_0 = 1,
        ROUTE_SIZE_1 = 2,
        ROUTE_SCALE = 3,
        ROUTE_ROTATION = 4,
        ROUTE_NONE = 6,
    };

    struct Curve
    {
        int dimensions = 1;
        std::vector<float> keys;

        [[nodiscard]] size_t KeyCount() const
        {
            return keys.size() / static_cast<size_t>(dimensions + 1);
        }
    };

    struct Graph
    {
        float scale = 0.0f;
        Curve curves[2];
    };

    struct TrailVertex
    {
        float pos[2];
        float texCoord;
    };

    struct Visual
    {
        std::string name;
        const void* asset = nullptr;
        Material* marks[2]{};
        const Material* atlasMaterial = nullptr;
        bool atlasUnknown = false;
    };

    struct Elem
    {
        std::string name;
        uint32_t editorFlags = 0;
        uint32_t flags = 0;
        FxFloatRange spawnRange{};
        FxFloatRange fadeInRange{};
        FxFloatRange fadeOutRange{};
        float spawnFrustumCullRadius = 0.0f;
        FxIntRange spawnLooping{};
        FxIntRange spawnOneShot{};
        FxIntRange spawnDelayMsec{};
        FxIntRange lifeSpanMsec{};
        FxFloatRange spawnOrigin[3]{};
        FxFloatRange spawnOffsetRadius{};
        FxFloatRange spawnOffsetHeight{};
        FxFloatRange spawnAngles[3]{};
        FxFloatRange angularVelocity[3]{};
        FxFloatRange initialRotation{};
        FxFloatRange gravity{};
        FxFloatRange elasticity{};
        uint32_t atlasBehavior = 0;
        int atlasIndex = 0;
        int atlasFps = 0;
        int atlasLoopCount = 0;
        int atlasColIndexBits = 0;
        int atlasRowIndexBits = 0;
        int atlasEntryCount = 0;
        Graph velGraphs[2][3];
        Graph rotGraph;
        Graph sizeGraphs[2];
        Graph scaleGraph;
        Graph colorGraph;
        Graph alphaGraph;
        float lightingFrac = 0.0f;
        float decalFadeInTime = 0.0f;
        float collOffset[3]{};
        float collRadius = 0.0f;
        std::string fxOnImpact;
        std::string fxOnDeath;
        int sortOrder = 5;
        std::string emission;
        FxFloatRange emitDist{};
        FxFloatRange emitDistVariance{};
        int trailSplitDist = 0;
        int trailSplitArcDist = 0;
        int trailSplitTime = 0;
        int trailRepeatDist = 0;
        float trailScrollTime = 0.0f;
        std::vector<TrailVertex> trailVerts;
        std::vector<uint16_t> trailInds;
        float sparkFountainGravity = 0.0f;
        float sparkFountainBounceFrac = 0.0f;
        float sparkFountainBounceRand = 0.0f;
        float sparkFountainSparkSpacing = 0.0f;
        float sparkFountainSparkLength = 0.0f;
        int sparkFountainSparkCount = 0;
        float sparkFountainLoopTime = 0.0f;
        float sparkFountainVelMin = 0.0f;
        float sparkFountainVelMax = 0.0f;
        float sparkFountainVelConeAngle = 0.0f;
        float sparkFountainRestSpeed = 0.0f;
        float sparkFountainBoostTime = 0.0f;
        float sparkFountainBoostFactor = 0.0f;
        int randomSeed = 0;
        std::optional<int> velocityFlags;
        bool hasSpotLightDef = false;
        FxSpotLightDef spotLightDef{};
        unsigned char elemType = ELEM_TYPE_NONE;
        std::vector<Visual> visuals;
    };

    struct Effect
    {
        float occlusionQueryDepthBias = 0.0f;
        int occlusionQueryFadeIn = 0;
        int occlusionQueryFadeOut = 0;
        FxFloatRange occlusionQueryScaleRange{1.0f, 0.0f};
        std::optional<int> effectFlags;
        std::vector<Elem> elems;
    };

    void InitDefaultElem(Elem& elem, int version);

    [[nodiscard]] bool Parse(std::istream& stream, Effect& effect, std::string& error);
    void Write(std::ostream& stream, const Effect& effect);

    [[nodiscard]] std::string MarkMaterialName(const char* prefix, const std::string& visualName);
    [[nodiscard]] std::string VisualMaterialName(const std::string& visualName);

    [[nodiscard]] float SampleCurve(const Curve& curve, float time);

    using EmittedEffectLookup = std::function<const FxEffectDef*(const std::string& name)>;

    void ConvertElem(const Elem& elem, int velStateCount, int visStateCount, FxElemDef& out, MemoryManager& memory);
    [[nodiscard]] int VelStateCount(const Elem& elem);
    [[nodiscard]] int VisStateCount(const Elem& elem);
    [[nodiscard]] std::vector<const Curve*> VisStateCurves(const Elem& elem);
    void VisualRouting(const Elem& elem, int (&routing)[5]);
    [[nodiscard]] int EffectTotalSize(const FxEffectDef& effect);
    [[nodiscard]] float CurveErrorAt(const Curve& curve, int intervals);
    [[nodiscard]] int SampleCountOf(const std::vector<const Curve*>& curves, int maxIntervals);
    [[nodiscard]] int MaxIntervals(const Elem& elem);
    void Convert(const Effect& effect, const char* name, FxEffectDef& out, MemoryManager& memory, const EmittedEffectLookup& lookupEmitted);
} // namespace IW5::efx
