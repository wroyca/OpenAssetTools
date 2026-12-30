#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace IW5::d3dbsp
{
    inline constexpr std::array<char, 4> BSP_MAGIC{'I', 'B', 'S', 'P'};
    inline constexpr uint32_t BSP_VERSION = 37u;
    inline constexpr uint32_t NO_STRING = 0xFFFFFFFFu;
    inline constexpr int32_t NO_INDEX = -1;

    enum class LumpType : uint32_t
    {
        LUMP_MATERIALS = 0,
        LUMP_LIGHTGRID_ENTRIES = 2,
        LUMP_PLANES = 4,
        LUMP_LAYERED_INDICES = 11,
        LUMP_PORTALVERTS = 19,
        LUMP_COLLISIONVERTS = 31,
        LUMP_COLLISIONTRIS = 32,
        LUMP_COLLISION_EDGE_WALKABLE = 33,
        LUMP_COLLISIONBORDERS = 34,
        LUMP_ENTITIES = 39,
        LUMP_VERTEX_LAYER_DATA = 42,
        LUMP_LIGHTGRID_HEADER = 44,
        LUMP_LIGHTGRID_ROWS = 45,

        LUMP_STRINGS = 64,
        LUMP_PLANE_TYPES = 65,
        LUMP_DPVS_PLANES = 66,
        LUMP_DPVS_PLANE_TYPES = 67,

        LUMP_CLIP_HEADER = 70,
        LUMP_CLIP_STATIC_MODELS = 71,
        LUMP_CLIP_BRUSHSIDES = 72,
        LUMP_CLIP_BRUSHEDGES = 73,
        LUMP_CLIP_NODES = 74,
        LUMP_CLIP_LEAFS = 75,
        LUMP_CLIP_LEAFBRUSH_NODES = 76,
        LUMP_CLIP_LEAFBRUSHES = 77,
        LUMP_CLIP_LEAFBRUSH_NODE_BRUSHES = 78,
        LUMP_CLIP_PARTITIONS = 80,
        LUMP_CLIP_AABB_TREES = 81,
        LUMP_CLIP_SUBMODELS = 82,
        LUMP_CLIP_BRUSHES = 83,
        LUMP_CLIP_BRUSH_BOUNDS = 84,
        LUMP_CLIP_BRUSH_CONTENTS = 85,
        LUMP_CLIP_SMODEL_NODES = 86,
        LUMP_CLIP_DYN_ENTS = 87,
        LUMP_CLIP_DYN_ENT_HINGES = 88,
        LUMP_CLIP_STAGES = 89,

        LUMP_COM_HEADER = 90,
        LUMP_COM_PRIMARY_LIGHTS = 91,

        LUMP_GLASS_SYSTEM = 95,
        LUMP_GLASS_DEFS = 96,
        LUMP_GLASS_INIT_PIECES = 97,
        LUMP_GLASS_LIGHTING_HANDLES = 98,
        LUMP_GLASS_INIT_GEO_DATA = 99,

        LUMP_GAME_HEADER = 100,
        LUMP_GAME_GLASS_DATA = 101,
        LUMP_GAME_GLASS_PIECES = 102,
        LUMP_GAME_GLASS_NAMES = 103,
        LUMP_GAME_GLASS_NAME_PIECES = 104,
        LUMP_PATH_HEADER = 105,
        LUMP_PATH_NODES = 106,
        LUMP_PATH_LINKS = 107,
        LUMP_PATH_CHAIN_NODE_FOR_NODE = 108,
        LUMP_PATH_NODE_FOR_CHAIN_NODE = 109,
        LUMP_PATH_VIS = 110,
        LUMP_PATH_NODE_TREES = 111,
        LUMP_PATH_NODE_TREE_NODES = 112,
        LUMP_VEHICLE_SEGMENTS = 113,
        LUMP_VEHICLE_SECTORS = 114,
        LUMP_VEHICLE_OBSTACLES = 115,
        LUMP_VEHICLE_BRANCHES = 116,

        LUMP_GFX_HEADER = 120,
        LUMP_GFX_SUN = 121,
        LUMP_GFX_SKIES = 122,
        LUMP_GFX_SKY_START_SURFS = 123,
        LUMP_GFX_DPVS_NODES = 124,
        LUMP_GFX_CELLS = 125,
        LUMP_GFX_PORTALS = 126,
        LUMP_GFX_CELL_PROBES = 127,
        LUMP_GFX_AABB_TREES = 128,
        LUMP_GFX_AABB_SMODEL_INDEXES = 129,
        LUMP_GFX_REFLECTION_PROBES = 130,
        LUMP_GFX_LIGHTMAPS = 131,
        LUMP_GFX_VERTICES = 132,
        LUMP_GFX_LIGHTGRID_COLORS = 133,
        LUMP_GFX_MODELS = 134,
        LUMP_GFX_MATERIAL_MEMORY = 135,
        LUMP_GFX_SHADOW_GEOMETRY = 136,
        LUMP_GFX_SHADOW_SURFACES = 137,
        LUMP_GFX_SHADOW_SMODELS = 138,
        LUMP_GFX_LIGHT_REGIONS = 139,
        LUMP_GFX_LIGHT_REGION_HULLS = 140,
        LUMP_GFX_LIGHT_REGION_AXES = 141,
        LUMP_GFX_SORTED_SURFACES = 142,
        LUMP_GFX_SMODEL_INSTS = 143,
        LUMP_GFX_SURFACES = 144,
        LUMP_GFX_SURFACE_BOUNDS = 145,
        LUMP_GFX_SMODEL_DRAW_INSTS = 146,
        LUMP_GFX_HERO_ONLY_LIGHTS = 147,
        LUMP_GFX_PROBE_REFERENCES = 148,
        LUMP_GFX_CELL_PROBE_REFERENCES = 149,

        LUMP_TRIGGER_MODELS = 150,
        LUMP_TRIGGER_HULLS = 151,
        LUMP_TRIGGER_SLABS = 152,
        LUMP_CLIENT_TRIGGER_MODELS = 154,
        LUMP_CLIENT_TRIGGER_HULLS = 155,
        LUMP_CLIENT_TRIGGER_SLABS = 156,
        LUMP_CLIENT_TRIGGER_AABB_NODES = 157,
        LUMP_CLIENT_TRIGGER_STRING = 158,
        LUMP_CLIENT_TRIGGER_STRING_OFFSETS = 159,
        LUMP_CLIENT_TRIGGER_TYPES = 160,
        LUMP_CLIENT_TRIGGER_ORIGINS = 161,
        LUMP_CLIENT_TRIGGER_SCRIPT_DELAYS = 162,
        LUMP_CLIENT_TRIGGER_AUDIO = 163,
        LUMP_STAGE_TRIGGER_MODELS = 164,
        LUMP_STAGE_TRIGGER_HULLS = 165,
        LUMP_STAGE_TRIGGER_SLABS = 166,

        LUMP_ADDON_HEADER = 170,
        LUMP_ADDON_SUBMODELS = 171,
        LUMP_ADDON_MODELS = 172,
    };

    struct DiskBounds
    {
        float midPoint[3];
        float halfSize[3];
    };

    struct DiskMaterial
    {
        char name[64];
        int32_t surfaceFlags;
        int32_t contents;
    };

    struct DiskPlane
    {
        float normal[3];
        float dist;
    };

    struct DiskClipHeader
    {
        int32_t isInUse;
        uint32_t checksum;
        uint32_t mapEnts;
        int32_t triCount;
        uint32_t hasPInfo;
        uint32_t stageTriggerShared;
        unsigned char padding[44];
    };

    struct DiskSubModel
    {
        DiskBounds bounds;
        float radius;
        uint32_t hasInfo;
        unsigned short firstCollAabbIndex;
        unsigned short collAabbCount;
        int32_t brushContents;
        int32_t terrainContents;
        DiskBounds leafBounds;
        int32_t leafBrushNode;
    };

    struct DiskAddonHeader
    {
        uint32_t hasInfo;
    };

    struct DiskStaticModel
    {
        uint32_t xmodel;
        float origin[3];
        float invScaledAxis[3][3];
        DiskBounds absBounds;
    };

    struct DiskBrushSide
    {
        int32_t plane;
        uint16_t materialNum;
        unsigned char firstAdjacentSideOffset;
        unsigned char edgeCount;
    };

    struct DiskNode
    {
        int32_t plane;
        int16_t children[2];
    };

    enum class LeafBrushNodeKind : uint8_t
    {
        CHILDREN = 0,
        LEAF_BRUSHES = 1,
        OWN_BRUSHES = 2,
        NO_BRUSHES = 3,
    };

    struct DiskLeafBrushNode
    {
        unsigned char axis;
        LeafBrushNodeKind kind;
        int16_t leafBrushCount;
        int32_t contents;
        uint32_t first;
        uint32_t second;
        uint16_t childOffset[2];
    };

    struct DiskPartition
    {
        unsigned char triCount;
        unsigned char borderCount;
        unsigned char firstVertSegment;
        unsigned char pad;
        int32_t firstTri;
        int32_t firstBorder;
    };

    struct DiskBrush
    {
        uint16_t numsides;
        uint16_t glassPieceIndex;
        int32_t firstSide;
        int32_t baseAdjacentSide;
        int16_t axialMaterialNum[2][3];
        unsigned char firstAdjacentSideOffsets[2][3];
        unsigned char edgeCount[2][3];
    };

    struct DiskDynEntity
    {
        uint32_t list;
        int32_t type;
        float quat[4];
        float origin[3];
        uint32_t xModel;
        uint16_t brushModel;
        uint16_t physicsBrushModel;
        uint32_t destroyFx;
        uint32_t physPreset;
        int32_t health;
        int32_t hinge;
        float centerOfMass[3];
        float momentsOfInertia[3];
        float productsOfInertia[3];
        int32_t contents;
    };

    struct DiskComHeader
    {
        int32_t isInUse;
    };

    struct DiskPrimaryLight
    {
        unsigned char type;
        unsigned char canUseShadowMap;
        unsigned char exponent;
        unsigned char unused;
        float color[3];
        float dir[3];
        float up[3];
        float origin[3];
        float radius;
        float cosHalfFovOuter;
        float cosHalfFovInner;
        float cosHalfFovExpanded;
        float rotationLimit;
        float translationLimit;
        uint32_t defName;
    };

    struct DiskGlassSystem
    {
        int32_t time;
        int32_t prevTime;
        uint32_t pieceLimit;
        uint32_t pieceWordCount;
        uint32_t cellCount;
        uint32_t activePieceCount;
        uint32_t firstFreePiece;
        uint32_t geoDataLimit;
        uint32_t geoDataCount;
        uint32_t needToCompactData;
        int32_t initCount;
        float effectChanceAccum;
        int32_t lastPieceDeletionTime;
    };

    struct DiskGlassDef
    {
        float halfThickness;
        float texVecs[2][2];
        uint32_t color;
        uint32_t material;
        uint32_t materialShattered;
        uint32_t physPreset;
    };

    struct DiskGameHeader
    {
        uint32_t hasGlassWorld;
        uint32_t hasGlassData;
        uint32_t hasPathData;
        uint32_t hasVehicleTrack;
    };

    struct DiskGlassData
    {
        uint16_t damageToWeaken;
        uint16_t damageToDestroy;
        unsigned char pad[108];
    };

    struct DiskGlassName
    {
        uint32_t nameStr;
        uint16_t name;
        uint16_t pieceCount;
        uint32_t firstPieceIndex;
    };

    struct DiskPathHeader
    {
        uint32_t chainNodeCount;
        int32_t visBytes;
        int32_t nodeTreeCount;
    };

    struct DiskPathNode
    {
        int32_t type;
        uint16_t spawnflags;
        int16_t wOverlapNode[2];
        uint16_t pad;
        uint32_t targetname;
        uint32_t script_linkName;
        uint32_t script_noteworthy;
        uint32_t target;
        uint32_t animscript;
        int32_t animscriptfunc;
        float vOrigin[3];
        float fAngle;
        float forward[2];
        uint32_t minUseDistSq;
        int32_t error;
        uint32_t firstLink;
        uint32_t linkCount;
        int32_t iFreeTime;
        int32_t iValidTime[3];
        int32_t dangerousNodeTime[3];
        int32_t inPlayerLOSTime;
        int16_t wLinkCount;
        int16_t wOverlapCount;
        int16_t turretEntNumber;
        unsigned char userCount;
        uint8_t hasBadPlaceLink;
    };

    struct DiskPathNodeTree
    {
        int32_t axis;
        float dist;
        int32_t first;
        int32_t second;
    };

    struct DiskVehicleSegment
    {
        uint32_t targetName;
        uint32_t firstSector;
        uint32_t sectorCount;
        uint32_t firstNextBranch;
        uint32_t nextBranchCount;
        uint32_t firstPrevBranch;
        uint32_t prevBranchCount;
        float endEdgeDir[2];
        float endEdgeDist;
        float totalLength;
    };

    struct DiskVehicleSector
    {
        float startEdgeDir[2];
        float startEdgeDist;
        float leftEdgeDir[2];
        float leftEdgeDist;
        float rightEdgeDir[2];
        float rightEdgeDist;
        float sectorLength;
        float sectorWidth;
        float totalPriorLength;
        float totalFollowingLength;
        uint32_t firstObstacle;
        uint32_t obstacleCount;
    };

    struct DiskGfxHeader
    {
        uint32_t baseName;
        uint32_t checksum;
        uint32_t mapVtxChecksum;
        DiskBounds bounds;
        int32_t fogTypesAllowed;
        uint32_t sortKeyLitDecal;
        uint32_t sortKeyEffectDecal;
        uint32_t sortKeyEffectAuto;
        uint32_t sortKeyDistortion;
        uint32_t primaryLightCount;
        uint32_t lastSunPrimaryLightIndex;
        int32_t cellCount;
        float outdoorLookupMatrix[4][4];
        uint32_t outdoorImage;
        uint32_t lightmapOverridePrimary;
        uint32_t lightmapOverrideSecondary;
        uint32_t dynEntClientWordCount[2];
        uint32_t dynEntClientCount[2];
        uint32_t lightGridHasLightRegions;
        uint32_t lightGridUseSkyForLowZ;
        uint32_t lightGridLastSunPrimaryLightIndex;
        uint32_t smodelCount;
        uint32_t staticSurfaceCount;
        uint32_t staticSurfaceCountNoDecal;
        uint32_t litOpaqueSurfsBegin;
        uint32_t litOpaqueSurfsEnd;
        uint32_t litTransSurfsBegin;
        uint32_t litTransSurfsEnd;
        uint32_t shadowCasterSurfsBegin;
        uint32_t shadowCasterSurfsEnd;
        uint32_t emissiveSurfsBegin;
        uint32_t emissiveSurfsEnd;
        uint32_t smodelVisDataCount;
        uint32_t surfaceVisDataCount;
    };

    struct DiskSun
    {
        uint32_t hasValidData;
        uint32_t spriteMaterial;
        uint32_t flareMaterial;
        float spriteSize;
        float flareMinSize;
        float flareMinDot;
        float flareMaxSize;
        float flareMaxDot;
        float flareMaxAlpha;
        int32_t flareFadeInTime;
        int32_t flareFadeOutTime;
        float blindMinDot;
        float blindMaxDot;
        float blindMaxDarken;
        int32_t blindFadeInTime;
        int32_t blindFadeOutTime;
        float glareMinDot;
        float glareMaxDot;
        float glareMaxLighten;
        int32_t glareFadeInTime;
        int32_t glareFadeOutTime;
        float sunFxPosition[3];
    };

    struct DiskSky
    {
        uint32_t firstStartSurf;
        uint32_t startSurfCount;
        uint32_t image;
        int32_t samplerState;
    };

    struct DiskCell
    {
        DiskBounds bounds;
        uint32_t firstPortal;
        uint32_t portalCount;
        uint32_t firstProbe;
        uint32_t probeCount;
        uint32_t firstProbeReference;
        uint32_t probeReferenceCount;
        uint32_t firstAabbTree;
        uint32_t aabbTreeCount;
    };

    struct DiskPortal
    {
        float plane[4];
        uint32_t cellIndex;
        uint32_t firstVertex;
        uint32_t vertexCount;
        float hullAxis[2][3];
    };

    struct DiskAabbTree
    {
        DiskBounds bounds;
        uint16_t childCount;
        uint16_t surfaceCount;
        uint16_t startSurfIndex;
        uint16_t surfaceCountNoDecal;
        uint16_t startSurfIndexNoDecal;
        uint16_t smodelIndexCount;
        int32_t childrenOffset;
        int32_t smodelIndexOwner;
        uint32_t smodelIndexOffset;
    };

    struct DiskReflectionProbe
    {
        uint32_t image;
        float origin[3];
    };

    struct DiskProbeReference
    {
        float origin[3];
        uint32_t index;
    };

    struct DiskLightmap
    {
        uint32_t primary;
        uint32_t secondary;
    };

    struct DiskBrushModel
    {
        DiskBounds bounds;
        float radius;
        uint16_t surfaceCount;
        uint16_t startSurfIndex;
        uint16_t surfaceCountNoDecal;
        uint16_t pad;
    };

    struct DiskMaterialMemory
    {
        uint32_t material;
        int32_t memory;
    };

    struct DiskShadowGeometry
    {
        uint32_t firstSurface;
        uint32_t surfaceCount;
        uint32_t firstSmodel;
        uint32_t smodelCount;
    };

    struct DiskLightRegion
    {
        uint32_t firstHull;
        uint32_t hullCount;
    };

    struct DiskLightRegionHull
    {
        float kdopMidPoint[9];
        float kdopHalfSize[9];
        uint32_t firstAxis;
        uint32_t axisCount;
    };

    struct DiskSurface
    {
        uint32_t vertexLayerData;
        uint32_t firstVertex;
        uint16_t vertexCount;
        uint16_t triCount;
        uint32_t baseIndex;
        uint32_t material;
        uint32_t laf;
    };

    struct DiskStaticModelDrawInst
    {
        float origin[3];
        float axis[3][3];
        float scale;
        uint32_t model;
        uint16_t cullDist;
        uint16_t lightingHandle;
        unsigned char reflectionProbeIndex;
        unsigned char primaryLightIndex;
        unsigned char flags;
        unsigned char firstMtlSkinIndex;
        uint32_t groundLighting;
        uint16_t cacheId[4];
    };

    struct DiskStage
    {
        uint32_t name;
        float origin[3];
        uint16_t triggerIndex;
        unsigned char sunPrimaryLightIndex;
        unsigned char pad;
    };

    static_assert(sizeof(DiskBounds) == 24);
    static_assert(sizeof(DiskMaterial) == 72);
    static_assert(sizeof(DiskPlane) == 16);
    static_assert(sizeof(DiskClipHeader) == 68);
    static_assert(sizeof(DiskSubModel) == 72);
    static_assert(sizeof(DiskStaticModel) == 76);
    static_assert(sizeof(DiskBrushSide) == 8);
    static_assert(sizeof(DiskNode) == 8);
    static_assert(sizeof(DiskLeafBrushNode) == 20);
    static_assert(sizeof(DiskPartition) == 12);
    static_assert(sizeof(DiskBrush) == 36);
    static_assert(sizeof(DiskDynEntity) == 100);
    static_assert(sizeof(DiskPrimaryLight) == 80);
    static_assert(sizeof(DiskGlassSystem) == 52);
    static_assert(sizeof(DiskGlassDef) == 36);
    static_assert(sizeof(DiskGlassData) == 112);
    static_assert(sizeof(DiskGlassName) == 12);
    static_assert(sizeof(DiskPathNode) == 116);
    static_assert(sizeof(DiskPathNodeTree) == 16);
    static_assert(sizeof(DiskVehicleSegment) == 44);
    static_assert(sizeof(DiskVehicleSector) == 60);
    static_assert(sizeof(DiskSun) == 96);
    static_assert(sizeof(DiskSky) == 16);
    static_assert(sizeof(DiskCell) == 56);
    static_assert(sizeof(DiskPortal) == 52);
    static_assert(sizeof(DiskAabbTree) == 48);
    static_assert(sizeof(DiskReflectionProbe) == 16);
    static_assert(sizeof(DiskProbeReference) == 16);
    static_assert(sizeof(DiskBrushModel) == 36);
    static_assert(sizeof(DiskSurface) == 24);
    static_assert(sizeof(DiskStaticModelDrawInst) == 76);
    static_assert(sizeof(DiskStage) == 20);
} // namespace IW5::d3dbsp
