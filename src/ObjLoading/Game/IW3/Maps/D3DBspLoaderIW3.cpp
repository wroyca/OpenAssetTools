#include "D3DBspLoaderIW3.h"

#include "Asset/AssetRegistration.h"
#include "D3DBspAssetCreationStateIW3.h"
#include "Game/IW3/CommonIW3.h"
#include "Game/IW3/LinkerRandomStateIW3.h"
#include "Game/IW3/Maps/D3DBspCommonIW3.h"
#include "Game/IW3/Maps/D3DBspLeafBrushIW3.h"
#include "Game/IW3/Maps/D3DBspMathIW3.h"
#include "Game/IW3/Maps/SunIW3.h"
#include "Image/D3DFormat.h"
#include "Image/ImageCommon.h"
#include "Image/IwiLoader.h"
#include "Image/IwiTypes.h"
#include "Image/Texture.h"
#include "Pool/GlobalAssetPool.h"
#include "Utils/Logging/Log.h"
#include "Utils/MsvcSort.h"
#include "Utils/StringUtils.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace IW3;

namespace
{
    using d3dbsp::AllocLeafBrushNode;
    using d3dbsp::AnglesToAxis;
    using d3dbsp::AxisToQuat;
    using d3dbsp::DEG_TO_RAD;
    using d3dbsp::LinkerFloat;
    using d3dbsp::LinkerTrig;
    using d3dbsp::PartitionLeafBrushes_r;
    using d3dbsp::ReflectionProbeColorCorrection;
    using d3dbsp::TransformReflectionProbeColor;

    using enum IW3::d3dbsp::LumpType;
    using enum IW3::d3dbsp::TrisType;

    using BspLoadResult = std::expected<void, std::string>;

    template<typename T> using BspLoadValue = std::expected<T, std::string>;

    constexpr auto RAW_LIGHT_TYPE_OFFSET = 0uz;
    constexpr auto RAW_LIGHT_CAN_USE_SHADOW_MAP_OFFSET = 1uz;
    constexpr auto RAW_LIGHT_UNUSED_OFFSET = 2uz;
    constexpr auto RAW_LIGHT_COLOR_OFFSET = 4uz;
    constexpr auto RAW_LIGHT_DIR_OFFSET = 16uz;
    constexpr auto RAW_LIGHT_ORIGIN_OFFSET = 28uz;
    constexpr auto RAW_LIGHT_RADIUS_OFFSET = 40uz;
    constexpr auto RAW_LIGHT_COS_HALF_FOV_OUTER_OFFSET = 44uz;
    constexpr auto RAW_LIGHT_COS_HALF_FOV_INNER_OFFSET = 48uz;
    constexpr auto RAW_LIGHT_EXPONENT_OFFSET = 52uz;
    constexpr auto RAW_LIGHT_ROTATION_LIMIT_OFFSET = 56uz;
    constexpr auto RAW_LIGHT_TRANSLATION_LIMIT_OFFSET = 60uz;
    constexpr auto RAW_LIGHT_DEF_NAME_OFFSET = 64uz;
    constexpr auto RAW_LIGHT_DEF_NAME_SIZE = 64uz;
    constexpr auto RAW_MATERIAL_SIZE = 72uz;
    constexpr auto RAW_PLANE_SIZE = 16uz;
    constexpr auto RAW_BRUSHSIDE_SIZE = 8uz;
    constexpr auto RAW_BRUSH_HEADER_SIZE = 4uz;
    constexpr auto RAW_CLIP_NODE_SIZE = 36uz;
    constexpr auto RAW_LEAF_SIZE = 24uz;
    constexpr auto RAW_LEAF_CELL_INDEX_OFFSET = 20uz;
    constexpr auto RAW_LEAF_BRUSH_SIZE = 4uz;
    constexpr auto RAW_VEC3_SIZE = 12uz;
    constexpr auto RAW_TRI_INDICES_SIZE = 6uz;
    constexpr auto RAW_COLLISION_BORDER_SIZE = 28uz;
    constexpr auto RAW_COLLISION_PARTITION_SIZE = 12uz;
    constexpr auto RAW_COLLISION_AABB_SIZE = 32uz;
    constexpr auto RAW_MODEL_SIZE = 48uz;
    constexpr auto RAW_WORLD_SURFACE_SIZE = 24uz;
    constexpr auto RAW_WORLD_VERTEX_SIZE = 68uz;
    constexpr auto RAW_WORLD_AABB_TREE_SIZE = 12uz;
    constexpr auto RAW_WORLD_CELL_SIZE = 112uz;
    constexpr auto RAW_WORLD_PORTAL_SIZE = 16uz;
    constexpr auto RAW_LIGHTGRID_ENTRY_SIZE = sizeof(GfxLightGridEntry);
    constexpr auto RAW_LIGHTGRID_COLOR_SIZE = sizeof(GfxLightGridColors);
    constexpr auto RAW_LIGHT_REGION_HULL_SIZE = 76uz;
    constexpr auto RAW_LIGHT_REGION_AXIS_SIZE = sizeof(GfxLightRegionAxis);
    constexpr auto LIGHTMAP_PRIMARY_RAW_PAGE_SIZE = 0x100000uz;
    constexpr auto LIGHTMAP_SECONDARY_RAW_PAGE_SIZE = 0x200000uz;
    constexpr auto LIGHTMAP_RAW_PAGE_SIZE = LIGHTMAP_SECONDARY_RAW_PAGE_SIZE + LIGHTMAP_PRIMARY_RAW_PAGE_SIZE;
    constexpr auto LIGHTMAP_PRIMARY_RAW_WIDTH = 1024u;
    constexpr auto LIGHTMAP_PRIMARY_RAW_HEIGHT = 1024u;
    constexpr auto LIGHTMAP_SECONDARY_RAW_WIDTH = 512u;
    constexpr auto LIGHTMAP_SECONDARY_RAW_HEIGHT = 1024u;
    constexpr auto LIGHTMAP_SECONDARY_HALF_HEIGHT = LIGHTMAP_SECONDARY_RAW_HEIGHT / 2u;
    constexpr auto LIGHTMAP_SECONDARY_PIXEL_SIZE = 4u;
    constexpr auto REFLECTION_PROBE_SIZE = 64u;
    constexpr auto REFLECTION_PROBE_MIP_COUNT = 7u;
    constexpr auto REFLECTION_PROBE_NAME_SIZE = 64uz;
    constexpr auto REFLECTION_PROBE_RAW_DATA_SIZE = 0x1FFF8uz;
    constexpr auto REFLECTION_PROBE_RECORD_SIZE = sizeof(float) * 3uz + REFLECTION_PROBE_NAME_SIZE + REFLECTION_PROBE_RAW_DATA_SIZE;
    constexpr auto MATERIAL_USAGE_HASH_SIZE = 0x800uz;
    constexpr auto MATERIAL_HASH_SEARCH_SIZE = 0x7FFuz;
    constexpr auto MATERIAL_GAME_FLAG_MAGIC_PORTAL = 0x20u;
    constexpr auto DEFAULT_MATERIAL_NAME = "$default";
    constexpr auto DEFAULT_MATERIAL_REFERENCE_NAME = ",$default";
    constexpr auto OUTDOOR_IMAGE_NAME = "$outdoor";
    constexpr auto SKY_LIGHTMAP_INDEX = 31u;
    constexpr auto MAX_LIGHTMAP_PAGE_COUNT = 31uz;
    constexpr auto PATHCONNECTIONS_VERSION = 8u;
    // linker_pc uses this exact float literal when converting entity angles to
    // radians. It is pi / 180, but the decompiled value avoids tiny ULP drift.

    [[nodiscard]] const IW3::d3dbsp::File* GetBspForAsset(const std::string& assetName, ISearchPath& searchPath, AssetCreationContext& context)
    {
        const auto& loadResult = context.GetZoneAssetCreationState<IW3::d3dbsp::AssetCreationState>().Load(assetName, searchPath);
        if (loadResult.status == IW3::d3dbsp::LoadStatus::NotFound)
            return nullptr;

        if (loadResult.status == IW3::d3dbsp::LoadStatus::Invalid)
        {
            con::error("Could not load d3dbsp for asset \"{}\": {}", assetName, loadResult.message);
            return nullptr;
        }

        return loadResult.file.get();
    }

    [[nodiscard]] bool BspWasInvalid(const std::string& assetName, ISearchPath& searchPath, AssetCreationContext& context)
    {
        const auto& loadResult = context.GetZoneAssetCreationState<IW3::d3dbsp::AssetCreationState>().Load(assetName, searchPath);
        return loadResult.status == IW3::d3dbsp::LoadStatus::Invalid;
    }

    [[nodiscard]] bool FitsInt(const size_t value)
    {
        return value <= static_cast<size_t>(std::numeric_limits<int>::max());
    }

    [[nodiscard]] bool FitsUnsigned(const size_t value)
    {
        return value <= static_cast<size_t>(std::numeric_limits<unsigned>::max());
    }

    [[nodiscard]] bool FitsUint16(const size_t value)
    {
        return value <= static_cast<size_t>(std::numeric_limits<uint16_t>::max());
    }

    [[nodiscard]] bool FitsInt16(const int value)
    {
        return value >= static_cast<int>(std::numeric_limits<int16_t>::min()) && value <= static_cast<int>(std::numeric_limits<int16_t>::max());
    }

    [[nodiscard]] unsigned HashAssetName(const char* name)
    {
        auto hash = 0u;
        if (!name)
            return hash;

        for (auto* pos = name; *pos; pos++)
            hash = static_cast<unsigned char>(*pos) ^ (33u * hash);

        return hash;
    }

    [[nodiscard]] std::optional<size_t> MaterialHashIndex(std::array<Material*, MATERIAL_USAGE_HASH_SIZE>& materialHashTable, Material* material)
    {
        if (!material || !material->info.name)
            return std::nullopt;

        // linker_pc resolves material usage through Material_GetHashIndex:
        // R_HashAssetName(name) % 0x7ff, then linear probe. Raw-loaded material
        // structs may have info.hashIndex == 0, so recompute the table here.
        const auto* name = material->info.name;
        auto hashIndex = static_cast<size_t>(HashAssetName(name)) % MATERIAL_HASH_SEARCH_SIZE;
        const auto beginHashIndex = hashIndex;
        do
        {
            auto* existingMaterial = materialHashTable[hashIndex];
            if (!existingMaterial)
            {
                materialHashTable[hashIndex] = material;
                return hashIndex;
            }

            if (existingMaterial == material || (existingMaterial->info.name && std::strcmp(existingMaterial->info.name, name) == 0))
                return hashIndex;

            hashIndex = (hashIndex + 1uz) % MATERIAL_HASH_SEARCH_SIZE;
        } while (hashIndex != beginHashIndex);

        return std::nullopt;
    }

    [[nodiscard]] size_t NonSunPrimaryLightCount(const GfxWorld& world)
    {
        if (world.primaryLightCount <= world.sunPrimaryLightIndex + 1u)
            return 0uz;

        return world.primaryLightCount - world.sunPrimaryLightIndex - 1u;
    }

    [[nodiscard]] unsigned char U8(const char value)
    {
        return static_cast<unsigned char>(value);
    }

    [[nodiscard]] PackedUnitVec PackRawBspUnitVec(const float (&value)[3])
    {
        const auto packComponent = [](const float component)
        {
            const auto packed = static_cast<int>(static_cast<double>(component) * 127.0 + 127.5);
            return static_cast<uint8_t>(std::clamp(packed, 0, 255));
        };

        // Raw BSP vertex normals/tangents use the stock linker packer:
        // byte = int(component * 127.0 + 127.5), scale byte = 63.
        // Do not use the generic best-fit PackedUnitVec encoder here; it can
        // choose a different scale byte and will not dump back to linker_pc's
        // canonical world-vertex floats.
        return PackedUnitVec{static_cast<uint32_t>(packComponent(value[0])) | (static_cast<uint32_t>(packComponent(value[1])) << 8u)
                             | (static_cast<uint32_t>(packComponent(value[2])) << 16u) | (63u << 24u)};
    }

    [[nodiscard]] const MaterialTechniqueSet* TechniqueSetForMaterial(const Material* material)
    {
        if (!material || !material->techniqueSet)
            return nullptr;

        return material->techniqueSet->remappedTechniqueSet ? material->techniqueSet->remappedTechniqueSet : material->techniqueSet;
    }

    [[nodiscard]] bool MaterialHasTechnique(const Material* material, const MaterialTechniqueType techniqueType)
    {
        const auto* techniqueSet = TechniqueSetForMaterial(material);
        if (!techniqueSet)
            return false;

        const auto index = static_cast<size_t>(techniqueType);
        if (index >= static_cast<size_t>(TECHNIQUE_COUNT))
            return false;

        return techniqueSet->techniques[index] != nullptr;
    }

    [[nodiscard]] bool MaterialHasWorldLitTechnique(const Material* material)
    {
        // Some linked/OAT material techsets can be referenced or minimally populated
        // even though the material still carries the stock camera region. World decals
        // are still sorted as lit surfaces; sortKey separates them into the decal range.
        return MaterialHasTechnique(material, TECHNIQUE_LIT_BEGIN)
               || (material && (material->cameraRegion == CAMERA_REGION_LIT || material->cameraRegion == CAMERA_REGION_DECAL));
    }

    [[nodiscard]] bool MaterialHasWorldEmissiveTechnique(const Material* material)
    {
        return MaterialHasTechnique(material, TECHNIQUE_EMISSIVE) || (material && material->cameraRegion == CAMERA_REGION_EMISSIVE);
    }

    [[nodiscard]] const MaterialTechnique* MaterialTechniqueForType(const Material* material, const MaterialTechniqueType techniqueType)
    {
        const auto* techniqueSet = TechniqueSetForMaterial(material);
        if (!techniqueSet)
            return nullptr;

        const auto index = static_cast<size_t>(techniqueType);
        if (index >= static_cast<size_t>(TECHNIQUE_COUNT))
            return nullptr;

        return techniqueSet->techniques[index];
    }

    [[nodiscard]] unsigned MaterialPrimarySortKey(const Material* material)
    {
        return material ? static_cast<unsigned>(material->info.sortKey) : 0u;
    }

    [[nodiscard]] unsigned MaterialStandardPrepassSortKey(const Material* material)
    {
        if (!material || !material->techniqueSet)
            return 3u;

        const auto* prepassTechnique = material->techniqueSet->techniques[TECHNIQUE_DEPTH_PREPASS];
        if (prepassTechnique)
            return (material->stateFlags & STATE_FLAG_DECAL) ? 3u : ((prepassTechnique->flags & MTL_TECHFLAG_ZPREPASS) == 0u ? 1u : 0u);

        return material->techniqueSet->techniques[TECHNIQUE_BUILD_FLOAT_Z] ? 2u : 3u;
    }

    [[nodiscard]] const char* TechniquePixelShaderName(const MaterialTechnique* technique)
    {
        if (!technique || !technique->passArray[0].pixelShader || !technique->passArray[0].pixelShader->name)
            return "";

        return technique->passArray[0].pixelShader->name;
    }

    [[nodiscard]] const char* TechniqueVertexShaderName(const MaterialTechnique* technique)
    {
        if (!technique || !technique->passArray[0].vertexShader || !technique->passArray[0].vertexShader->name)
            return "";

        return technique->passArray[0].vertexShader->name;
    }

    [[nodiscard]] int CompareCString(const char* left, const char* right)
    {
        return std::strcmp(left ? left : "", right ? right : "");
    }

    struct PixelLiteralConst
    {
        uint16_t dest;
        float value[4];
    };

    struct PixelConstData
    {
        std::vector<uint16_t> codeConsts;
        std::vector<PixelLiteralConst> literalConsts;
    };

    void InsertPixelLiteralConst(std::vector<PixelLiteralConst>& literalConsts, const uint16_t dest, const float* value)
    {
        if (!value)
            return;

        PixelLiteralConst entry{
            dest, {value[0], value[1], value[2], value[3]}
        };
        auto insertPosition = literalConsts.begin();
        while (insertPosition != literalConsts.end() && insertPosition->dest <= dest)
            ++insertPosition;

        literalConsts.insert(insertPosition, entry);
    }

    [[nodiscard]] const MaterialConstantDef* FindMaterialConstantByHash(const Material& material, const unsigned nameHash)
    {
        for (auto constantIndex = 0u; constantIndex < material.constantCount; constantIndex++)
        {
            const auto& constant = material.constantTable[constantIndex];
            if (constant.nameHash == nameHash)
                return &constant;
        }

        return nullptr;
    }

    [[nodiscard]] PixelConstData PixelConstDataForTechnique(const Material& material, const MaterialTechnique& technique)
    {
        PixelConstData result;
        const auto& pass = technique.passArray[0];
        auto argIndex = static_cast<unsigned>(U8(pass.perPrimArgCount)) + static_cast<unsigned>(U8(pass.perObjArgCount));
        auto remainingArgs = static_cast<unsigned>(U8(pass.stableArgCount));

        while (remainingArgs > 0u && pass.args[argIndex].type < MTL_ARG_CODE_PIXEL_CONST)
        {
            argIndex++;
            remainingArgs--;
        }

        while (remainingArgs > 0u && pass.args[argIndex].type == MTL_ARG_CODE_PIXEL_CONST)
        {
            result.codeConsts.emplace_back(pass.args[argIndex].u.codeConst.index);
            argIndex++;
            remainingArgs--;
        }

        while (remainingArgs > 0u && pass.args[argIndex].type < MTL_ARG_MATERIAL_PIXEL_CONST)
        {
            argIndex++;
            remainingArgs--;
        }

        while (remainingArgs > 0u && pass.args[argIndex].type == MTL_ARG_MATERIAL_PIXEL_CONST)
        {
            const auto* constant = FindMaterialConstantByHash(material, pass.args[argIndex].u.nameHash);
            if (constant)
                InsertPixelLiteralConst(result.literalConsts, pass.args[argIndex].dest, constant->literal.v);

            argIndex++;
            remainingArgs--;
        }

        while (remainingArgs > 0u && pass.args[argIndex].type == MTL_ARG_LITERAL_PIXEL_CONST)
        {
            if (pass.args[argIndex].u.literalConst)
                InsertPixelLiteralConst(result.literalConsts, pass.args[argIndex].dest, *pass.args[argIndex].u.literalConst);

            argIndex++;
            remainingArgs--;
        }

        return result;
    }

    [[nodiscard]] int
        ComparePixelConsts(const Material& left, const MaterialTechnique& leftTechnique, const Material& right, const MaterialTechnique& rightTechnique)
    {
        // linker_pc uses pixel constant ordering as a material sort tie-breaker.
        // This affects world surface order for materials that otherwise share the
        // same sort key, prepass, shaders, and techset.
        const auto leftConsts = PixelConstDataForTechnique(left, leftTechnique);
        const auto rightConsts = PixelConstDataForTechnique(right, rightTechnique);

        if (leftConsts.codeConsts.size() != rightConsts.codeConsts.size())
            return static_cast<int>(leftConsts.codeConsts.size()) - static_cast<int>(rightConsts.codeConsts.size());

        for (auto constIndex = 0uz; constIndex < leftConsts.codeConsts.size(); constIndex++)
        {
            if (leftConsts.codeConsts[constIndex] != rightConsts.codeConsts[constIndex])
                return static_cast<int>(leftConsts.codeConsts[constIndex]) - static_cast<int>(rightConsts.codeConsts[constIndex]);
        }

        if (leftConsts.literalConsts.size() != rightConsts.literalConsts.size())
            return static_cast<int>(leftConsts.literalConsts.size()) - static_cast<int>(rightConsts.literalConsts.size());

        for (auto constIndex = 0uz; constIndex < leftConsts.literalConsts.size(); constIndex++)
        {
            const auto& leftConst = leftConsts.literalConsts[constIndex];
            const auto& rightConst = rightConsts.literalConsts[constIndex];
            if (leftConst.dest != rightConst.dest)
                return static_cast<int>(leftConst.dest) - static_cast<int>(rightConst.dest);

            for (auto componentIndex = 0uz; componentIndex < 4uz; componentIndex++)
            {
                if (rightConst.value[componentIndex] > leftConst.value[componentIndex])
                    return -1;
                if (rightConst.value[componentIndex] < leftConst.value[componentIndex])
                    return 1;
            }
        }

        return 0;
    }

    [[nodiscard]] int CompareWorldMaterialsForSort(const Material* left, const Material* right)
    {
        if (left == right)
            return 0;
        if (!left)
            return 1;
        if (!right)
            return -1;

        const auto* leftLit = MaterialTechniqueForType(left, TECHNIQUE_LIT_BEGIN);
        const auto* rightLit = MaterialTechniqueForType(right, TECHNIQUE_LIT_BEGIN);
        const auto leftHasLit = MaterialHasWorldLitTechnique(left);
        const auto rightHasLit = MaterialHasWorldLitTechnique(right);
        if (leftHasLit != rightHasLit)
            return rightHasLit - leftHasLit;

        const auto leftHasLightmap = (left->info.gameFlags & MTL_GAMEFLAG_2) != 0u;
        const auto rightHasLightmap = (right->info.gameFlags & MTL_GAMEFLAG_2) != 0u;
        const auto* leftEmissive = MaterialTechniqueForType(left, TECHNIQUE_EMISSIVE);
        const auto* rightEmissive = MaterialTechniqueForType(right, TECHNIQUE_EMISSIVE);
        const auto leftHasEmissive = MaterialHasWorldEmissiveTechnique(left);
        const auto rightHasEmissive = MaterialHasWorldEmissiveTechnique(right);

        if (leftHasLit)
        {
            if (left->info.sortKey != right->info.sortKey)
                return static_cast<int>(left->info.sortKey) - static_cast<int>(right->info.sortKey);
            if (leftHasLightmap != rightHasLightmap)
                return rightHasLightmap - leftHasLightmap;
        }
        else
        {
            if (leftHasEmissive != rightHasEmissive)
                return rightHasEmissive - leftHasEmissive;
            if (left->info.sortKey != right->info.sortKey)
                return static_cast<int>(left->info.sortKey) - static_cast<int>(right->info.sortKey);
        }

        const auto leftPrepass = MaterialStandardPrepassSortKey(left);
        const auto rightPrepass = MaterialStandardPrepassSortKey(right);
        if (leftPrepass != rightPrepass)
            return static_cast<int>(leftPrepass) - static_cast<int>(rightPrepass);

        const auto leftWritesDepth = (left->stateFlags & STATE_FLAG_WRITES_DEPTH) != 0u;
        const auto rightWritesDepth = (right->stateFlags & STATE_FLAG_WRITES_DEPTH) != 0u;
        if (leftWritesDepth != rightWritesDepth)
            return rightWritesDepth - leftWritesDepth;

        if (leftHasLit && leftLit && rightLit)
        {
            if (const auto shaderComparison = CompareCString(TechniquePixelShaderName(leftLit), TechniquePixelShaderName(rightLit)))
                return shaderComparison;
            if (leftWritesDepth)
            {
                if (const auto constComparison = ComparePixelConsts(*left, *leftLit, *right, *rightLit))
                    return constComparison;
            }
            if (const auto shaderComparison = CompareCString(TechniqueVertexShaderName(leftLit), TechniqueVertexShaderName(rightLit)))
                return shaderComparison;
        }
        else if (leftHasEmissive && leftEmissive && rightEmissive)
        {
            if (const auto shaderComparison = CompareCString(TechniquePixelShaderName(leftEmissive), TechniquePixelShaderName(rightEmissive)))
                return shaderComparison;
            if (const auto constComparison = ComparePixelConsts(*left, *leftEmissive, *right, *rightEmissive))
                return constComparison;
            if (const auto shaderComparison = CompareCString(TechniqueVertexShaderName(leftEmissive), TechniqueVertexShaderName(rightEmissive)))
                return shaderComparison;
        }

        const auto* leftTechniqueSet = TechniqueSetForMaterial(left);
        const auto* rightTechniqueSet = TechniqueSetForMaterial(right);
        if (const auto techniqueSetComparison =
                CompareCString(leftTechniqueSet ? leftTechniqueSet->name : nullptr, rightTechniqueSet ? rightTechniqueSet->name : nullptr))
            return techniqueSetComparison;

        return CompareCString(left->info.name, right->info.name);
    }

    void AssignWorldMaterialDrawSurfSortKeys(const std::vector<XAssetInfo<Material>*>& materialDependencies)
    {
        // The stock linker runs Material_SortInternal before sorting BSP surfaces.
        // Recompute the drawSurf keys for the world materials locally so the raw
        // triangle lumps dump in linker_pc's canonical order.
        std::vector<Material*> materials;
        std::unordered_set<Material*> seenMaterials;
        materials.reserve(materialDependencies.size());

        for (auto* dependency : materialDependencies)
        {
            auto* material = dependency ? dependency->Asset() : nullptr;
            if (!material || seenMaterials.contains(material))
                continue;

            seenMaterials.emplace(material);
            materials.emplace_back(material);
        }

        if (std::ranges::all_of(materials,
                                [](const Material* material)
                                {
                                    return material->info.drawSurf.packed != 0u;
                                }))
            return;

        std::sort(materials.begin(),
                  materials.end(),
                  [](const Material* left, const Material* right)
                  {
                      return CompareWorldMaterialsForSort(left, right) < 0;
                  });

        for (auto sortedIndex = 0uz; sortedIndex < materials.size(); sortedIndex++)
        {
            auto* material = materials[sortedIndex];
            material->info.drawSurf.packed = 0u;
            material->info.drawSurf.fields.primarySortKey = MaterialPrimarySortKey(material);
            material->info.drawSurf.fields.prepass = MaterialStandardPrepassSortKey(material);
            material->info.drawSurf.fields.customIndex = (material->info.gameFlags & MTL_GAMEFLAG_CASTS_SHADOW) != 0u;
            material->info.drawSurf.fields.materialSortedIndex = sortedIndex;
        }
    }

    [[nodiscard]] unsigned char SamplerStateByte(const MaterialTextureDefSamplerState& samplerState)
    {
        return static_cast<unsigned char>((samplerState.filter & SAMPLER_FILTER_MASK) | ((samplerState.mipMap & SAMPLER_MIPMAP_COUNT) << SAMPLER_MIPMAP_SHIFT)
                                          | (samplerState.clampU ? SAMPLER_CLAMP_U : 0) | (samplerState.clampV ? SAMPLER_CLAMP_V : 0)
                                          | (samplerState.clampW ? SAMPLER_CLAMP_W : 0));
    }

    [[nodiscard]] BspLoadResult
        ValidateRecordLump(const IW3::d3dbsp::File& bsp, const IW3::d3dbsp::Lump* lump, const IW3::d3dbsp::LumpType type, const size_t recordSize)
    {
        if (!lump)
            return std::unexpected(std::format("missing lump {}", std::to_underlying(type)));

        if (recordSize == 0uz || lump->data.size() % recordSize != 0uz)
            return std::unexpected(std::format("{} lump {} has funny size {}", bsp.m_file_name, std::to_underlying(type), lump->data.size()));

        return {};
    }

    [[nodiscard]] size_t RecordCount(const IW3::d3dbsp::Lump& lump, const size_t recordSize)
    {
        return recordSize > 0uz ? lump.data.size() / recordSize : 0uz;
    }

    [[nodiscard]] BspLoadValue<const IW3::d3dbsp::Lump*>
        RequiredRecordLump(const IW3::d3dbsp::File& bsp, const IW3::d3dbsp::LumpType type, const size_t recordSize)
    {
        const auto* lump = bsp.GetLump(type);
        if (auto result = ValidateRecordLump(bsp, lump, type, recordSize); !result)
            return std::unexpected(std::move(result.error()));

        return lump;
    }

    template<typename T> T* AllocZeroed(MemoryManager& memory, const size_t count = 1uz)
    {
        auto* result = memory.Alloc<T>(count);
        if (result && count > 0uz)
            std::memset(result, 0, sizeof(T) * count);

        return result;
    }

    template<typename T> T* AllocCopy(MemoryManager& memory, const std::vector<std::byte>& data)
    {
        if (data.empty())
            return nullptr;

        auto* result = memory.Alloc<T>(data.size() / sizeof(T));
        std::memcpy(result, data.data(), data.size());
        return result;
    }

    template<typename T> void FillArray(T* data, const size_t count, const unsigned char value)
    {
        if (data && count > 0uz)
            std::memset(data, value, sizeof(T) * count);
    }

    template<typename T> void CopyUnaligned(const std::byte* source, T& destination)
    {
        std::memcpy(&destination, source, sizeof(T));
    }

    template<typename T> [[nodiscard]] T ReadUnaligned(const std::byte* source)
    {
        T result;
        std::memcpy(&result, source, sizeof(T));
        return result;
    }

    void CopyFloat3(const std::byte* source, float (&destination)[3])
    {
        std::memcpy(destination, source, sizeof(destination));
    }

    [[nodiscard]] char ReadRawByte(const std::byte* source, const size_t offset)
    {
        return static_cast<char>(std::to_integer<unsigned char>(source[offset]));
    }

    [[nodiscard]] uint32_t ReadU32(const std::byte* source, const size_t offset = 0uz)
    {
        return ReadUnaligned<uint32_t>(source + offset);
    }

    [[nodiscard]] int32_t ReadI32(const std::byte* source, const size_t offset = 0uz)
    {
        return ReadUnaligned<int32_t>(source + offset);
    }

    [[nodiscard]] uint16_t ReadU16(const std::byte* source, const size_t offset = 0uz)
    {
        return ReadUnaligned<uint16_t>(source + offset);
    }

    [[nodiscard]] float ReadFloat(const std::byte* source, const size_t offset = 0uz)
    {
        return ReadUnaligned<float>(source + offset);
    }

    [[nodiscard]] std::optional<float> ParseFloat(std::string_view value)
    {
        std::string temp(value);
        char* end = nullptr;
        const auto result = std::strtof(temp.c_str(), &end);
        if (end == temp.c_str())
            return std::nullopt;

        return result;
    }

    [[nodiscard]] int ParseInt(std::string_view value, const int fallback = 0)
    {
        std::string temp(value);
        char* end = nullptr;
        const auto result = std::strtol(temp.c_str(), &end, 10);
        if (end == temp.c_str())
            return fallback;

        return static_cast<int>(result);
    }

    template<size_t N> [[nodiscard]] std::optional<std::array<float, N>> ParseFloats(std::string_view value)
    {
        std::array<float, N> result{};
        std::string temp(value);
        const char* cursor = temp.c_str();

        for (auto i = 0uz; i < result.size(); i++)
        {
            while (*cursor && std::isspace(static_cast<unsigned char>(*cursor)))
                cursor++;

            char* end = nullptr;
            result[i] = std::strtof(cursor, &end);
            if (end == cursor)
                return std::nullopt;

            cursor = end;
        }

        return result;
    }

    [[nodiscard]] std::optional<std::array<float, 3>> ParseFloat3(const std::string_view value)
    {
        return ParseFloats<3>(value);
    }

    [[nodiscard]] std::optional<std::array<float, 3>> ParseLinkerFloat3(std::string_view value)
    {
        if (value.empty())
            return std::nullopt;

        std::array<float, 3> result{};
        std::string temp(value);
        if (std::sscanf(temp.c_str(), "%f %f %f", &result[0], &result[1], &result[2]) != 3)
            return std::nullopt;

        return result;
    }

    [[nodiscard]] std::string RawString(const std::byte* data, const size_t maxLength)
    {
        auto length = 0uz;
        while (length < maxLength && data[length] != std::byte{})
            length++;

        return std::string(reinterpret_cast<const char*>(data), length);
    }

    [[nodiscard]] std::string RawMaterialName(const std::byte* record)
    {
        return RawString(record, 64uz);
    }

    [[nodiscard]] bool HasPathSeparator(const std::string_view value)
    {
        return value.find('/') != std::string_view::npos || value.find('\\') != std::string_view::npos;
    }

    [[nodiscard]] std::string BspBaseName(std::string_view assetName)
    {
        const auto lastSlash = assetName.find_last_of("/\\");
        auto baseName = lastSlash == std::string_view::npos ? assetName : assetName.substr(lastSlash + 1uz);

        constexpr std::string_view BSP_EXTENSION = ".d3dbsp";
        if (baseName.size() >= BSP_EXTENSION.size() && baseName.substr(baseName.size() - BSP_EXTENSION.size()) == BSP_EXTENSION)
            baseName.remove_suffix(BSP_EXTENSION.size());

        return std::string(baseName);
    }

    void CrossProduct(const float (&left)[3], const float (&right)[3], float (&out)[3])
    {
        out[0] = left[1] * right[2] - left[2] * right[1];
        out[1] = left[2] * right[0] - left[0] * right[2];
        out[2] = left[0] * right[1] - left[1] * right[0];
    }

    [[nodiscard]] float DotProduct(const float (&left)[3], const float (&right)[3])
    {
        return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
    }

    [[nodiscard]] float LengthSquared(const float (&value)[3])
    {
        return DotProduct(value, value);
    }

    void Normalize(float (&value)[3])
    {
        const auto lengthSq = LengthSquared(value);
        if (lengthSq <= 0.0f)
            return;

        const auto invLength = 1.0f / std::sqrt(lengthSq);
        for (auto axis = 0uz; axis < 3uz; axis++)
            value[axis] *= invLength;
    }

    [[nodiscard]] uint8_t ClampToByte(const int value)
    {
        return static_cast<uint8_t>(std::clamp(value, 0, 255));
    }

    [[nodiscard]] uint32_t PackRgba(const uint8_t r, const uint8_t g, const uint8_t b, const uint8_t a)
    {
        return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8u) | (static_cast<uint32_t>(b) << 16u) | (static_cast<uint32_t>(a) << 24u);
    }

    [[nodiscard]] std::optional<uint8_t> ParseHexByte(const std::string_view value, const size_t offset)
    {
        if (offset + 2uz > value.size())
            return std::nullopt;

        const auto hexValue = [](const char c) -> int
        {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')
                return c - 'A' + 10;
            return -1;
        };

        const auto high = hexValue(value[offset]);
        const auto low = hexValue(value[offset + 1uz]);
        if (high < 0 || low < 0)
            return std::nullopt;

        return static_cast<uint8_t>((high << 4) | low);
    }

    [[nodiscard]] std::string GeneratedImageName(const std::string& assetName, const std::string_view kind, const size_t index)
    {
        return std::format("{}_{}_{}", assetName, kind, index);
    }

    [[nodiscard]] GfxImageLoadDef* CreateLoadDef(MemoryManager& memory,
                                                 const uint16_t width,
                                                 const uint16_t height,
                                                 const uint16_t depth,
                                                 const int format,
                                                 const char flags,
                                                 const std::byte* data,
                                                 const size_t dataSize)
    {
        auto* loadDef = static_cast<GfxImageLoadDef*>(memory.AllocRaw(offsetof(GfxImageLoadDef, data) + dataSize));
        loadDef->levelCount = (flags & image::iwi6::IMG_FLAG_NOMIPMAPS) != 0 ? 1 : 0;
        loadDef->flags = flags;
        loadDef->dimensions[0] = width;
        loadDef->dimensions[1] = height;
        loadDef->dimensions[2] = depth;
        loadDef->format = format;
        loadDef->resourceSize = static_cast<unsigned>(dataSize);
        if (data && dataSize > 0uz)
            std::memcpy(loadDef->data, data, dataSize);

        return loadDef;
    }

    [[nodiscard]] GfxImage* CreateGeneratedImage(MemoryManager& memory,
                                                 const std::string& name,
                                                 const MapType mapType,
                                                 const TextureSemantic semantic,
                                                 const ImageCategory category,
                                                 const uint16_t width,
                                                 const uint16_t height,
                                                 const uint16_t depth,
                                                 const int format,
                                                 const char loadFlags,
                                                 const std::byte* data,
                                                 const size_t dataSize)
    {
        auto* image = AllocZeroed<GfxImage>(memory);
        image->name = memory.Dup(name.c_str());
        image->mapType = mapType;
        image->semantic = static_cast<char>(semantic);
        image->category = static_cast<char>(category);
        image->width = width;
        image->height = height;
        image->depth = depth;
        image->delayLoadPixels = true;
        image->cardMemory.platform[0] = static_cast<int>(dataSize);
        image->cardMemory.platform[1] = static_cast<int>(dataSize);
        image->texture.loadDef = CreateLoadDef(memory, width, height, depth, format, loadFlags, data, dataSize);
        return image;
    }

    struct EntityBlock
    {
        std::string text;
        std::string classname;
        std::unordered_map<std::string, std::string> fields;
    };

    struct RawLightPixel
    {
        uint8_t r = 0u;
        uint8_t g = 0u;
        uint8_t b = 0u;
        uint8_t a = 255u;
    };

    [[nodiscard]] float CosOfSumOfArcCos(const float cos0, const float cos1)
    {
        return cos0 * cos1 - std::sqrt((1.0f - cos0 * cos0) * (1.0f - cos1 * cos1));
    }

    void ParsePrimaryLightRecord(const std::byte* record, ComPrimaryLight& light, MemoryManager& memory)
    {
        light = {};
        light.type = ReadRawByte(record, RAW_LIGHT_TYPE_OFFSET);
        light.canUseShadowMap = ReadRawByte(record, RAW_LIGHT_CAN_USE_SHADOW_MAP_OFFSET);
        light.exponent = static_cast<char>(ReadI32(record, RAW_LIGHT_EXPONENT_OFFSET));
        light.unused = 0;

        CopyFloat3(record + RAW_LIGHT_COLOR_OFFSET, light.color);
        CopyFloat3(record + RAW_LIGHT_DIR_OFFSET, light.dir);
        CopyFloat3(record + RAW_LIGHT_ORIGIN_OFFSET, light.origin);
        CopyUnaligned(record + RAW_LIGHT_RADIUS_OFFSET, light.radius);
        CopyUnaligned(record + RAW_LIGHT_COS_HALF_FOV_OUTER_OFFSET, light.cosHalfFovOuter);
        CopyUnaligned(record + RAW_LIGHT_COS_HALF_FOV_INNER_OFFSET, light.cosHalfFovInner);
        CopyUnaligned(record + RAW_LIGHT_ROTATION_LIMIT_OFFSET, light.rotationLimit);
        CopyUnaligned(record + RAW_LIGHT_TRANSLATION_LIMIT_OFFSET, light.translationLimit);

        // IW3 v22 stores a DiskPrimaryLight. The linker normalises this into a
        // runtime ComPrimaryLight, including inner-FOV correction and derived
        // expanded FOV for spot/omni lights.
        if (light.type >= 2)
        {
            const auto defName = RawString(record + RAW_LIGHT_DEF_NAME_OFFSET, RAW_LIGHT_DEF_NAME_SIZE);
            light.defName = defName.empty() ? nullptr : memory.Dup(defName.c_str());

            if (light.cosHalfFovOuter >= light.cosHalfFovInner)
                light.cosHalfFovInner = light.cosHalfFovOuter * 0.75f + 0.25f;

            if (light.rotationLimit == 1.0f)
                light.cosHalfFovExpanded = light.cosHalfFovOuter;
            else if (-light.cosHalfFovOuter < light.rotationLimit)
                light.cosHalfFovExpanded = CosOfSumOfArcCos(light.cosHalfFovOuter, light.rotationLimit);
            else
                light.cosHalfFovExpanded = -1.0f;
        }
        else
        {
            light.defName = nullptr;
            light.cosHalfFovExpanded = light.cosHalfFovOuter;
        }
    }

    [[nodiscard]] std::string LowercaseAscii(std::string value)
    {
        for (auto& c : value)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        return value;
    }

    [[nodiscard]] std::string AssetNameWithoutReferencePrefix(const std::string_view assetName)
    {
        if (!assetName.empty() && assetName.front() == ',')
            return std::string(assetName.substr(1));

        return std::string(assetName);
    }

    [[nodiscard]] uint8_t ReadUnsignedChannel(const uint64_t pixel, const unsigned offset, const unsigned size, const uint8_t fallback)
    {
        if (size == 0u)
            return fallback;

        const auto maxValue = (1ull << size) - 1ull;
        const auto value = (pixel >> offset) & maxValue;
        if (size == 8u)
            return static_cast<uint8_t>(value);

        return static_cast<uint8_t>((value * 255ull + maxValue / 2ull) / maxValue);
    }

    [[nodiscard]] RawLightPixel ReadRawLightPixel(const uint8_t* buffer, const image::ImageFormatUnsigned& format, const size_t pixelIndex)
    {
        const auto bytesPerPixel = format.m_bits_per_pixel / 8u;

        uint64_t pixel = 0u;
        for (auto byteIndex = 0u; byteIndex < bytesPerPixel; byteIndex++)
            pixel |= static_cast<uint64_t>(buffer[pixelIndex * bytesPerPixel + byteIndex]) << (byteIndex * 8u);

        RawLightPixel result{};
        result.r = ReadUnsignedChannel(pixel, format.m_r_offset, format.m_r_size, 0u);
        result.g = format.HasG() ? ReadUnsignedChannel(pixel, format.m_g_offset, format.m_g_size, 0u) : result.r;
        result.b = format.HasB() ? ReadUnsignedChannel(pixel, format.m_b_offset, format.m_b_size, 0u) : result.r;
        result.a = ReadUnsignedChannel(pixel, format.m_a_offset, format.m_a_size, 255u);
        return result;
    }

    [[nodiscard]] bool LoadStockLightDefAttenuationPixels(const std::string& imageName, std::vector<RawLightPixel>& pixels)
    {
        if (LowercaseAscii(imageName) != "falloff_linear")
            return false;

        // Stock CoD4 light_point_linear references falloff_linear. Some build
        // setups resolve the lightdef as a referenced asset without exposing the
        // IWI to OAT's search path, so keep the exact stock 32x1 L8 top mip here
        // as a narrow fallback. linker_pc samples this and writes the falloff
        // strip into the generated secondary lightmap atlas.
        constexpr std::array<uint8_t, 32> FALLBACK_FALLOFF_LINEAR{
            255u, 255u, 255u, 254u, 250u, 244u, 235u, 225u, 215u, 205u, 195u, 186u, 175u, 167u, 155u, 146u,
            136u, 126u, 117u, 108u, 98u,  87u,  78u,  66u,  58u,  49u,  39u,  28u,  19u,  10u,  4u,   0u,
        };

        pixels.clear();
        pixels.reserve(FALLBACK_FALLOFF_LINEAR.size());
        for (const auto value : FALLBACK_FALLOFF_LINEAR)
        {
            pixels.emplace_back(RawLightPixel{
                .r = value,
                .g = value,
                .b = value,
                .a = 255u,
            });
        }

        return true;
    }

    [[nodiscard]] BspLoadValue<std::vector<RawLightPixel>> LoadLightDefAttenuationPixels(const GfxLightDef& lightDef, ISearchPath& searchPath)
    {
        const auto* image = lightDef.attenuation.image;
        if (!image || !image->name)
            return std::unexpected(std::format("light def \"{}\" has no attenuation image", lightDef.name ? lightDef.name : ""));

        const auto imageName = AssetNameWithoutReferencePrefix(image->name);
        const auto file = searchPath.Open(image::GetFileNameForAsset(imageName, ".iwi"));
        if (!file.IsOpen())
        {
            std::vector<RawLightPixel> pixels;
            if (LoadStockLightDefAttenuationPixels(imageName, pixels))
                return pixels;

            return std::unexpected(std::format("missing attenuation image \"{}\" for light def \"{}\"", imageName, lightDef.name ? lightDef.name : ""));
        }

        auto loadResult = image::LoadIwi(*file.m_stream);
        if (!loadResult || !loadResult->m_texture)
            return std::unexpected(std::format("could not load attenuation image \"{}\" for light def \"{}\"", imageName, lightDef.name ? lightDef.name : ""));

        const auto& texture = *loadResult->m_texture;
        if (texture.GetTextureType() != image::TextureType::T_2D)
            return std::unexpected(
                std::format("attenuation image \"{}\" for light def \"{}\" is not a 2D image", imageName, lightDef.name ? lightDef.name : ""));

        const auto* format = texture.GetFormat();
        if (!format || format->GetType() != image::ImageFormatType::UNSIGNED)
            return std::unexpected(
                std::format("attenuation image \"{}\" for light def \"{}\" has unsupported format", imageName, lightDef.name ? lightDef.name : ""));

        const auto* unsignedFormat = dynamic_cast<const image::ImageFormatUnsigned*>(format);
        if (!unsignedFormat || unsignedFormat->m_bits_per_pixel == 0u || unsignedFormat->m_bits_per_pixel % 8u != 0u || unsignedFormat->m_bits_per_pixel > 64u)
            return std::unexpected(
                std::format("attenuation image \"{}\" for light def \"{}\" has unsupported pixel size", imageName, lightDef.name ? lightDef.name : ""));

        const auto* buffer = texture.GetBufferForMipLevel(0);
        if (!buffer)
            return std::unexpected(std::format("attenuation image \"{}\" for light def \"{}\" has no pixels", imageName, lightDef.name ? lightDef.name : ""));

        std::vector<RawLightPixel> pixels;
        pixels.clear();
        pixels.reserve(texture.GetWidth());
        for (auto x = 0u; x < texture.GetWidth(); x++)
            pixels.emplace_back(ReadRawLightPixel(buffer, *unsignedFormat, x));

        return pixels;
    }

    void WriteSecondaryLightmapPixel(std::vector<std::byte>& out, const size_t pixelOffset, const RawLightPixel& pixel)
    {
        const auto byteOffset = pixelOffset * LIGHTMAP_SECONDARY_PIXEL_SIZE;
        out[byteOffset + 0uz] = static_cast<std::byte>(pixel.b);
        out[byteOffset + 1uz] = static_cast<std::byte>(pixel.g);
        out[byteOffset + 2uz] = static_cast<std::byte>(pixel.r);
        out[byteOffset + 3uz] = static_cast<std::byte>(pixel.a);
    }

    [[nodiscard]] RawLightPixel LerpLightPixel(const RawLightPixel& current, const RawLightPixel& next, const unsigned zoom, const unsigned lerp)
    {
        const auto scale = 2u * zoom;
        const auto currentScale = scale - lerp;

        const auto lerpChannel = [zoom, lerp, currentScale, scale](const uint8_t currentChannel, const uint8_t nextChannel)
        {
            return static_cast<uint8_t>((zoom + lerp * static_cast<unsigned>(nextChannel) + currentScale * static_cast<unsigned>(currentChannel)) / scale);
        };

        return RawLightPixel{
            .r = lerpChannel(current.r, next.r),
            .g = lerpChannel(current.g, next.g),
            .b = lerpChannel(current.b, next.b),
            .a = lerpChannel(current.a, next.a),
        };
    }

    [[nodiscard]] std::vector<std::string> QuotedEntityTokens(const std::string& block)
    {
        std::vector<std::string> tokens;
        for (auto i = 0uz; i < block.size(); i++)
        {
            if (block[i] != '"')
                continue;

            std::string token;
            bool escape = false;
            for (++i; i < block.size(); i++)
            {
                const auto c = block[i];
                if (escape)
                {
                    token.push_back(c);
                    escape = false;
                }
                else if (c == '\\')
                {
                    escape = true;
                }
                else if (c == '"')
                {
                    break;
                }
                else
                {
                    token.push_back(c);
                }
            }

            tokens.emplace_back(std::move(token));
        }

        return tokens;
    }

    [[nodiscard]] std::unordered_map<std::string, std::string> QuotedEntityFields(const std::string& block)
    {
        const auto tokens = QuotedEntityTokens(block);
        std::unordered_map<std::string, std::string> fields;
        fields.reserve(tokens.size() / 2uz);

        for (auto i = 0uz; i + 1uz < tokens.size(); i += 2uz)
            fields.emplace(tokens[i], tokens[i + 1uz]);

        return fields;
    }

    [[nodiscard]] std::string_view EntityField(const EntityBlock& block, const std::string& key)
    {
        const auto existingField = block.fields.find(key);
        if (existingField != block.fields.end())
            return existingField->second;

        // linker_pc treats entity keys case-insensitively. Preserve the
        // original field map so duplicate-key behavior is unchanged, but allow
        // stock mixed-case keys such as "modelSCALE" to satisfy normal lookups.
        for (const auto& [fieldKey, fieldValue] : block.fields)
        {
            if (fieldKey.size() != key.size())
                continue;

            auto matches = true;
            for (auto i = 0uz; i < key.size(); i++)
            {
                if (std::tolower(static_cast<unsigned char>(fieldKey[i])) != std::tolower(static_cast<unsigned char>(key[i])))
                {
                    matches = false;
                    break;
                }
            }

            if (matches)
                return fieldValue;
        }

        return {};
    }

    [[nodiscard]] std::expected<std::vector<EntityBlock>, std::string> ParseEntityBlocks(const std::vector<std::byte>& lump)
    {
        auto textLen = lump.size();
        while (textLen > 0uz && lump[textLen - 1uz] == std::byte{})
            textLen--;

        const std::string text(reinterpret_cast<const char*>(lump.data()), textLen);
        std::vector<EntityBlock> blocks;
        auto offset = 0uz;

        while (offset < text.size())
        {
            while (offset < text.size() && text[offset] != '{')
            {
                if (!std::isspace(static_cast<unsigned char>(text[offset])))
                    return std::unexpected("unexpected non-whitespace before entity block");
                offset++;
            }

            if (offset >= text.size())
                break;

            const auto blockStart = offset;
            auto depth = 1;
            auto inQuote = false;
            auto escape = false;

            for (++offset; offset < text.size(); offset++)
            {
                const auto c = text[offset];
                if (inQuote)
                {
                    if (escape)
                        escape = false;
                    else if (c == '\\')
                        escape = true;
                    else if (c == '"')
                        inQuote = false;
                }
                else
                {
                    if (c == '"')
                        inQuote = true;
                    else if (c == '{')
                        depth++;
                    else if (c == '}')
                    {
                        depth--;
                        if (depth == 0)
                        {
                            offset++;
                            if (offset < text.size() && text[offset] == '\r')
                                offset++;
                            if (offset < text.size() && text[offset] == '\n')
                                offset++;

                            EntityBlock block;
                            block.text = text.substr(blockStart, offset - blockStart);
                            block.fields = QuotedEntityFields(block.text);
                            block.classname = std::string(EntityField(block, "classname"));
                            blocks.emplace_back(std::move(block));
                            break;
                        }
                    }
                }
            }

            if (depth != 0)
                return std::unexpected("unterminated entity block");
        }

        return blocks;
    }

    [[nodiscard]] bool IsLinkerConsumedMapEntity(const EntityBlock& block)
    {
        // linker_pc removes these editor/compiler entities from runtime
        // MapEnts while building the corresponding static model, dynamic
        // entity, reflection probe, prefab, or helper data.
        if (block.classname == "misc_model" || block.classname == "misc_prefab" || block.classname == "dyn_brushmodel" || block.classname == "dyn_model"
            || block.classname == "reflection_probe" || block.classname == "info_null" || block.classname == "func_group")
        {
            return true;
        }

        // linker_pc keeps primary-light entities only when the entity was tagged
        // with a generated pl# key. Uncompiled light entities are consumed by the
        // primary-light path and are not retained in runtime MapEnts.
        if (block.classname == "light" && EntityField(block, "pl#").empty())
            return true;

        return false;
    }

    [[nodiscard]] std::vector<std::byte> CompileMapEntsEntityString(const std::vector<EntityBlock>& blocks)
    {
        std::string out;
        for (const auto& block : blocks)
        {
            if (IsLinkerConsumedMapEntity(block))
                continue;

            out += block.text;
        }

        if (out.size() >= 2uz && out[out.size() - 2uz] == '\r' && out[out.size() - 1uz] == '\n')
            out.resize(out.size() - 2uz);
        else if (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
            out.pop_back();

        std::vector<std::byte> result;
        result.reserve(out.size() + 1uz);
        const auto* outBytes = reinterpret_cast<const std::byte*>(out.data());
        result.insert(result.end(), outBytes, outBytes + out.size());
        result.emplace_back(std::byte{});
        return result;
    }

    [[nodiscard]] bool IsMiscModel(const EntityBlock& block)
    {
        return block.classname == "misc_model";
    }

    [[nodiscard]] bool IsDynModel(const EntityBlock& block)
    {
        return block.classname == "dyn_model";
    }

    void LoadScriptModels(const IW3::d3dbsp::File& bsp, AssetCreationContext& context)
    {
        const auto* entityLump = bsp.GetLump(LUMP_ENTITIES);
        if (!entityLump)
            return;

        const auto entityBlocks = ParseEntityBlocks(entityLump->data);
        if (!entityBlocks)
            return;

        for (const auto& block : *entityBlocks)
        {
            if (!utils::StringEqualsIgnoreCase(block.classname, "script_model"))
                continue;

            auto modelName = std::string(EntityField(block, "model"));
            if (modelName.empty())
                continue;

            if (modelName.size() > 7u && utils::StringEqualsIgnoreCase(std::string_view(modelName).substr(0, 6), "xmodel")
                && (modelName[6] == '/' || modelName[6] == '\\'))
                modelName.erase(0, 7);

            context.LoadUnreferencedAsset<AssetXModel>(modelName);
        }
    }

    [[nodiscard]] DynEntityType DynEntityTypeFromString(const std::string_view value)
    {
        if (value.empty() || value == "clutter")
            return DYNENT_TYPE_CLUTTER;

        if (value == "destruct")
            return DYNENT_TYPE_DESTRUCT;

        return DYNENT_TYPE_INVALID;
    }

    [[nodiscard]] float StaticModelScale(const EntityBlock& block)
    {
        const auto scaleValue = EntityField(block, "modelscale");
        if (scaleValue.empty())
            return 1.0f;

        // linker_pc parses misc_model modelscale with atof, not sscanf/strtof.
        const std::string temp(scaleValue);
        const auto parsedScale = static_cast<float>(std::atof(temp.c_str()));
        if (parsedScale <= std::numeric_limits<float>::epsilon())
            return 1.0f;

        return parsedScale;
    }

    void TransformStaticModelPoint(
        const float (&axis)[3][3], const std::array<float, 3>& origin, const float scale, const float x, const float y, const float z, float (&out)[3])
    {
        for (auto component = 0uz; component < 3uz; component++)
            out[component] = origin[component] + scale * (axis[0][component] * x + axis[1][component] * y + axis[2][component] * z);
    }

    [[nodiscard]] const XModel* StaticModelGeometry(const XModel* model)
    {
        if (!model || !model->name || model->name[0] != ',')
            return model;

        const auto* pools = GameGlobalAssetPools::GetGlobalPoolsForGame(GameId::IW3);
        const auto* info = pools ? pools->GetAsset<AssetXModel>(model->name + 1) : nullptr;
        return info && info->Asset() ? info->Asset() : model;
    }

    void ClipAnglesToAxis(const std::array<float, 3>& angles, float (&axis)[3][3])
    {
        constexpr auto DEG_TO_RAD = 0.01745329238474369;

        const auto yaw = static_cast<float>(angles[1] * DEG_TO_RAD);
        const auto cy = static_cast<float>(std::cos(static_cast<double>(yaw)));
        const auto sy = static_cast<float>(std::sin(static_cast<double>(yaw)));
        const auto pitch = static_cast<float>(angles[0] * DEG_TO_RAD);
        const auto cp = static_cast<float>(std::cos(static_cast<double>(pitch)));
        const auto sp = static_cast<float>(std::sin(static_cast<double>(pitch)));
        const auto roll = static_cast<float>(angles[2] * DEG_TO_RAD);
        const auto cr = static_cast<float>(std::cos(static_cast<double>(roll)));
        const auto sr = static_cast<float>(std::sin(static_cast<double>(roll)));

        axis[0][0] = static_cast<float>(static_cast<double>(cp) * cy);
        axis[0][1] = static_cast<float>(static_cast<double>(cp) * sy);
        axis[0][2] = -sp;

        const auto srsp = static_cast<double>(sr) * sp;
        axis[1][0] = static_cast<float>(cy * srsp - static_cast<double>(cr) * sy);
        axis[1][1] = static_cast<float>(srsp * sy + static_cast<double>(cr) * cy);
        axis[1][2] = static_cast<float>(static_cast<double>(sr) * cp);

        const auto crsp = static_cast<double>(cr) * sp;
        axis[2][0] = static_cast<float>(cy * crsp - -static_cast<double>(sy) * sr);
        axis[2][1] = static_cast<float>(sy * crsp - static_cast<double>(cy) * sr);
        axis[2][2] = static_cast<float>(static_cast<double>(cr) * cp);
    }

    void BuildClipStaticModelBounds(
        const XModel& model, const std::array<float, 3>& angles, const std::array<float, 3>& origin, const float scale, cStaticModel_s& out)
    {
        if (!model.collSurfs || model.numCollSurfs <= 0)
            return;

        float axis[3][3];
        ClipAnglesToAxis(angles, axis);
        for (auto& row : axis)
        {
            for (auto& value : row)
                value = static_cast<float>(static_cast<double>(value) * scale);
        }

        for (auto component = 0uz; component < 3uz; component++)
        {
            out.absmin[component] = std::numeric_limits<float>::max();
            out.absmax[component] = std::numeric_limits<float>::lowest();
        }

        for (auto surfIndex = 0; surfIndex < model.numCollSurfs; surfIndex++)
        {
            const auto& surf = model.collSurfs[surfIndex];
            for (auto corner = 0u; corner < 8u; corner++)
            {
                const double x = (corner & 1u) != 0u ? surf.mins[0] : surf.maxs[0];
                const double y = (corner & 2u) != 0u ? surf.mins[1] : surf.maxs[1];
                const double z = (corner & 4u) != 0u ? surf.mins[2] : surf.maxs[2];

                const float point[3]{
                    static_cast<float>(axis[1][0] * y + x * axis[0][0] + axis[2][0] * z),
                    static_cast<float>(axis[0][1] * x + axis[1][1] * y + axis[2][1] * z),
                    static_cast<float>(axis[0][2] * x + axis[1][2] * y + axis[2][2] * z),
                };

                for (auto component = 0uz; component < 3uz; component++)
                {
                    if (point[component] < out.absmin[component])
                        out.absmin[component] = point[component];
                    if (point[component] > out.absmax[component])
                        out.absmax[component] = point[component];
                }
            }
        }

        for (auto component = 0uz; component < 3uz; component++)
        {
            out.absmin[component] += origin[component];
            out.absmax[component] += origin[component];
        }
    }

    [[nodiscard]] std::vector<const EntityBlock*> StaticModelEntityBlocks(const std::vector<EntityBlock>& blocks)
    {
        std::vector<const EntityBlock*> result;
        for (const auto& block : blocks)
        {
            if (IsMiscModel(block))
                result.emplace_back(&block);
        }

        return result;
    }

    [[nodiscard]] std::vector<XAssetInfo<XModel>*> LoadStaticModelDependencies(const std::vector<const EntityBlock*>& staticModelBlocks,
                                                                               AssetCreationContext& context)
    {
        std::vector<XAssetInfo<XModel>*> result;
        result.reserve(staticModelBlocks.size());

        for (const auto* block : staticModelBlocks)
        {
            const auto modelName = EntityField(*block, "model");
            if (modelName.empty())
            {
                result.emplace_back(nullptr);
                continue;
            }

            result.emplace_back(context.LoadDependency<AssetXModel>(std::string(modelName)));
        }

        return result;
    }

    struct DynModelDependency
    {
        XAssetInfo<XModel>* model;
        XAssetInfo<FxEffectDef>* destroyFx;
        XAssetInfo<PhysPreset>* physPreset;
    };

    [[nodiscard]] std::vector<const EntityBlock*> DynModelEntityBlocks(const std::vector<EntityBlock>& blocks)
    {
        std::vector<const EntityBlock*> result;
        for (const auto& block : blocks)
        {
            if (IsDynModel(block) || block.classname == "dyn_brushmodel")
                result.emplace_back(&block);
        }

        return result;
    }

    [[nodiscard]] std::vector<DynModelDependency> LoadDynModelDependencies(const std::vector<const EntityBlock*>& dynModelBlocks, AssetCreationContext& context)
    {
        std::vector<DynModelDependency> result;
        result.reserve(dynModelBlocks.size());

        for (const auto* block : dynModelBlocks)
        {
            DynModelDependency dependency{};

            const auto modelName = EntityField(*block, "model");
            if (!modelName.empty() && !modelName.starts_with('*'))
                dependency.model = context.LoadDependency<AssetXModel>(std::string(modelName));

            const auto destroyFxName = EntityField(*block, "destroyEfx");
            if (!destroyFxName.empty())
                dependency.destroyFx = context.LoadDependency<AssetFx>(std::string(destroyFxName));

            const auto physPresetName = EntityField(*block, "physPreset");
            if (!physPresetName.empty())
                dependency.physPreset = context.LoadDependency<AssetPhysPreset>(std::string(physPresetName));

            result.emplace_back(dependency);
        }

        return result;
    }

    [[nodiscard]] PhysPreset* ResolveDynModelPhysPreset(const DynModelDependency& dependency, AssetCreationContext& context)
    {
        if (dependency.physPreset)
            return dependency.physPreset->Asset();

        if (dependency.model && dependency.model->Asset()->physPreset)
            return dependency.model->Asset()->physPreset;

        // linker_pc falls back to "default" when neither the entity nor the
        // model provides a physics preset.
        auto* defaultPreset = context.LoadDependency<AssetPhysPreset>("default");
        return defaultPreset ? defaultPreset->Asset() : nullptr;
    }

    void PopulateDynModelMass(const EntityBlock& block, DynEntityDef& dynEnt)
    {
        if (const auto centerOfMass = ParseFloat3(EntityField(block, "centerofmass")))
            std::copy(centerOfMass->begin(), centerOfMass->end(), dynEnt.mass.centerOfMass);

        if (const auto momentsOfInertia = ParseFloat3(EntityField(block, "momofinertia")))
            std::copy(momentsOfInertia->begin(), momentsOfInertia->end(), dynEnt.mass.momentsOfInertia);

        if (const auto productsOfInertia = ParseFloat3(EntityField(block, "prodofinertia")))
            std::copy(productsOfInertia->begin(), productsOfInertia->end(), dynEnt.mass.productsOfInertia);
    }

    void PopulateStaticModels(clipMap_t& clipMap,
                              const std::vector<const EntityBlock*>& staticModelBlocks,
                              const std::vector<XAssetInfo<XModel>*>& staticModelDependencies,
                              MemoryManager& memory)
    {
        std::vector<std::pair<const EntityBlock*, XModel*>> validStaticModels;
        validStaticModels.reserve(staticModelBlocks.size());

        for (auto i = 0uz; i < staticModelBlocks.size(); i++)
        {
            if (i >= staticModelDependencies.size() || !staticModelDependencies[i])
                continue;

            validStaticModels.emplace_back(staticModelBlocks[i], staticModelDependencies[i]->Asset());
        }

        if (validStaticModels.empty())
            return;

        clipMap.numStaticModels = static_cast<unsigned>(validStaticModels.size());
        clipMap.staticModelList = AllocZeroed<cStaticModel_s>(memory, validStaticModels.size());

        for (auto modelIndex = 0uz; modelIndex < validStaticModels.size(); modelIndex++)
        {
            const auto& [block, model] = validStaticModels[modelIndex];
            auto& staticModel = clipMap.staticModelList[modelIndex];
            const auto origin = ParseLinkerFloat3(EntityField(*block, "origin")).value_or(std::array<float, 3>{});
            const auto angles = ParseLinkerFloat3(EntityField(*block, "angles")).value_or(std::array<float, 3>{});
            const auto scale = StaticModelScale(*block);
            staticModel.xmodel = model;
            std::copy(origin.begin(), origin.end(), staticModel.origin);

            d3dbsp::StaticModelInvScaledAxis(angles, scale, staticModel.invScaledAxis);

            BuildClipStaticModelBounds(*StaticModelGeometry(model), angles, origin, scale, staticModel);
        }
    }

    void PopulateDynModelEntities(clipMap_t& clipMap,
                                  const std::vector<const EntityBlock*>& dynModelBlocks,
                                  const std::vector<DynModelDependency>& dynModelDependencies,
                                  AssetCreationContext& context,
                                  MemoryManager& memory)
    {
        struct DynModelBuildEntry
        {
            const EntityBlock* block;
            XModel* model;
            FxEffectDef* destroyFx;
            PhysPreset* physPreset;
            size_t sourceIndex;
        };

        std::vector<DynModelBuildEntry> validDynModels;
        validDynModels.reserve(dynModelBlocks.size());

        for (auto i = 0uz; i < dynModelBlocks.size(); i++)
        {
            if (i >= dynModelDependencies.size() || !dynModelDependencies[i].model)
                continue;

            const auto type = DynEntityTypeFromString(EntityField(*dynModelBlocks[i], "type"));
            if (type == DYNENT_TYPE_INVALID)
                continue;

            const auto& dependency = dynModelDependencies[i];
            validDynModels.emplace_back(dynModelBlocks[i],
                                        dependency.model->Asset(),
                                        dependency.destroyFx ? dependency.destroyFx->Asset() : nullptr,
                                        ResolveDynModelPhysPreset(dependency, context),
                                        i);
        }

        if (validDynModels.empty())
            return;

        // linker_pc sorts dynents by runtime xmodel pointer before splitting the
        // model/brush arrays. Pointer order depends on linker asset allocation,
        // not the BSP payload, so OAT writes a deterministic canonical order.
        std::unordered_map<const XModel*, size_t> firstAppearance;
        for (const auto& entry : validDynModels)
            firstAppearance.try_emplace(entry.model, entry.sourceIndex);

        std::stable_sort(validDynModels.begin(),
                         validDynModels.end(),
                         [&firstAppearance](const DynModelBuildEntry& left, const DynModelBuildEntry& right)
                         {
                             return firstAppearance.at(left.model) < firstAppearance.at(right.model);
                         });

        const auto count = std::min(validDynModels.size(), static_cast<size_t>(std::numeric_limits<uint16_t>::max()));
        clipMap.dynEntCount[0] = static_cast<uint16_t>(count);
        clipMap.dynEntDefList[0] = AllocZeroed<DynEntityDef>(memory, count);
        clipMap.dynEntPoseList[0] = AllocZeroed<DynEntityPose>(memory, count);
        clipMap.dynEntClientList[0] = AllocZeroed<DynEntityClient>(memory, count);
        clipMap.dynEntCollList[0] = AllocZeroed<DynEntityColl>(memory, count);

        for (auto dynEntIndex = 0uz; dynEntIndex < count; dynEntIndex++)
        {
            const auto& entry = validDynModels[dynEntIndex];
            auto& dynEnt = clipMap.dynEntDefList[0][dynEntIndex];
            const auto origin = ParseFloat3(EntityField(*entry.block, "origin")).value_or(std::array<float, 3>{});
            const auto angles = ParseFloat3(EntityField(*entry.block, "angles")).value_or(std::array<float, 3>{});
            float axis[3][3]{};

            AnglesToAxis(angles, axis);

            dynEnt.type = DynEntityTypeFromString(EntityField(*entry.block, "type"));
            dynEnt.xModel = entry.model;
            dynEnt.destroyFx = entry.destroyFx;
            dynEnt.physPreset = entry.physPreset;
            dynEnt.health = ParseInt(EntityField(*entry.block, "health"));
            const auto* contentsModel = StaticModelGeometry(entry.model);
            dynEnt.contents = contentsModel ? contentsModel->contents : 0;
            std::copy(origin.begin(), origin.end(), dynEnt.pose.origin);
            AxisToQuat(axis, dynEnt.pose.quat);

            if (const auto quat = ParseFloats<4>(EntityField(*entry.block, "quat")))
                std::copy(quat->begin(), quat->end(), dynEnt.pose.quat);

            PopulateDynModelMass(*entry.block, dynEnt);
        }
    }

    [[nodiscard]] uint16_t DynBrushModelIndex(const std::string_view value)
    {
        if (!value.starts_with('*'))
            return 0u;

        return static_cast<uint16_t>(std::strtol(std::string(value.substr(1)).c_str(), nullptr, 10));
    }

    void PopulateDynBrushEntities(clipMap_t& clipMap,
                                  const std::vector<const EntityBlock*>& dynBlocks,
                                  const std::vector<DynModelDependency>& dynDependencies,
                                  AssetCreationContext& context,
                                  MemoryManager& memory)
    {
        struct DynBrushBuildEntry
        {
            const EntityBlock* block;
            uint16_t brushModel;
            const DynModelDependency* dependency;
        };

        std::vector<DynBrushBuildEntry> entries;
        for (auto i = 0uz; i < dynBlocks.size() && i < dynDependencies.size(); i++)
        {
            const auto& block = *dynBlocks[i];
            if (block.classname != "dyn_brushmodel")
                continue;

            const auto brushModel = DynBrushModelIndex(EntityField(block, "model"));
            if (brushModel == 0u || brushModel >= clipMap.numSubModels || DynEntityTypeFromString(EntityField(block, "type")) == DYNENT_TYPE_INVALID)
                continue;

            entries.emplace_back(&block, brushModel, &dynDependencies[i]);
        }

        if (entries.empty())
            return;

        std::ranges::stable_sort(entries, {}, &DynBrushBuildEntry::brushModel);

        const auto count = std::min(entries.size(), static_cast<size_t>(std::numeric_limits<uint16_t>::max()));
        clipMap.dynEntCount[1] = static_cast<uint16_t>(count);
        clipMap.dynEntDefList[1] = AllocZeroed<DynEntityDef>(memory, count);
        clipMap.dynEntPoseList[1] = AllocZeroed<DynEntityPose>(memory, count);
        clipMap.dynEntClientList[1] = AllocZeroed<DynEntityClient>(memory, count);
        clipMap.dynEntCollList[1] = AllocZeroed<DynEntityColl>(memory, count);

        for (auto dynEntIndex = 0uz; dynEntIndex < count; dynEntIndex++)
        {
            const auto& entry = entries[dynEntIndex];
            auto& dynEnt = clipMap.dynEntDefList[1][dynEntIndex];
            const auto origin = ParseFloat3(EntityField(*entry.block, "origin")).value_or(std::array<float, 3>{});
            const auto angles = ParseFloat3(EntityField(*entry.block, "angles")).value_or(std::array<float, 3>{});
            float axis[3][3]{};
            AnglesToAxis(angles, axis);

            dynEnt.type = DynEntityTypeFromString(EntityField(*entry.block, "type"));
            dynEnt.brushModel = entry.brushModel;
            dynEnt.physicsBrushModel = DynBrushModelIndex(EntityField(*entry.block, "physicsmodel"));
            dynEnt.destroyFx = entry.dependency->destroyFx ? entry.dependency->destroyFx->Asset() : nullptr;
            dynEnt.physPreset = ResolveDynModelPhysPreset(*entry.dependency, context);
            dynEnt.health = ParseInt(EntityField(*entry.block, "health"));

            const auto& leaf = clipMap.cmodels[entry.brushModel].leaf;
            dynEnt.contents = leaf.brushContents | leaf.terrainContents;

            std::copy(origin.begin(), origin.end(), dynEnt.pose.origin);
            AxisToQuat(axis, dynEnt.pose.quat);
            if (const auto quat = ParseFloats<4>(EntityField(*entry.block, "quat")))
                std::copy(quat->begin(), quat->end(), dynEnt.pose.quat);

            PopulateDynModelMass(*entry.block, dynEnt);
        }
    }

    [[nodiscard]] char PlaneTypeForNormal(const float (&normal)[3])
    {
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            if (normal[axis] != 1.0f)
                continue;

            auto isAxial = true;
            for (auto otherAxis = 0uz; otherAxis < 3uz; otherAxis++)
            {
                if (otherAxis != axis && normal[otherAxis] != 0.0f)
                    isAxial = false;
            }

            if (isAxial)
                return static_cast<char>(axis);
        }

        return 3;
    }

    [[nodiscard]] char PlaneSignBitsForNormal(const float (&normal)[3])
    {
        auto signBits = 0u;
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            if (normal[axis] < 0.0f)
                signBits |= 1u << axis;
        }

        return static_cast<char>(signBits);
    }

    [[nodiscard]] float RadiusFromBounds(const float (&mins)[3], const float (&maxs)[3])
    {
        double extent[3];
        for (auto axis = 0uz; axis < 3uz; axis++)
            extent[axis] = std::max(std::abs(mins[axis]), std::abs(maxs[axis]));

        const auto radiusSquared = static_cast<float>(extent[1] * extent[1] + extent[0] * extent[0] + extent[2] * extent[2]);
        return static_cast<float>(std::sqrt(static_cast<double>(radiusSquared)));
    }

    [[nodiscard]] int LeafTerrainContents(const clipMap_t& clipMap, const cLeaf_t& leaf)
    {
        auto contents = 0;
        if (!clipMap.aabbTrees || !clipMap.materials)
            return contents;

        const auto endIndex = std::min<unsigned>(clipMap.aabbTreeCount, static_cast<unsigned>(leaf.firstCollAabbIndex) + leaf.collAabbCount);
        for (auto aabbIndex = static_cast<unsigned>(leaf.firstCollAabbIndex); aabbIndex < endIndex; aabbIndex++)
        {
            const auto materialIndex = clipMap.aabbTrees[aabbIndex].materialIndex;
            if (materialIndex < clipMap.numMaterials)
                contents |= clipMap.materials[materialIndex].contentFlags;
        }

        return contents;
    }

    [[nodiscard]] int BrushContents(const clipMap_t& clipMap, const cbrush_t& brush)
    {
        auto contents = 0;
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            for (auto side = 0uz; side < 2uz; side++)
            {
                const auto materialIndex = brush.axialMaterialNum[side][axis];
                if (materialIndex >= 0 && static_cast<unsigned>(materialIndex) < clipMap.numMaterials)
                    contents |= clipMap.materials[materialIndex].contentFlags;
            }
        }

        for (auto sideIndex = 0uz; sideIndex < brush.numsides; sideIndex++)
        {
            const auto materialIndex = brush.sides[sideIndex].materialNum;
            if (materialIndex < clipMap.numMaterials)
                contents |= clipMap.materials[materialIndex].contentFlags;
        }

        return contents;
    }

    [[nodiscard]] BspLoadResult
        PartitionLeafBrushes(const clipMap_t& clipMap, std::vector<cLeafBrushNode_s>& nodes, LeafBrush* leafBrushes, const int leafBrushCount, cLeaf_t& leaf)
    {
        leaf.brushContents = 0;
        leaf.terrainContents = LeafTerrainContents(clipMap, leaf);
        leaf.leafBrushNode = 0;

        if (leafBrushCount <= 0)
            return {};

        float mins[3]{
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
        };
        float maxs[3]{
            -std::numeric_limits<float>::max(),
            -std::numeric_limits<float>::max(),
            -std::numeric_limits<float>::max(),
        };

        for (auto brushOffset = 0; brushOffset < leafBrushCount; brushOffset++)
        {
            const auto brushIndex = leafBrushes[brushOffset];
            if (brushIndex >= clipMap.numBrushes)
                return std::unexpected("leafbrush references invalid brush");

            const auto& brush = clipMap.brushes[brushIndex];
            leaf.brushContents |= brush.contents;
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                mins[axis] = std::min(mins[axis], brush.mins[axis]);
                maxs[axis] = std::max(maxs[axis], brush.maxs[axis]);
            }
        }

        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            leaf.mins[axis] = mins[axis] - 0.125f;
            leaf.maxs[axis] = maxs[axis] + 0.125f;
        }

        const auto nodeIndex = PartitionLeafBrushes_r(clipMap, nodes, leafBrushes, leafBrushCount, mins, maxs);
        if (!nodeIndex)
            return std::unexpected(std::move(nodeIndex.error()));

        leaf.leafBrushNode = static_cast<int>(*nodeIndex);
        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapMaterials(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto materials = RequiredRecordLump(bsp, LUMP_MATERIALS, RAW_MATERIAL_SIZE);
        if (!materials)
            return std::unexpected(std::move(materials.error()));

        const auto count = RecordCount(**materials, RAW_MATERIAL_SIZE);
        if (!FitsUnsigned(count))
            return std::unexpected("too many material records");

        clipMap.numMaterials = static_cast<unsigned>(count);
        clipMap.materials = AllocZeroed<dmaterial_t>(memory, count);

        for (auto i = 0uz; i < count; i++)
        {
            const auto* record = (*materials)->data.data() + i * RAW_MATERIAL_SIZE;
            std::memcpy(clipMap.materials[i].material, record, sizeof(clipMap.materials[i].material));
            clipMap.materials[i].surfaceFlags = ReadI32(record, 64uz);
            // linker_pc strips raw-only BSP content bits before storing the
            // runtime clipMap material table. Brush contents are derived from
            // this masked value, while the dumper reconstructs the raw marker
            // where needed when writing a .d3dbsp back out.
            clipMap.materials[i].contentFlags = static_cast<int>(static_cast<unsigned>(ReadI32(record, 68uz)) & IW3::d3dbsp::RUNTIME_MATERIAL_CONTENT_MASK);
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapPlanes(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto planes = RequiredRecordLump(bsp, LUMP_PLANES, RAW_PLANE_SIZE);
        if (!planes)
            return std::unexpected(std::move(planes.error()));

        const auto count = RecordCount(**planes, RAW_PLANE_SIZE);
        if (!FitsInt(count))
            return std::unexpected("too many plane records");

        clipMap.planeCount = static_cast<int>(count);
        clipMap.planes = AllocZeroed<cplane_s>(memory, count);

        for (auto i = 0uz; i < count; i++)
        {
            const auto* record = (*planes)->data.data() + i * RAW_PLANE_SIZE;
            CopyFloat3(record, clipMap.planes[i].normal);
            clipMap.planes[i].dist = ReadFloat(record, 12uz);
            clipMap.planes[i].type = PlaneTypeForNormal(clipMap.planes[i].normal);
            clipMap.planes[i].signbits = PlaneSignBitsForNormal(clipMap.planes[i].normal);
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapBrushes(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto brushHeaders = RequiredRecordLump(bsp, LUMP_BRUSHES, RAW_BRUSH_HEADER_SIZE);
        if (!brushHeaders)
            return std::unexpected(std::move(brushHeaders.error()));

        const auto brushSides = RequiredRecordLump(bsp, LUMP_BRUSHSIDES, RAW_BRUSHSIDE_SIZE);
        if (!brushSides)
            return std::unexpected(std::move(brushSides.error()));

        const auto* edgeCounts = bsp.GetLump(LUMP_BRUSHSIDE_EDGE_COUNTS);
        const auto* brushEdges = bsp.GetLump(LUMP_BRUSHEDGES);

        if (!edgeCounts)
            return std::unexpected(std::format("missing lump {}", std::to_underlying(LUMP_BRUSHSIDE_EDGE_COUNTS)));

        const auto brushCount = RecordCount(**brushHeaders, RAW_BRUSH_HEADER_SIZE);
        if (!FitsUint16(brushCount))
            return std::unexpected("too many brush records");

        auto totalSideCount = 0uz;
        auto nonAxialSideCount = 0uz;
        for (auto brushIndex = 0uz; brushIndex < brushCount; brushIndex++)
        {
            const auto sideCount = ReadU16((*brushHeaders)->data.data() + brushIndex * RAW_BRUSH_HEADER_SIZE);
            if (sideCount < 6u)
                return std::unexpected("brush has fewer than six axial sides");

            totalSideCount += sideCount;
            nonAxialSideCount += sideCount - 6u;
        }

        if ((*brushSides)->data.size() != totalSideCount * RAW_BRUSHSIDE_SIZE || edgeCounts->data.size() != totalSideCount)
            return std::unexpected("brush side/edge-count lumps do not match brush headers");

        if (!FitsUnsigned(nonAxialSideCount))
            return std::unexpected("too many non-axial brush sides");

        clipMap.numBrushes = static_cast<uint16_t>(brushCount);
        // The stock linker allocates one extra brush after the raw brush array
        // for the runtime box hull used by CM_InitThreadData/trace code. Keep
        // numBrushes as the raw count; box_brush points at the extra slot.
        clipMap.brushes = AllocZeroed<cbrush_t>(memory, brushCount + 1uz);
        clipMap.numBrushSides = static_cast<unsigned>(nonAxialSideCount);
        clipMap.brushsides = nonAxialSideCount > 0uz ? AllocZeroed<cbrushside_t>(memory, nonAxialSideCount) : nullptr;
        clipMap.numBrushEdges = brushEdges ? static_cast<unsigned>(brushEdges->data.size()) : 0u;
        clipMap.brushEdges = brushEdges && !brushEdges->data.empty() ? AllocCopy<cbrushedge_t>(memory, brushEdges->data) : nullptr;

        auto rawSideIndex = 0uz;
        auto nonAxialSideIndex = 0uz;
        auto edgeOffset = 0uz;

        for (auto brushIndex = 0uz; brushIndex < brushCount; brushIndex++)
        {
            auto& brush = clipMap.brushes[brushIndex];
            const auto* header = (*brushHeaders)->data.data() + brushIndex * RAW_BRUSH_HEADER_SIZE;
            const auto sideCount = ReadU16(header);
            const auto nonAxialCount = static_cast<unsigned>(sideCount - 6u);

            brush.numsides = nonAxialCount;
            brush.sides = nonAxialCount > 0u ? &clipMap.brushsides[nonAxialSideIndex] : nullptr;
            brush.baseAdjacentSide = clipMap.brushEdges && edgeOffset <= clipMap.numBrushEdges ? &clipMap.brushEdges[edgeOffset] : nullptr;

            auto localEdgeOffset = 0uz;
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                for (auto side = 0uz; side < 2uz; side++)
                {
                    const auto* rawSide = (*brushSides)->data.data() + rawSideIndex * RAW_BRUSHSIDE_SIZE;
                    const auto materialIndex = static_cast<int16_t>(ReadU32(rawSide, 4uz));
                    const auto edgeCount = std::to_integer<unsigned char>(edgeCounts->data[rawSideIndex]);

                    if (side == 0uz)
                        brush.mins[axis] = ReadFloat(rawSide);
                    else
                        brush.maxs[axis] = ReadFloat(rawSide);

                    brush.axialMaterialNum[side][axis] = materialIndex;
                    brush.firstAdjacentSideOffsets[side][axis] = static_cast<int16_t>(localEdgeOffset);
                    brush.edgeCount[side][axis] = static_cast<char>(edgeCount);
                    localEdgeOffset += edgeCount;
                    rawSideIndex++;
                }
            }

            for (auto sideIndex = 0uz; sideIndex < nonAxialCount; sideIndex++)
            {
                const auto* rawSide = (*brushSides)->data.data() + rawSideIndex * RAW_BRUSHSIDE_SIZE;
                const auto planeIndex = ReadU32(rawSide);
                const auto materialIndex = ReadU32(rawSide, 4uz);
                if (planeIndex >= static_cast<unsigned>(std::max(clipMap.planeCount, 0)))
                    return std::unexpected("brush side references an invalid plane");

                auto& side = brush.sides[sideIndex];
                side.plane = &clipMap.planes[planeIndex];
                side.materialNum = materialIndex;
                side.firstAdjacentSideOffset = static_cast<int16_t>(localEdgeOffset);
                side.edgeCount = static_cast<char>(std::to_integer<unsigned char>(edgeCounts->data[rawSideIndex]));
                localEdgeOffset += static_cast<unsigned char>(side.edgeCount);
                rawSideIndex++;
            }

            edgeOffset += localEdgeOffset;
            nonAxialSideIndex += nonAxialCount;
            brush.contents = BrushContents(clipMap, brush);
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapNodes(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* nodes = bsp.GetLump(LUMP_NODES);
        if (!nodes)
            return {};

        if (nodes->data.size() % RAW_CLIP_NODE_SIZE != 0uz)
            return std::unexpected("node lump has funny size");

        const auto nodeCount = RecordCount(*nodes, RAW_CLIP_NODE_SIZE);
        if (!FitsUnsigned(nodeCount))
            return std::unexpected("too many node records");

        clipMap.numNodes = static_cast<unsigned>(nodeCount);
        clipMap.nodes = AllocZeroed<cNode_t>(memory, nodeCount);

        for (auto nodeIndex = 0uz; nodeIndex < nodeCount; nodeIndex++)
        {
            const auto* record = nodes->data.data() + nodeIndex * RAW_CLIP_NODE_SIZE;
            const auto planeIndex = ReadI32(record);
            const auto child0 = ReadI32(record, 4uz);
            const auto child1 = ReadI32(record, 8uz);

            if (planeIndex < 0 || planeIndex >= clipMap.planeCount || !FitsInt16(child0) || !FitsInt16(child1))
                return std::unexpected("node record references invalid plane or child");

            clipMap.nodes[nodeIndex].plane = &clipMap.planes[planeIndex];
            clipMap.nodes[nodeIndex].children[0] = static_cast<int16_t>(child0);
            clipMap.nodes[nodeIndex].children[1] = static_cast<int16_t>(child1);
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapLeafBrushes(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* leafBrushes = bsp.GetLump(LUMP_LEAFBRUSHES);
        if (!leafBrushes)
        {
            clipMap.numLeafBrushes = 0u;
            clipMap.leafbrushes = AllocZeroed<LeafBrush>(memory, 1uz);
            return {};
        }

        if (leafBrushes->data.size() % RAW_LEAF_BRUSH_SIZE != 0uz)
            return std::unexpected("leafbrush lump has funny size");

        const auto leafBrushCount = RecordCount(*leafBrushes, RAW_LEAF_BRUSH_SIZE);
        if (!FitsUnsigned(leafBrushCount))
            return std::unexpected("too many leafbrush records");

        clipMap.numLeafBrushes = static_cast<unsigned>(leafBrushCount);
        // CM_InitBoxHull writes one extra entry at leafbrushes[numLeafBrushes]
        // without increasing numLeafBrushes. Allocate that spare slot so the
        // serialized box leaf node can reference it safely.
        clipMap.leafbrushes = AllocZeroed<LeafBrush>(memory, leafBrushCount + 1uz);

        for (auto i = 0uz; i < leafBrushCount; i++)
        {
            const auto brushIndex = ReadU32(leafBrushes->data.data() + i * RAW_LEAF_BRUSH_SIZE);
            if (brushIndex > std::numeric_limits<LeafBrush>::max())
                return std::unexpected("leafbrush index exceeds runtime range");

            clipMap.leafbrushes[i] = static_cast<LeafBrush>(brushIndex);
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapCollision(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* verts = bsp.GetLump(LUMP_COLLISIONVERTS);
        if (verts)
        {
            if (verts->data.size() % RAW_VEC3_SIZE != 0uz || !FitsUnsigned(RecordCount(*verts, RAW_VEC3_SIZE)))
                return std::unexpected("collision vert lump has funny size");

            clipMap.vertCount = static_cast<unsigned>(RecordCount(*verts, RAW_VEC3_SIZE));
            clipMap.verts = AllocCopy<vec3_t>(memory, verts->data);
        }

        const auto* tris = bsp.GetLump(LUMP_COLLISIONTRIS);
        if (tris)
        {
            if (tris->data.size() % RAW_TRI_INDICES_SIZE != 0uz || !FitsInt(RecordCount(*tris, RAW_TRI_INDICES_SIZE)))
                return std::unexpected("collision tri lump has funny size");

            clipMap.triCount = static_cast<int>(RecordCount(*tris, RAW_TRI_INDICES_SIZE));
            clipMap.triIndices = AllocCopy<uint16_t>(memory, tris->data);
        }

        const auto* walkable = bsp.GetLump(LUMP_COLLISION_EDGE_WALKABLE);
        if (walkable)
            clipMap.triEdgeIsWalkable = AllocCopy<char>(memory, walkable->data);

        const auto* borders = bsp.GetLump(LUMP_COLLISIONBORDERS);
        if (borders)
        {
            if (borders->data.size() % RAW_COLLISION_BORDER_SIZE != 0uz || !FitsInt(RecordCount(*borders, RAW_COLLISION_BORDER_SIZE)))
                return std::unexpected("collision border lump has funny size");

            clipMap.borderCount = static_cast<int>(RecordCount(*borders, RAW_COLLISION_BORDER_SIZE));
            clipMap.borders = AllocCopy<CollisionBorder>(memory, borders->data);
        }

        const auto* partitions = bsp.GetLump(LUMP_COLLISIONPARTITIONS);
        if (partitions)
        {
            if (partitions->data.size() % RAW_COLLISION_PARTITION_SIZE != 0uz || !FitsInt(RecordCount(*partitions, RAW_COLLISION_PARTITION_SIZE)))
                return std::unexpected("collision partition lump has funny size");

            const auto partitionCount = RecordCount(*partitions, RAW_COLLISION_PARTITION_SIZE);
            clipMap.partitionCount = static_cast<int>(partitionCount);
            clipMap.partitions = AllocZeroed<CollisionPartition>(memory, partitionCount);
            const auto runtimeBorderCount = static_cast<uint32_t>(std::max(clipMap.borderCount, 0));
            for (auto i = 0uz; i < partitionCount; i++)
            {
                const auto* record = partitions->data.data() + i * RAW_COLLISION_PARTITION_SIZE;
                const auto borderIndex = ReadU32(record, 8uz);
                const auto borderCount = static_cast<unsigned char>(std::to_integer<unsigned char>(record[3]));
                if (borderCount > 0u && (borderIndex > runtimeBorderCount || borderCount > runtimeBorderCount - borderIndex))
                    return std::unexpected("collision partition references invalid border");

                clipMap.partitions[i].triCount = static_cast<unsigned char>(std::to_integer<unsigned char>(record[2]));
                clipMap.partitions[i].borderCount = borderCount;
                clipMap.partitions[i].firstTri = ReadI32(record, 4uz);
                // Raw partitions can retain an in-range border index even when
                // borderCount is zero. Runtime traces ignore it in that case,
                // but preserving the pointer lets the dumper reproduce the raw
                // index after an OAT link/unlink round trip.
                clipMap.partitions[i].borders = clipMap.borders && borderIndex <= runtimeBorderCount ? clipMap.borders + borderIndex : nullptr;
            }
        }

        const auto* aabbs = bsp.GetLump(LUMP_COLLISIONAABBS);
        if (aabbs)
        {
            if (aabbs->data.size() % RAW_COLLISION_AABB_SIZE != 0uz || !FitsInt(RecordCount(*aabbs, RAW_COLLISION_AABB_SIZE)))
                return std::unexpected("collision AABB lump has funny size");

            clipMap.aabbTreeCount = static_cast<int>(RecordCount(*aabbs, RAW_COLLISION_AABB_SIZE));
            clipMap.aabbTrees = AllocCopy<CollisionAabbTree>(memory, aabbs->data);
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapLeafs(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* leafs = bsp.GetLump(LUMP_LEAFS);
        if (!leafs)
            return {};

        if (leafs->data.size() % RAW_LEAF_SIZE != 0uz || !FitsUnsigned(RecordCount(*leafs, RAW_LEAF_SIZE)))
            return std::unexpected("leaf lump has funny size");

        const auto leafCount = RecordCount(*leafs, RAW_LEAF_SIZE);
        clipMap.numLeafs = static_cast<unsigned>(leafCount);
        clipMap.leafs = AllocZeroed<cLeaf_t>(memory, leafCount);

        auto maxCluster = -1;
        for (auto leafIndex = 0uz; leafIndex < leafCount; leafIndex++)
        {
            const auto* record = leafs->data.data() + leafIndex * RAW_LEAF_SIZE;
            auto& leaf = clipMap.leafs[leafIndex];
            const auto cluster = ReadI32(record);
            const auto firstCollAabbIndex = ReadI32(record, 4uz);
            const auto collAabbCount = ReadI32(record, 8uz);

            if (firstCollAabbIndex < 0 || collAabbCount < 0)
                return std::unexpected("leaf contains negative runtime count/index");

            leaf.firstCollAabbIndex = static_cast<uint16_t>(std::min(firstCollAabbIndex, static_cast<int>(std::numeric_limits<uint16_t>::max())));
            leaf.collAabbCount = static_cast<uint16_t>(std::min(collAabbCount, static_cast<int>(std::numeric_limits<uint16_t>::max())));
            leaf.cluster = static_cast<int16_t>(
                std::clamp(cluster, static_cast<int>(std::numeric_limits<int16_t>::min()), static_cast<int>(std::numeric_limits<int16_t>::max())));
            leaf.leafBrushNode = 0;

            if (cluster >= 0)
                maxCluster = std::max(maxCluster, cluster);
        }

        clipMap.numClusters = maxCluster + 1;
        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapLeafBrushNodes(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* leafs = bsp.GetLump(LUMP_LEAFS);
        if (!leafs || !clipMap.leafs)
            return {};

        if (leafs->data.size() % RAW_LEAF_SIZE != 0uz || RecordCount(*leafs, RAW_LEAF_SIZE) != clipMap.numLeafs)
            return std::unexpected("leaf lump changed before leafbrush node build");

        // Stock cm_load_obj builds this array in temp memory with index 0 left
        // as an unused sentinel. Leaf traces assert leafBrushNode is non-zero,
        // so real nodes start at index 1.
        std::vector<cLeafBrushNode_s> nodes;
        nodes.reserve(static_cast<size_t>(clipMap.numLeafBrushes) + static_cast<size_t>(clipMap.numBrushes) + 2uz);
        nodes.emplace_back();
        nodes[0] = {};

        for (auto leafIndex = 0uz; leafIndex < clipMap.numLeafs; leafIndex++)
        {
            const auto* record = leafs->data.data() + leafIndex * RAW_LEAF_SIZE;
            const auto firstLeafBrush = ReadI32(record, 12uz);
            const auto leafBrushCount = ReadI32(record, 16uz);
            if (firstLeafBrush < 0 || leafBrushCount < 0)
                return std::unexpected("leaf contains negative leafbrush range");

            if (static_cast<size_t>(firstLeafBrush + leafBrushCount) > clipMap.numLeafBrushes)
                return std::unexpected("leaf references invalid leafbrush range");

            auto partitionResult = PartitionLeafBrushes(clipMap, nodes, &clipMap.leafbrushes[firstLeafBrush], leafBrushCount, clipMap.leafs[leafIndex]);
            if (!partitionResult)
                return std::unexpected(std::move(partitionResult.error()));
        }

        const auto* models = bsp.GetLump(LUMP_MODELS);
        if (models && clipMap.cmodels)
        {
            if (models->data.size() % RAW_MODEL_SIZE != 0uz || RecordCount(*models, RAW_MODEL_SIZE) != clipMap.numSubModels)
                return std::unexpected("model lump changed before leafbrush node build");

            for (auto modelIndex = 1uz; modelIndex < clipMap.numSubModels; modelIndex++)
            {
                const auto* record = models->data.data() + modelIndex * RAW_MODEL_SIZE;
                const auto firstBrush = ReadU32(record, 40uz);
                const auto brushCount = ReadU32(record, 44uz);

                if (brushCount == 0u)
                {
                    auto partitionResult = PartitionLeafBrushes(clipMap, nodes, nullptr, 0, clipMap.cmodels[modelIndex].leaf);
                    if (!partitionResult)
                        return std::unexpected(std::move(partitionResult.error()));

                    continue;
                }

                if (firstBrush + brushCount > clipMap.numBrushes)
                    return std::unexpected("model references invalid brush range");

                auto* modelLeafBrushes = AllocZeroed<LeafBrush>(memory, brushCount);
                for (auto brushOffset = 0u; brushOffset < brushCount; brushOffset++)
                    modelLeafBrushes[brushOffset] = static_cast<LeafBrush>(firstBrush + brushOffset);

                auto partitionResult = PartitionLeafBrushes(clipMap, nodes, modelLeafBrushes, static_cast<int>(brushCount), clipMap.cmodels[modelIndex].leaf);
                if (!partitionResult)
                    return std::unexpected(std::move(partitionResult.error()));
            }
        }

        clipMap.box_brush = &clipMap.brushes[clipMap.numBrushes];
        clipMap.box_brush->contents = -1;
        clipMap.box_brush->sides = nullptr;
        clipMap.box_brush->baseAdjacentSide = nullptr;
        for (auto side = 0uz; side < 2uz; side++)
        {
            for (auto axis = 0uz; axis < 3uz; axis++)
                clipMap.box_brush->axialMaterialNum[side][axis] = -1;
        }

        clipMap.box_model.leaf.brushContents = -1;
        clipMap.box_model.leaf.terrainContents = 0;
        clipMap.box_model.leaf.leafBrushNode = static_cast<int>(AllocLeafBrushNode(nodes));
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            clipMap.box_model.leaf.mins[axis] = std::numeric_limits<float>::max();
            clipMap.box_model.leaf.maxs[axis] = -std::numeric_limits<float>::max();
        }

        auto& boxLeafBrushNode = nodes[clipMap.box_model.leaf.leafBrushNode];
        boxLeafBrushNode.leafBrushCount = 1;
        boxLeafBrushNode.data.leaf.brushes = &clipMap.leafbrushes[clipMap.numLeafBrushes];
        clipMap.leafbrushes[clipMap.numLeafBrushes] = clipMap.numBrushes;

        clipMap.leafbrushNodesCount = static_cast<unsigned>(nodes.size());
        clipMap.leafbrushNodes = AllocZeroed<cLeafBrushNode_s>(memory, nodes.size());
        std::copy(nodes.begin(), nodes.end(), clipMap.leafbrushNodes);
        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapModels(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* models = bsp.GetLump(LUMP_MODELS);
        if (!models)
            return {};

        if (models->data.size() % RAW_MODEL_SIZE != 0uz || !FitsUnsigned(RecordCount(*models, RAW_MODEL_SIZE)))
            return std::unexpected("model lump has funny size");

        const auto modelCount = RecordCount(*models, RAW_MODEL_SIZE);
        clipMap.numSubModels = static_cast<unsigned>(modelCount);
        clipMap.cmodels = AllocZeroed<cmodel_t>(memory, modelCount);

        for (auto modelIndex = 0uz; modelIndex < modelCount; modelIndex++)
        {
            const auto* record = models->data.data() + modelIndex * RAW_MODEL_SIZE;
            auto& model = clipMap.cmodels[modelIndex];
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                model.mins[axis] = ReadFloat(record, axis * sizeof(float)) - 1.0f;
                model.maxs[axis] = ReadFloat(record, 12uz + axis * sizeof(float)) + 1.0f;
            }
            model.radius = RadiusFromBounds(model.mins, model.maxs);

            if (modelIndex > 0uz)
            {
                const auto firstCollAabbIndex = ReadU32(record, 32uz);
                const auto collAabbCount = ReadU32(record, 36uz);
                if (firstCollAabbIndex > std::numeric_limits<uint16_t>::max() || collAabbCount > std::numeric_limits<uint16_t>::max())
                    return std::unexpected("model collision AABB range exceeded uint16");

                model.leaf.firstCollAabbIndex = static_cast<uint16_t>(firstCollAabbIndex);
                model.leaf.collAabbCount = static_cast<uint16_t>(collAabbCount);
            }
        }

        return PopulateClipMapLeafBrushNodes(clipMap, bsp, memory);
    }

    [[nodiscard]] BspLoadResult PopulateClipMapVisibility(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* visibility = bsp.GetLump(LUMP_VISIBILITY);
        if (!visibility || visibility->data.empty())
        {
            // CMod_LoadVisibility synthesizes an all-visible table when the BSP
            // has no visibility lump. It sizes clusterBytes from the leaf
            // cluster count collected earlier, then collapses numClusters to 1.
            clipMap.clusterBytes = ((clipMap.numClusters + 63) & ~63) >> 3;
            clipMap.numClusters = 1;
            clipMap.visibility = AllocZeroed<char>(memory, static_cast<size_t>(std::max(clipMap.clusterBytes, 0)));
            FillArray(clipMap.visibility, static_cast<size_t>(std::max(clipMap.clusterBytes, 0)), 0xffu);
            return {};
        }

        if (visibility->data.size() < 8uz)
            return std::unexpected("visibility lump has a truncated header");

        const auto numClusters = ReadI32(visibility->data.data());
        const auto clusterBytes = ReadI32(visibility->data.data(), 4uz);
        if (numClusters < 0 || clusterBytes < 0)
            return std::unexpected("visibility lump has negative dimensions");

        const auto expectedSize = 8uz + static_cast<size_t>(numClusters) * static_cast<size_t>(clusterBytes);
        if (visibility->data.size() != expectedSize)
            return std::unexpected("visibility lump size does not match its header");

        clipMap.numClusters = numClusters;
        clipMap.clusterBytes = clusterBytes;
        clipMap.visibility = AllocZeroed<char>(memory, visibility->data.size() - 8uz);
        if (clipMap.visibility)
            std::memcpy(clipMap.visibility, visibility->data.data() + 8uz, visibility->data.size() - 8uz);
        clipMap.vised = 1;
        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMapLeafSurfaces(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* leafSurfaces = bsp.GetLump(LUMP_LEAFSURFACES);
        if (!leafSurfaces)
            return {};

        if (leafSurfaces->data.size() % sizeof(uint32_t) != 0uz || !FitsUnsigned(leafSurfaces->data.size() / sizeof(uint32_t)))
            return std::unexpected("leafsurface lump has funny size");

        clipMap.numLeafSurfaces = static_cast<unsigned>(leafSurfaces->data.size() / sizeof(uint32_t));
        clipMap.leafsurfaces = AllocCopy<unsigned>(memory, leafSurfaces->data);
        return {};
    }

    [[nodiscard]] BspLoadResult PopulateClipMap(clipMap_t& clipMap, const IW3::d3dbsp::File& bsp, const bool withVisibility, MemoryManager& memory)
    {
        if (auto result = PopulateClipMapMaterials(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapPlanes(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapBrushes(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapNodes(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapLeafBrushes(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapCollision(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapLeafs(clipMap, bsp, memory); !result)
            return result;
        if (auto result = PopulateClipMapModels(clipMap, bsp, memory); !result)
            return result;
        if (withVisibility)
        {
            if (auto result = PopulateClipMapVisibility(clipMap, bsp, memory); !result)
                return result;
        }
        else
            clipMap.numClusters = 0;

        return PopulateClipMapLeafSurfaces(clipMap, bsp, memory);
    }

    [[nodiscard]] IW3::d3dbsp::TrisType ChooseTrisContextType(const IW3::d3dbsp::File& bsp)
    {
        // Stock R_ChooseTrisContextType selects the unlayered path when that
        // geometry exists and layered materials are disabled. OAT currently
        // mirrors that linker_pc-compatible path.
        const auto* unlayeredSurfaces = bsp.GetLump(LUMP_SIMPLE_TRI_SOUPS);
        return unlayeredSurfaces && !unlayeredSurfaces->data.empty() ? TRIS_TYPE_SIMPLE : TRIS_TYPE_LAYERED;
    }

    [[nodiscard]] const IW3::d3dbsp::Lump*
        SelectWorldLumpForTrisType(const IW3::d3dbsp::File& bsp, const IW3::d3dbsp::LumpType layered, const IW3::d3dbsp::LumpType unlayered)
    {
        return bsp.GetLump(ChooseTrisContextType(bsp) == TRIS_TYPE_SIMPLE ? unlayered : layered);
    }

    [[nodiscard]] bool UsesSimpleWorldGeometry(const IW3::d3dbsp::File& bsp)
    {
        return ChooseTrisContextType(bsp) == TRIS_TYPE_SIMPLE;
    }

    struct LightmapAtlasGroup
    {
        unsigned wideCount = 1u;
        unsigned highCount = 1u;
        std::vector<unsigned> rawPageForPackedSlot;
    };

    struct LightmapAtlasLayout
    {
        unsigned rawPageCount = 0u;
        std::vector<LightmapAtlasGroup> groups;
        std::vector<unsigned> atlasIndexForRawPage;
        std::vector<unsigned> packedSlotForRawPage;
    };

    [[nodiscard]] BspLoadResult
        CopyLightDefAttenuationImage(std::vector<std::byte>& secondary, const LightmapAtlasGroup& group, const GfxLightDef& lightDef, ISearchPath& searchPath)
    {
        if (lightDef.lmapLookupStart <= 0)
            return std::unexpected(std::format("light def \"{}\" has invalid lightmap lookup start", lightDef.name ? lightDef.name : ""));

        auto pixelsResult = LoadLightDefAttenuationPixels(lightDef, searchPath);
        if (!pixelsResult)
            return std::unexpected(std::move(pixelsResult.error()));

        auto pixels = std::move(*pixelsResult);

        if (pixels.empty())
            return {};

        const auto zoom = group.wideCount;
        const auto firstPixelOffset = static_cast<size_t>(zoom) * static_cast<size_t>(lightDef.lmapLookupStart - 1);
        size_t pixelOffset = firstPixelOffset;
        const auto overflowError = [&lightDef]
        {
            return std::format("light def \"{}\" attenuation image overflowed the secondary lightmap atlas", lightDef.name ? lightDef.name : "");
        };

        const auto writePixel = [&](const RawLightPixel& pixel)
        {
            if ((pixelOffset + 1uz) * LIGHTMAP_SECONDARY_PIXEL_SIZE > secondary.size())
                return false;

            WriteSecondaryLightmapPixel(secondary, pixelOffset, pixel);
            pixelOffset++;
            return true;
        };

        if (zoom == 1u)
        {
            if (!writePixel(pixels.front()))
                return std::unexpected(overflowError());

            for (const auto& pixel : pixels)
            {
                if (!writePixel(pixel))
                    return std::unexpected(overflowError());
            }

            if (!writePixel(pixels.back()))
                return std::unexpected(overflowError());
        }
        else
        {
            if ((zoom & (zoom - 1u)) != 0u)
                return std::unexpected("lightmap atlas zoom is not a power of two");

            const auto endCount = zoom + (zoom >> 1u);
            for (auto i = 0u; i < endCount; i++)
            {
                if (!writePixel(pixels.front()))
                    return std::unexpected(overflowError());
            }

            for (auto pixelIndex = 0uz; pixelIndex + 1uz < pixels.size(); pixelIndex++)
            {
                for (auto lerp = 1u; lerp <= 2u * zoom; lerp += 2u)
                {
                    if (!writePixel(LerpLightPixel(pixels[pixelIndex], pixels[pixelIndex + 1uz], zoom, lerp)))
                        return std::unexpected(overflowError());
                }
            }

            for (auto i = 0u; i < endCount; i++)
            {
                if (!writePixel(pixels.back()))
                    return std::unexpected(overflowError());
            }
        }

        return {};
    }

    [[nodiscard]] BspLoadResult ApplyLightDefAttenuationImages(std::vector<std::byte>& secondary,
                                                               const LightmapAtlasGroup& group,
                                                               const std::vector<GfxLightDef*>& lightDefs,
                                                               ISearchPath& searchPath)
    {
        // linker_pc overlays loaded lightdef falloff images into each generated
        // secondary lightmap atlas. These bytes are not authored in the raw BSP
        // LIGHTMAPS lump, but they are present after link -> unlink canonicalizes it.
        for (const auto* lightDef : lightDefs)
        {
            if (!lightDef)
                continue;

            auto copyResult = CopyLightDefAttenuationImage(secondary, group, *lightDef, searchPath);
            if (!copyResult)
                return std::unexpected(std::move(copyResult.error()));
        }

        return {};
    }

    [[nodiscard]] std::expected<std::vector<GfxLightDef*>, std::string>
        LoadPrimaryLightDefDependencies(const IW3::d3dbsp::File& bsp, AssetCreationContext& context, AssetRegistration<AssetGfxWorld>& registration)
    {
        std::vector<GfxLightDef*> lightDefs;
        const auto* primaryLights = bsp.GetLump(LUMP_PRIMARY_LIGHTS);
        if (!primaryLights || primaryLights->data.empty())
            return lightDefs;

        if (primaryLights->data.size() % IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE != 0uz)
            return std::unexpected("primary-light lump has funny size");

        std::unordered_map<std::string, bool> loadedLightDefs;
        const auto primaryLightCount = RecordCount(*primaryLights, IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE);
        for (auto lightIndex = 0uz; lightIndex < primaryLightCount; lightIndex++)
        {
            const auto* record = primaryLights->data.data() + lightIndex * IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE;
            const auto defName = RawString(record + RAW_LIGHT_DEF_NAME_OFFSET, RAW_LIGHT_DEF_NAME_SIZE);
            if (defName.empty())
                continue;

            const auto lookupName = LowercaseAscii(defName);
            if (loadedLightDefs.find(lookupName) != loadedLightDefs.end())
                continue;

            loadedLightDefs.emplace(lookupName, true);
            auto* dependency = context.LoadDependency<AssetLightDef>(defName);
            if (!dependency)
                return std::unexpected(std::format("missing light def \"{}\"", defName));

            auto* lightDef = dependency->Asset();
            if (dependency->IsReference())
            {
                auto* forced = context.ForceLoadDependency<AssetLightDef>(defName);
                lightDef = forced ? forced->Asset() : nullptr;
            }

            if (!lightDef || !lightDef->attenuation.image)
                return std::unexpected(std::format("light def \"{}\" has no attenuation image", defName));

            registration.AddDependency(dependency);
            lightDefs.emplace_back(lightDef);
        }

        return lightDefs;
    }

    [[nodiscard]] int SaturatingAdd(const int left, const int right)
    {
        if (right > 0 && left > std::numeric_limits<int>::max() - right)
            return std::numeric_limits<int>::max();

        return left + right;
    }

    [[nodiscard]] BspLoadResult BuildLightmapCouplingMatrix(const IW3::d3dbsp::File& bsp,
                                                            const unsigned rawPageCount,
                                                            std::array<int, MAX_LIGHTMAP_PAGE_COUNT * MAX_LIGHTMAP_PAGE_COUNT>& coupling)
    {
        const auto* surfaces = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_TRI_SOUPS, LUMP_SIMPLE_TRI_SOUPS);
        if (!surfaces)
            return {};

        if (surfaces->data.size() % RAW_WORLD_SURFACE_SIZE != 0uz)
            return std::unexpected("world surface lump has funny size");

        const auto* materials = bsp.GetLump(LUMP_MATERIALS);
        const auto materialCount = materials && materials->data.size() % RAW_MATERIAL_SIZE == 0uz ? RecordCount(*materials, RAW_MATERIAL_SIZE) : 0uz;
        const auto surfaceCount = RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE);

        for (auto materialIndex = 0uz; materialIndex < materialCount; materialIndex++)
        {
            std::array<int, MAX_LIGHTMAP_PAGE_COUNT> vertexCountByLightmap{};

            for (auto surfaceIndex = 0uz; surfaceIndex < surfaceCount; surfaceIndex++)
            {
                const auto* record = surfaces->data.data() + surfaceIndex * RAW_WORLD_SURFACE_SIZE;
                if (ReadU16(record) != materialIndex)
                    continue;

                const auto lightmapIndex = std::to_integer<unsigned>(record[2]);
                if (lightmapIndex == SKY_LIGHTMAP_INDEX)
                    continue;

                if (lightmapIndex >= rawPageCount)
                    return std::unexpected(std::format("world surface {} references missing lightmap page {}", surfaceIndex, lightmapIndex));

                vertexCountByLightmap[lightmapIndex] = SaturatingAdd(vertexCountByLightmap[lightmapIndex], static_cast<int>(ReadU16(record, 16uz)));
            }

            for (auto left = 0u; left < rawPageCount; left++)
            {
                if (vertexCountByLightmap[left] == 0)
                    continue;

                for (auto right = left + 1u; right < rawPageCount; right++)
                {
                    if (vertexCountByLightmap[right] == 0)
                        continue;

                    const auto combinedWeight = SaturatingAdd(vertexCountByLightmap[left], vertexCountByLightmap[right]);
                    auto& leftToRight = coupling[left * MAX_LIGHTMAP_PAGE_COUNT + right];
                    leftToRight = SaturatingAdd(leftToRight, combinedWeight);
                    coupling[right * MAX_LIGHTMAP_PAGE_COUNT + left] = leftToRight;
                }
            }
        }

        return {};
    }

    [[nodiscard]] BspLoadValue<unsigned> ReferencedLightmapPageCount(const IW3::d3dbsp::File& bsp)
    {
        auto pageCount = 0u;
        const auto* surfaces = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_TRI_SOUPS, LUMP_SIMPLE_TRI_SOUPS);
        if (!surfaces)
            return pageCount;

        if (surfaces->data.size() % RAW_WORLD_SURFACE_SIZE != 0uz)
            return std::unexpected("world surface lump has funny size");

        const auto surfaceCount = RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE);
        for (auto surfaceIndex = 0uz; surfaceIndex < surfaceCount; surfaceIndex++)
        {
            const auto* record = surfaces->data.data() + surfaceIndex * RAW_WORLD_SURFACE_SIZE;
            const auto lightmapIndex = std::to_integer<unsigned>(record[2]);
            if (lightmapIndex == SKY_LIGHTMAP_INDEX)
                continue;

            if (lightmapIndex >= MAX_LIGHTMAP_PAGE_COUNT)
                return std::unexpected(std::format("world surface {} has invalid lightmap page {}", surfaceIndex, lightmapIndex));

            pageCount = std::max(pageCount, lightmapIndex + 1u);
        }

        return pageCount;
    }

    [[nodiscard]] BspLoadValue<LightmapAtlasLayout> BuildLightmapAtlasLayout(const IW3::d3dbsp::File& bsp)
    {
        LightmapAtlasLayout layout;
        const auto* lightmaps = bsp.GetLump(LUMP_LIGHTMAPS);
        if (!lightmaps || lightmaps->data.empty())
            return layout;

        if (lightmaps->data.size() % LIGHTMAP_RAW_PAGE_SIZE != 0uz || !FitsUnsigned(lightmaps->data.size() / LIGHTMAP_RAW_PAGE_SIZE))
            return std::unexpected("lightmap lump has funny size");

        layout.rawPageCount = static_cast<unsigned>(lightmaps->data.size() / LIGHTMAP_RAW_PAGE_SIZE);
        if (layout.rawPageCount > MAX_LIGHTMAP_PAGE_COUNT)
            return std::unexpected(std::format("lightmap lump has too many pages: {}", layout.rawPageCount));

        auto referencedPageCount = ReferencedLightmapPageCount(bsp);
        if (!referencedPageCount)
            return std::unexpected(std::move(referencedPageCount.error()));

        // linker_pc/Radiant treats the lightmap lump size and the highest
        // non-sky surface lightmap index as the same original-page count.
        if (*referencedPageCount != layout.rawPageCount)
            return std::unexpected(std::format("lightmap page count {} does not match surface references {}", layout.rawPageCount, *referencedPageCount));

        std::array<int, MAX_LIGHTMAP_PAGE_COUNT * MAX_LIGHTMAP_PAGE_COUNT> coupling{};
        auto couplingResult = BuildLightmapCouplingMatrix(bsp, layout.rawPageCount, coupling);
        if (!couplingResult)
            return std::unexpected(std::move(couplingResult.error()));

        std::array<bool, MAX_LIGHTMAP_PAGE_COUNT> used{};
        layout.atlasIndexForRawPage.assign(layout.rawPageCount, 0u);
        layout.packedSlotForRawPage.assign(layout.rawPageCount, 0u);

        auto wideCount = 2u;
        auto highCount = 2u;
        auto packedRawPageCount = 0u;
        while (packedRawPageCount < layout.rawPageCount)
        {
            while (wideCount * highCount > layout.rawPageCount - packedRawPageCount)
            {
                if (wideCount < highCount)
                    highCount >>= 1u;
                else
                    wideCount >>= 1u;
            }

            LightmapAtlasGroup group;
            group.wideCount = std::max(1u, wideCount);
            group.highCount = std::max(1u, highCount);
            const auto groupPageCount = group.wideCount * group.highCount;
            group.rawPageForPackedSlot.reserve(groupPageCount);

            if (groupPageCount < 2u)
            {
                for (auto rawPage = 0u; rawPage < layout.rawPageCount; rawPage++)
                {
                    if (used[rawPage])
                        continue;

                    group.rawPageForPackedSlot.emplace_back(rawPage);
                    used[rawPage] = true;
                    break;
                }
            }
            else
            {
                auto bestLeft = SKY_LIGHTMAP_INDEX;
                auto bestRight = SKY_LIGHTMAP_INDEX;
                for (auto left = 0u; left + 1u < layout.rawPageCount; left++)
                {
                    if (used[left])
                        continue;

                    for (auto right = left + 1u; right < layout.rawPageCount; right++)
                    {
                        if (used[right])
                            continue;

                        if (bestLeft == SKY_LIGHTMAP_INDEX
                            || coupling[left * MAX_LIGHTMAP_PAGE_COUNT + right] > coupling[bestLeft * MAX_LIGHTMAP_PAGE_COUNT + bestRight])
                        {
                            bestLeft = left;
                            bestRight = right;
                        }
                    }
                }

                if (bestLeft == SKY_LIGHTMAP_INDEX || bestRight == SKY_LIGHTMAP_INDEX)
                    return std::unexpected("could not pair lightmap pages");

                // The stock linker writes the selected pair into the atlas in
                // right,left order, then greedily extends that group from the
                // accumulated material-coupling weights.
                group.rawPageForPackedSlot.emplace_back(bestRight);
                group.rawPageForPackedSlot.emplace_back(bestLeft);
                used[bestRight] = true;
                used[bestLeft] = true;

                std::array<int, MAX_LIGHTMAP_PAGE_COUNT> aggregateWeights{};
                for (auto rawPage = 0u; rawPage < layout.rawPageCount; rawPage++)
                    aggregateWeights[rawPage] = coupling[bestLeft * MAX_LIGHTMAP_PAGE_COUNT + rawPage];

                auto selectedRawPage = bestRight;
                while (group.rawPageForPackedSlot.size() < groupPageCount)
                {
                    for (auto rawPage = 0u; rawPage < layout.rawPageCount; rawPage++)
                    {
                        aggregateWeights[rawPage] = SaturatingAdd(aggregateWeights[rawPage], coupling[selectedRawPage * MAX_LIGHTMAP_PAGE_COUNT + rawPage]);
                    }

                    auto bestNext = SKY_LIGHTMAP_INDEX;
                    for (auto rawPage = 0u; rawPage < layout.rawPageCount; rawPage++)
                    {
                        if (used[rawPage])
                            continue;

                        if (bestNext == SKY_LIGHTMAP_INDEX || aggregateWeights[rawPage] > aggregateWeights[bestNext])
                            bestNext = rawPage;
                    }

                    if (bestNext == SKY_LIGHTMAP_INDEX)
                        return std::unexpected("could not extend lightmap atlas group");

                    group.rawPageForPackedSlot.emplace_back(bestNext);
                    used[bestNext] = true;
                    selectedRawPage = bestNext;
                }
            }

            const auto atlasIndex = static_cast<unsigned>(layout.groups.size());
            for (auto packedSlot = 0uz; packedSlot < group.rawPageForPackedSlot.size(); packedSlot++)
            {
                const auto rawPage = group.rawPageForPackedSlot[packedSlot];
                layout.atlasIndexForRawPage[rawPage] = atlasIndex;
                layout.packedSlotForRawPage[rawPage] = static_cast<unsigned>(packedSlot);
            }

            packedRawPageCount += static_cast<unsigned>(group.rawPageForPackedSlot.size());
            layout.groups.emplace_back(std::move(group));
        }

        return layout;
    }

    [[nodiscard]] std::vector<std::string> WorldMaterialNameCandidates(const std::string& rawMaterialName)
    {
        std::vector<std::string> result;

        if (rawMaterialName.empty())
            return result;

        if (rawMaterialName == DEFAULT_MATERIAL_NAME)
        {
            result.emplace_back("wc/$default3d");
            result.emplace_back("wc/$default2d");
            result.emplace_back("$default3d");
            result.emplace_back("$default2d");
            result.emplace_back(DEFAULT_MATERIAL_NAME);
            return result;
        }

        // Raw v22 BSP world material names are stored as editor basenames
        // ("me_wire_black"), while the stock linker loads the Material asset
        // under the runtime name ("wc/me_wire_black"). Prefer the world
        // category first so optional probes do not emit a missing-material error
        // for the basename.
        if (!HasPathSeparator(rawMaterialName) && rawMaterialName[0] != '$')
            result.emplace_back(std::format("wc/{}", rawMaterialName));

        result.emplace_back(rawMaterialName);

        return result;
    }

    [[nodiscard]] XAssetInfo<Material>* TryLoadWorldMaterialDependency(AssetCreationContext& context, const std::string& materialName)
    {
        return static_cast<XAssetInfo<Material>*>(context.LoadDependencyGeneric(AssetMaterial::EnumEntry, materialName, false));
    }

    [[nodiscard]] XAssetInfo<Material>* GetOrCreateDefaultMaterialReference(AssetCreationContext& context, MemoryManager& memory)
    {
        if (auto* dependency = TryLoadWorldMaterialDependency(context, DEFAULT_MATERIAL_NAME))
            return dependency;

        // Raw BSPs can reference "$default" as a render material. The stock
        // game always provides that fallback material, so emit it as a fastfile
        // reference instead of requiring a local material file.
        auto* material = memory.Alloc<Material>();
        material->info.name = memory.Dup(DEFAULT_MATERIAL_REFERENCE_NAME);
        return context.AddAsset<AssetMaterial>(DEFAULT_MATERIAL_REFERENCE_NAME, material);
    }

    [[nodiscard]] std::expected<std::vector<bool>, std::string> WorldSurfaceMaterialUsage(const IW3::d3dbsp::File& bsp, const size_t materialCount)
    {
        std::vector<bool> result(materialCount);
        const auto* surfaces = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_TRI_SOUPS, LUMP_SIMPLE_TRI_SOUPS);
        if (!surfaces)
            return result;

        if (surfaces->data.size() % RAW_WORLD_SURFACE_SIZE != 0uz)
            return std::unexpected("world surface lump has funny size");

        const auto surfaceCount = RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE);
        for (auto surfaceIndex = 0uz; surfaceIndex < surfaceCount; surfaceIndex++)
        {
            const auto* record = surfaces->data.data() + surfaceIndex * RAW_WORLD_SURFACE_SIZE;
            const auto materialIndex = static_cast<size_t>(ReadU16(record));
            if (materialIndex >= materialCount)
                return std::unexpected(std::format("world surface {} references invalid material index {}", surfaceIndex, materialIndex));

            result[materialIndex] = true;
        }

        return result;
    }

    [[nodiscard]] std::expected<std::vector<XAssetInfo<Material>*>, std::string>
        LoadWorldMaterials(const IW3::d3dbsp::File& bsp, AssetCreationContext& context, MemoryManager& memory)
    {
        auto materialsResult = RequiredRecordLump(bsp, LUMP_MATERIALS, RAW_MATERIAL_SIZE);
        if (!materialsResult)
            return std::unexpected(std::move(materialsResult.error()));

        std::vector<XAssetInfo<Material>*> result;
        const auto* materials = *materialsResult;
        const auto materialCount = RecordCount(*materials, RAW_MATERIAL_SIZE);
        auto renderMaterialUsage = WorldSurfaceMaterialUsage(bsp, materialCount);
        if (!renderMaterialUsage)
            return std::unexpected(std::move(renderMaterialUsage.error()));

        result.reserve(materialCount);

        for (auto materialIndex = 0uz; materialIndex < materialCount; materialIndex++)
        {
            const auto* record = materials->data.data() + materialIndex * RAW_MATERIAL_SIZE;
            auto materialName = RawMaterialName(record);
            if (materialName.empty())
            {
                if ((*renderMaterialUsage)[materialIndex])
                    return std::unexpected(std::format("world surface references unnamed material index {}", materialIndex));

                result.emplace_back(nullptr);
                continue;
            }

            // The BSP material table is shared by render and collision data.
            // Tool-only entries such as "caulk" are valid in the table but are
            // not Material assets required by GfxWorld.
            if (!(*renderMaterialUsage)[materialIndex])
            {
                result.emplace_back(nullptr);
                continue;
            }

            XAssetInfo<Material>* dependency = nullptr;
            for (const auto& candidateName : WorldMaterialNameCandidates(materialName))
            {
                dependency = TryLoadWorldMaterialDependency(context, candidateName);
                if (dependency)
                    break;
            }

            if (!dependency && materialName == DEFAULT_MATERIAL_NAME)
                dependency = GetOrCreateDefaultMaterialReference(context, memory);

            if (!dependency)
                return std::unexpected(std::format("missing render material \"{}\"", materialName));

            result.emplace_back(dependency);
        }

        return result;
    }

    [[nodiscard]] std::expected<std::vector<std::string>, std::string> RawWorldMaterialNames(const IW3::d3dbsp::File& bsp)
    {
        auto materialsResult = RequiredRecordLump(bsp, LUMP_MATERIALS, RAW_MATERIAL_SIZE);
        if (!materialsResult)
            return std::unexpected(std::move(materialsResult.error()));

        std::vector<std::string> result;
        const auto* materials = *materialsResult;
        const auto materialCount = RecordCount(*materials, RAW_MATERIAL_SIZE);
        result.reserve(materialCount);

        for (auto materialIndex = 0uz; materialIndex < materialCount; materialIndex++)
        {
            const auto* record = materials->data.data() + materialIndex * RAW_MATERIAL_SIZE;
            result.emplace_back(LowercaseAscii(RawMaterialName(record)));
        }

        return result;
    }

    void SetWorldBoundsFromVertices(GfxWorld& world)
    {
        if (!world.vd.vertices || world.vertexCount == 0u)
            return;

        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            world.mins[axis] = std::numeric_limits<float>::max();
            world.maxs[axis] = std::numeric_limits<float>::lowest();
        }

        for (auto vertexIndex = 0uz; vertexIndex < world.vertexCount; vertexIndex++)
        {
            const auto& vertex = world.vd.vertices[vertexIndex];
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                world.mins[axis] = std::min(world.mins[axis], vertex.xyz[axis]);
                world.maxs[axis] = std::max(world.maxs[axis], vertex.xyz[axis]);
            }
        }
    }

    void ClearBounds(float (&mins)[3], float (&maxs)[3])
    {
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            mins[axis] = 131072.0f;
            maxs[axis] = -131072.0f;
        }
    }

    void ExpandBounds(const float (&addedMins)[3], const float (&addedMaxs)[3], float (&mins)[3], float (&maxs)[3])
    {
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            mins[axis] = std::min(mins[axis], addedMins[axis]);
            maxs[axis] = std::max(maxs[axis], addedMaxs[axis]);
        }
    }

    [[nodiscard]] BspLoadResult PopulateWorldIndices(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* indices = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_INDICES, LUMP_SIMPLE_INDICES);
        if (!indices)
            return {};

        if (indices->data.size() % sizeof(uint16_t) != 0uz || !FitsInt(indices->data.size() / sizeof(uint16_t)))
            return std::unexpected("world index lump has funny size");

        world.indexCount = static_cast<int>(indices->data.size() / sizeof(uint16_t));
        world.indices = AllocCopy<uint16_t>(memory, indices->data);
        return {};
    }

    [[nodiscard]] BspLoadResult PopulateWorldVertices(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* verts = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_VERTS, LUMP_SIMPLE_VERTS);
        if (!verts)
            return {};

        if (verts->data.size() % RAW_WORLD_VERTEX_SIZE != 0uz || !FitsUnsigned(RecordCount(*verts, RAW_WORLD_VERTEX_SIZE)))
            return std::unexpected("world vertex lump has funny size");

        world.vertexCount = static_cast<unsigned>(RecordCount(*verts, RAW_WORLD_VERTEX_SIZE));
        world.vd.vertices = AllocZeroed<GfxWorldVertex>(memory, world.vertexCount);

        for (auto vertexIndex = 0uz; vertexIndex < world.vertexCount; vertexIndex++)
        {
            const auto* record = verts->data.data() + vertexIndex * RAW_WORLD_VERTEX_SIZE;
            auto& vertex = world.vd.vertices[vertexIndex];
            float normal[3]{};
            float tangent[3]{};
            float binormal[3]{};
            float expectedBinormal[3]{};

            CopyFloat3(record, vertex.xyz);
            CopyFloat3(record + 12uz, normal);
            vertex.color.packed = ReadU32(record, 24uz);
            std::memcpy(vertex.texCoord, record + 28uz, sizeof(vertex.texCoord));
            std::memcpy(vertex.lmapCoord, record + 36uz, sizeof(vertex.lmapCoord));
            CopyFloat3(record + 44uz, tangent);
            CopyFloat3(record + 56uz, binormal);

            CrossProduct(normal, tangent, expectedBinormal);
            vertex.binormalSign = DotProduct(expectedBinormal, binormal) < 0.0f ? -1.0f : 1.0f;
            vertex.normal = PackRawBspUnitVec(normal);
            vertex.tangent = PackRawBspUnitVec(tangent);
        }

        SetWorldBoundsFromVertices(world);
        return {};
    }

    void PopulateSurfaceBounds(GfxWorld& world, GfxSurface& surface)
    {
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            surface.bounds[0][axis] = std::numeric_limits<float>::max();
            surface.bounds[1][axis] = std::numeric_limits<float>::lowest();
        }

        auto foundVertex = false;
        const auto firstIndex = surface.tris.baseIndex;
        const auto indexCount = static_cast<int>(surface.tris.triCount) * 3;
        if (world.indices && world.vd.vertices && firstIndex >= 0 && indexCount > 0 && firstIndex + indexCount <= world.indexCount)
        {
            for (auto indexOffset = 0; indexOffset < indexCount; indexOffset++)
            {
                const auto vertexIndex = surface.tris.firstVertex + world.indices[firstIndex + indexOffset];
                if (vertexIndex < 0 || static_cast<unsigned>(vertexIndex) >= world.vertexCount)
                    continue;

                const auto& vertex = world.vd.vertices[vertexIndex];
                for (auto axis = 0uz; axis < 3uz; axis++)
                {
                    surface.bounds[0][axis] = std::min(surface.bounds[0][axis], vertex.xyz[axis]);
                    surface.bounds[1][axis] = std::max(surface.bounds[1][axis], vertex.xyz[axis]);
                }
                foundVertex = true;
            }
        }

        if (!foundVertex)
        {
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                surface.bounds[0][axis] = world.mins[axis];
                surface.bounds[1][axis] = world.maxs[axis];
            }
        }
    }

    void ApplySurfaceLightmapRemap(
        GfxWorld& world, const GfxSurface& surface, const LightmapAtlasGroup& group, const unsigned packedSlot, std::vector<int>& vertexLightmapRemaps)
    {
        if (group.wideCount * group.highCount <= 1u || !world.indices || !world.vd.vertices)
            return;

        const auto firstIndex = surface.tris.baseIndex;
        const auto indexCount = static_cast<int>(surface.tris.triCount) * 3;
        if (firstIndex < 0 || indexCount <= 0 || firstIndex + indexCount > world.indexCount)
            return;

        const auto slotX = packedSlot % group.wideCount;
        const auto slotY = packedSlot / group.wideCount;
        const auto scaleU = LinkerFloat(1.0 / static_cast<double>(group.wideCount));
        const auto scaleV = LinkerFloat(1.0 / static_cast<double>(group.highCount));
        const auto offsetU = LinkerFloat(static_cast<double>(slotX) * scaleU);
        const auto offsetV = LinkerFloat(static_cast<double>(slotY) * scaleV);

        for (auto indexOffset = 0; indexOffset < indexCount; indexOffset++)
        {
            const auto vertexIndex = surface.tris.firstVertex + world.indices[firstIndex + indexOffset];
            if (vertexIndex < 0 || static_cast<unsigned>(vertexIndex) >= world.vertexCount)
                continue;

            // Raw BSP vertices are shared by all surfaces that reference them.
            // Applying the same atlas scale/offset repeatedly corrupts the UVs
            // and later dumps as black lightmap stripes in Radiant.
            auto& vertexRemap = vertexLightmapRemaps[vertexIndex];
            if (vertexRemap >= 0)
                continue;

            vertexRemap = static_cast<int>(packedSlot);
            auto& vertex = world.vd.vertices[vertexIndex];
            vertex.lmapCoord[0] = LinkerFloat(static_cast<double>(vertex.lmapCoord[0]) * scaleU + offsetU);
            vertex.lmapCoord[1] = LinkerFloat(static_cast<double>(vertex.lmapCoord[1]) * scaleV + offsetV);
        }
    }

    [[nodiscard]] BspLoadResult ApplyMagicPortalVertexCoords(GfxWorld& world, const GfxSurface& surface)
    {
        if (!surface.material || (surface.material->info.gameFlags & MATERIAL_GAME_FLAG_MAGIC_PORTAL) == 0u)
            return {};

        const auto triCount = static_cast<size_t>(surface.tris.triCount);
        const auto indexCount = triCount * 3uz;
        if (triCount == 0uz)
            return {};

        if (!world.indices || !world.vd.vertices || surface.tris.baseIndex < 0
            || static_cast<size_t>(surface.tris.baseIndex) > static_cast<size_t>(world.indexCount)
            || indexCount > static_cast<size_t>(world.indexCount) - static_cast<size_t>(surface.tris.baseIndex))
            return std::unexpected("magic portal surface index range is out of bounds");

        std::vector<size_t> fillId(triCount);
        std::vector<std::array<float, 3>> centerAccum(triCount);
        std::vector<float> centerWeight(triCount);
        for (auto triIndex = 0uz; triIndex < triCount; triIndex++)
            fillId[triIndex] = triIndex;

        // Stock R_SurfCalculateMagicPortalVerts groups connected triangles by
        // shared vertex, averages each connected component's xyz center, then
        // stores that center as texCoord.xy/lmapCoord.x with lmapCoord.y = 1.
        // These portal materials do not preserve authored UVs in the runtime
        // world and must be normalized this way to dump back to linker_pc form.
        auto changed = true;
        while (changed)
        {
            changed = false;
            for (auto leftTri = 0uz; leftTri < triCount; leftTri++)
            {
                std::array<int, 3> leftVerts{};
                for (auto triVertex = 0uz; triVertex < 3uz; triVertex++)
                    leftVerts[triVertex] = surface.tris.firstVertex + world.indices[surface.tris.baseIndex + static_cast<int>(leftTri * 3uz + triVertex)];

                for (auto rightTri = 0uz; rightTri < triCount; rightTri++)
                {
                    std::array<int, 3> rightVerts{};
                    for (auto triVertex = 0uz; triVertex < 3uz; triVertex++)
                        rightVerts[triVertex] = surface.tris.firstVertex + world.indices[surface.tris.baseIndex + static_cast<int>(rightTri * 3uz + triVertex)];

                    for (const auto leftVertex : leftVerts)
                    {
                        for (const auto rightVertex : rightVerts)
                        {
                            if (leftVertex != rightVertex || fillId[leftTri] == fillId[rightTri])
                                continue;

                            if (fillId[leftTri] >= fillId[rightTri])
                                fillId[leftTri] = fillId[rightTri];
                            else
                                fillId[rightTri] = fillId[leftTri];
                            changed = true;
                        }
                    }
                }
            }
        }

        for (auto triIndex = 0uz; triIndex < triCount; triIndex++)
        {
            const auto targetFill = fillId[triIndex];
            for (auto triVertex = 0uz; triVertex < 3uz; triVertex++)
            {
                const auto vertexIndex = surface.tris.firstVertex + world.indices[surface.tris.baseIndex + static_cast<int>(triIndex * 3uz + triVertex)];
                if (vertexIndex < 0 || static_cast<unsigned>(vertexIndex) >= world.vertexCount)
                    return std::unexpected("magic portal surface references invalid vertex");

                const auto& vertex = world.vd.vertices[vertexIndex];
                for (auto axis = 0uz; axis < 3uz; axis++)
                    centerAccum[targetFill][axis] = LinkerFloat(static_cast<double>(centerAccum[targetFill][axis]) + vertex.xyz[axis]);
                centerWeight[targetFill] = LinkerFloat(static_cast<double>(centerWeight[targetFill]) + 1.0);
            }
        }

        for (auto triIndex = 0uz; triIndex < triCount; triIndex++)
        {
            if (centerWeight[triIndex] <= 0.0f)
                continue;

            const auto scale = LinkerFloat(1.0 / static_cast<double>(centerWeight[triIndex]));
            for (auto axis = 0uz; axis < 3uz; axis++)
                centerAccum[triIndex][axis] = LinkerFloat(static_cast<double>(centerAccum[triIndex][axis]) * scale);
        }

        for (auto triIndex = 0uz; triIndex < triCount; triIndex++)
        {
            const auto sourceFill = fillId[triIndex];
            for (auto triVertex = 0uz; triVertex < 3uz; triVertex++)
            {
                const auto vertexIndex = surface.tris.firstVertex + world.indices[surface.tris.baseIndex + static_cast<int>(triIndex * 3uz + triVertex)];
                auto& vertex = world.vd.vertices[vertexIndex];
                vertex.texCoord[0] = centerAccum[sourceFill][0];
                vertex.texCoord[1] = centerAccum[sourceFill][1];
                vertex.lmapCoord[0] = centerAccum[sourceFill][2];
                vertex.lmapCoord[1] = 1.0f;
            }
        }

        return {};
    }

    struct RawWorldSurfaceIndexInfo
    {
        uint16_t materialIndex = 0u;
        uint8_t lightmapIndex = 0u;
        uint8_t reflectionProbeIndex = 0u;
        int firstIndex = 0;
        uint16_t indexCount = 0u;
    };

    [[nodiscard]] bool RawSurfaceMaterialsMatch(const RawWorldSurfaceIndexInfo& left,
                                                const RawWorldSurfaceIndexInfo& right,
                                                const size_t firstSurfaceIndex,
                                                const std::vector<std::string>& rawMaterialNames)
    {
        if (left.materialIndex == right.materialIndex)
            return true;

        if (left.materialIndex >= rawMaterialNames.size() || firstSurfaceIndex >= rawMaterialNames.size())
            return false;

        // linker_pc's R_LoadSurfaces fallback compares the candidate material
        // name to materialTable[firstSurfaceIndex], not to
        // materialTable[firstSurface.materialIndex]. This odd-looking offset is
        // visible in the decomp and is required to reproduce the canonical
        // runtime index-buffer order.
        return rawMaterialNames[left.materialIndex] == rawMaterialNames[firstSurfaceIndex];
    }

    [[nodiscard]] bool RawSurfaceIndexGroupsMatch(const RawWorldSurfaceIndexInfo& left,
                                                  const RawWorldSurfaceIndexInfo& right,
                                                  const size_t firstSurfaceIndex,
                                                  const std::vector<std::string>& rawMaterialNames)
    {
        return RawSurfaceMaterialsMatch(left, right, firstSurfaceIndex, rawMaterialNames) && left.reflectionProbeIndex == right.reflectionProbeIndex
               && left.lightmapIndex == right.lightmapIndex;
    }

    [[nodiscard]] BspLoadResult RewriteWorldIndicesLikeLinker(GfxWorld& world,
                                                              const std::vector<RawWorldSurfaceIndexInfo>& rawSurfaces,
                                                              const std::vector<std::string>& rawMaterialNames,
                                                              MemoryManager& memory)
    {
        if (rawSurfaces.empty())
            return {};

        if (!world.indices)
            return std::unexpected("world surfaces require an index lump");

        auto rewrittenIndexCount = 0uz;
        for (const auto& surface : rawSurfaces)
            rewrittenIndexCount += surface.indexCount;

        if (!FitsInt(rewrittenIndexCount))
            return std::unexpected("world index count is too large");

        std::vector<uint16_t> rewrittenIndices(rewrittenIndexCount);
        std::vector<bool> assigned(rawSurfaces.size());
        auto writeIndex = 0uz;

        // linker_pc does not keep the raw draw-index lump as-is. During
        // R_LoadSurfaces it walks raw surfaces in order, groups still-unwritten
        // surfaces by raw material name, raw reflection probe, and raw lightmap
        // page, and appends each raw index span into a canonical runtime index
        // buffer. The surface baseIndex values then point into this rewritten
        // buffer before R_SortSurfaces moves the surface records.
        auto spansInRecordOrder = true;
        for (auto i = 1uz; i < rawSurfaces.size() && spansInRecordOrder; i++)
            spansInRecordOrder = rawSurfaces[i - 1].firstIndex <= rawSurfaces[i].firstIndex;

        if (!spansInRecordOrder)
        {
            for (auto surfaceIndex = 0uz; surfaceIndex < rawSurfaces.size(); surfaceIndex++)
            {
                const auto& rawSurface = rawSurfaces[surfaceIndex];
                if (rawSurface.firstIndex < 0 || static_cast<size_t>(rawSurface.firstIndex) > static_cast<size_t>(world.indexCount)
                    || static_cast<size_t>(rawSurface.indexCount) > static_cast<size_t>(world.indexCount) - static_cast<size_t>(rawSurface.firstIndex))
                    return std::unexpected(std::format("world surface {} index range is out of bounds", surfaceIndex));

                world.dpvs.surfaces[surfaceIndex].tris.baseIndex = rawSurface.firstIndex;
            }

            return {};
        }

        for (auto firstSurface = 0uz; firstSurface < rawSurfaces.size(); firstSurface++)
        {
            if (assigned[firstSurface])
                continue;

            const auto& first = rawSurfaces[firstSurface];
            for (auto surfaceIndex = firstSurface; surfaceIndex < rawSurfaces.size(); surfaceIndex++)
            {
                if (assigned[surfaceIndex] || !RawSurfaceIndexGroupsMatch(rawSurfaces[surfaceIndex], first, firstSurface, rawMaterialNames))
                    continue;

                const auto& rawSurface = rawSurfaces[surfaceIndex];
                if (rawSurface.firstIndex < 0 || static_cast<size_t>(rawSurface.firstIndex) > static_cast<size_t>(world.indexCount)
                    || static_cast<size_t>(rawSurface.indexCount) > static_cast<size_t>(world.indexCount) - static_cast<size_t>(rawSurface.firstIndex))
                    return std::unexpected(std::format("world surface {} index range is out of bounds", surfaceIndex));

                if (writeIndex + rawSurface.indexCount > rewrittenIndices.size())
                    return std::unexpected("world index rewrite exceeded output size");

                std::memcpy(
                    &rewrittenIndices[writeIndex], &world.indices[rawSurface.firstIndex], static_cast<size_t>(rawSurface.indexCount) * sizeof(uint16_t));
                world.dpvs.surfaces[surfaceIndex].tris.baseIndex = static_cast<int>(writeIndex);
                assigned[surfaceIndex] = true;
                writeIndex += rawSurface.indexCount;
            }
        }

        if (writeIndex != rewrittenIndices.size())
            return std::unexpected("world index rewrite did not write every index");

        world.indexCount = static_cast<int>(rewrittenIndices.size());
        world.indices = memory.Alloc<uint16_t>(rewrittenIndices.size());
        if (world.indices && !rewrittenIndices.empty())
            std::memcpy(world.indices, rewrittenIndices.data(), rewrittenIndices.size() * sizeof(uint16_t));

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateWorldSurfaces(GfxWorld& world,
                                                      const IW3::d3dbsp::File& bsp,
                                                      const LightmapAtlasLayout& lightmapLayout,
                                                      const std::vector<XAssetInfo<Material>*>& materialDependencies,
                                                      MemoryManager& memory)
    {
        const auto* surfaces = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_TRI_SOUPS, LUMP_SIMPLE_TRI_SOUPS);
        if (!surfaces)
            return {};

        if (surfaces->data.size() % RAW_WORLD_SURFACE_SIZE != 0uz || !FitsInt(RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE)))
            return std::unexpected("world surface lump has funny size");

        world.surfaceCount = static_cast<int>(RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE));
        world.dpvs.staticSurfaceCount = static_cast<unsigned>(world.surfaceCount);
        world.dpvs.staticSurfaceCountNoDecal = static_cast<unsigned>(world.surfaceCount);
        world.dpvs.litSurfsBegin = 0u;
        world.dpvs.litSurfsEnd = static_cast<unsigned>(world.surfaceCount);
        world.dpvs.surfaces = AllocZeroed<GfxSurface>(memory, world.surfaceCount);
        std::vector<int> vertexLightmapRemaps(world.vertexCount, -1);
        std::vector<RawWorldSurfaceIndexInfo> rawSurfaceIndexInfo(static_cast<size_t>(world.surfaceCount));
        auto rawMaterialNamesResult = RawWorldMaterialNames(bsp);
        if (!rawMaterialNamesResult)
            return std::unexpected(std::move(rawMaterialNamesResult.error()));
        auto rawMaterialNames = std::move(*rawMaterialNamesResult);

        for (auto surfaceIndex = 0uz; surfaceIndex < static_cast<size_t>(world.surfaceCount); surfaceIndex++)
        {
            const auto* record = surfaces->data.data() + surfaceIndex * RAW_WORLD_SURFACE_SIZE;
            auto& surface = world.dpvs.surfaces[surfaceIndex];
            const auto materialIndex = ReadU16(record);
            if (materialIndex >= materialDependencies.size() || !materialDependencies[materialIndex])
                return std::unexpected(std::format("world surface {} references missing render material index {}", surfaceIndex, materialIndex));

            surface.material = materialDependencies[materialIndex]->Asset();

            const auto rawLightmapIndex = std::to_integer<unsigned>(record[2]);
            surface.lightmapIndex = static_cast<char>(rawLightmapIndex);
            surface.reflectionProbeIndex = static_cast<char>(std::to_integer<unsigned char>(record[3]));
            surface.primaryLightIndex = static_cast<char>(std::to_integer<unsigned char>(record[4]));
            surface.flags = static_cast<char>(std::to_integer<unsigned char>(record[5]));
            surface.tris.vertexLayerData = ReadI32(record, 8uz);
            surface.tris.firstVertex = ReadI32(record, 12uz);
            surface.tris.vertexCount = ReadU16(record, 16uz);
            surface.tris.triCount = static_cast<uint16_t>(ReadU16(record, 18uz) / 3u);
            surface.tris.baseIndex = -1;

            rawSurfaceIndexInfo[surfaceIndex].materialIndex = materialIndex;
            rawSurfaceIndexInfo[surfaceIndex].lightmapIndex = static_cast<uint8_t>(rawLightmapIndex);
            rawSurfaceIndexInfo[surfaceIndex].reflectionProbeIndex = U8(surface.reflectionProbeIndex);
            rawSurfaceIndexInfo[surfaceIndex].firstIndex = ReadI32(record, 20uz);
            rawSurfaceIndexInfo[surfaceIndex].indexCount = ReadU16(record, 18uz);
        }

        auto rewriteResult = RewriteWorldIndicesLikeLinker(world, rawSurfaceIndexInfo, rawMaterialNames, memory);
        if (!rewriteResult)
            return std::unexpected(std::move(rewriteResult.error()));

        for (auto surfaceIndex = 0uz; surfaceIndex < static_cast<size_t>(world.surfaceCount); surfaceIndex++)
        {
            auto& surface = world.dpvs.surfaces[surfaceIndex];
            const auto rawLightmapIndex = rawSurfaceIndexInfo[surfaceIndex].lightmapIndex;
            if (rawLightmapIndex != SKY_LIGHTMAP_INDEX && rawLightmapIndex < lightmapLayout.atlasIndexForRawPage.size())
            {
                const auto atlasIndex = lightmapLayout.atlasIndexForRawPage[rawLightmapIndex];
                const auto packedSlot = lightmapLayout.packedSlotForRawPage[rawLightmapIndex];
                if (atlasIndex < lightmapLayout.groups.size())
                {
                    // Raw BSP surfaces reference original lightmap pages. The
                    // linker replaces that with the merged runtime atlas index
                    // and folds the original page slot into vertex lmap UVs.
                    surface.lightmapIndex = static_cast<char>(atlasIndex);
                    ApplySurfaceLightmapRemap(world, surface, lightmapLayout.groups[atlasIndex], packedSlot, vertexLightmapRemaps);
                }
            }

            auto portalResult = ApplyMagicPortalVertexCoords(world, surface);
            if (!portalResult)
                return std::unexpected(std::move(portalResult.error()));

            PopulateSurfaceBounds(world, surface);
        }

        if (world.surfaceCount > 0)
        {
            std::memcpy(world.mins, world.dpvs.surfaces[0].bounds[0], sizeof(world.mins));
            std::memcpy(world.maxs, world.dpvs.surfaces[0].bounds[1], sizeof(world.maxs));
            for (auto surfaceIndex = 0; surfaceIndex < world.surfaceCount; surfaceIndex++)
            {
                const auto& surface = world.dpvs.surfaces[surfaceIndex];
                for (auto axis = 0uz; axis < 3uz; axis++)
                {
                    world.mins[axis] = std::min(world.mins[axis], surface.bounds[0][axis]);
                    world.maxs[axis] = std::max(world.maxs[axis], surface.bounds[1][axis]);
                }
            }
        }
        else
        {
            for (auto axis = 0uz; axis < 3uz; axis++)
                world.mins[axis] = world.maxs[axis] = 0.0f;
        }

        return {};
    }

    void PopulateWorldMaterialMemory(GfxWorld& world, MemoryManager& memory)
    {
        struct MaterialUsage
        {
            Material* material = nullptr;
            int memory = 0;
            std::vector<int> firstVertices;
        };

        std::array<MaterialUsage, MATERIAL_USAGE_HASH_SIZE> usages;
        std::array<Material*, MATERIAL_USAGE_HASH_SIZE> materialHashTable{};
        if (!world.dpvs.surfaces || world.surfaceCount <= 0)
            return;

        for (auto surfaceIndex = 0; surfaceIndex < world.surfaceCount; surfaceIndex++)
        {
            const auto& surface = world.dpvs.surfaces[surfaceIndex];
            auto* material = surface.material;
            const auto materialHashIndex = MaterialHashIndex(materialHashTable, material);
            if (!materialHashIndex)
                continue;

            auto& usage = usages[*materialHashIndex];
            usage.material = material;
            // R_MaterialUsage accounts for the surface header, index payload,
            // and a fixed per-surface cost. Vertex data is charged once for
            // each unique firstVertex used by that material.
            usage.memory += static_cast<int>(6u * surface.tris.triCount + 16u + 48u);

            const auto existingVertexRange = std::find(usage.firstVertices.begin(), usage.firstVertices.end(), surface.tris.firstVertex);
            if (existingVertexRange == usage.firstVertices.end())
            {
                usage.firstVertices.emplace_back(surface.tris.firstVertex);
                usage.memory += 44 * surface.tris.vertexCount;
            }
        }

        auto materialMemoryCount = 0uz;
        for (const auto& usage : usages)
        {
            if (usage.memory != 0)
                materialMemoryCount++;
        }

        if (materialMemoryCount == 0uz)
            return;

        world.materialMemoryCount = static_cast<int>(materialMemoryCount);
        world.materialMemory = AllocZeroed<MaterialMemory>(memory, materialMemoryCount);

        auto outIndex = 0uz;
        for (const auto& usage : usages)
        {
            if (usage.memory == 0)
                continue;

            world.materialMemory[outIndex].material = usage.material;
            world.materialMemory[outIndex].memory = usage.memory;
            outIndex++;
        }

        std::sort(world.materialMemory,
                  world.materialMemory + materialMemoryCount,
                  [](const MaterialMemory& lhs, const MaterialMemory& rhs)
                  {
                      return std::string_view(lhs.material->info.name) < std::string_view(rhs.material->info.name);
                  });
    }

    [[nodiscard]] BspLoadResult PopulateWorldVertexLayerData(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* vertexLayerData = bsp.GetLump(LUMP_VERTEX_LAYER_DATA);
        if (UsesSimpleWorldGeometry(bsp) || !vertexLayerData || vertexLayerData->data.empty())
        {
            // linker_pc only copies LUMP_VERTEX_LAYER_DATA for the layered
            // geometry path. Simple/unlayered BSP geometry uses a 4-byte dummy
            // layer buffer even when the raw file still contains lump 42.
            world.vertexLayerDataSize = 4u;
            world.vld.data = AllocZeroed<char>(memory, world.vertexLayerDataSize);
            if (vertexLayerData && vertexLayerData->data.size() == world.vertexLayerDataSize)
                std::memcpy(world.vld.data, vertexLayerData->data.data(), world.vertexLayerDataSize);
            return {};
        }

        if (!FitsUnsigned(vertexLayerData->data.size()))
            return std::unexpected("vertex layer data lump is too large");

        world.vertexLayerDataSize = static_cast<unsigned>(vertexLayerData->data.size());
        world.vld.data = AllocCopy<char>(memory, vertexLayerData->data);
        return {};
    }

    [[nodiscard]] XAssetInfo<GfxImage>*
        AddGeneratedImage(AssetCreationContext& context, AssetRegistration<AssetGfxWorld>& registration, const std::string& imageName, GfxImage* image)
    {
        auto* imageInfo = context.AddAsset<AssetImage>(imageName, image);
        if (imageInfo)
            registration.AddDependency(imageInfo);
        return imageInfo;
    }

    [[nodiscard]] std::string LightmapImageName(const unsigned lightmapIndex, const std::string_view suffix)
    {
        return std::format("*lightmap{}_{}", lightmapIndex, suffix);
    }

    void CopyPrimaryLightmapRawPageToAtlas(std::vector<std::byte>& out, const std::byte* page, const LightmapAtlasGroup& group, const unsigned packedSlot)
    {
        const auto atlasWidth = static_cast<size_t>(group.wideCount) * LIGHTMAP_PRIMARY_RAW_WIDTH;
        const auto slotX = packedSlot % group.wideCount;
        const auto slotY = packedSlot / group.wideCount;
        const auto* source = page + LIGHTMAP_SECONDARY_RAW_PAGE_SIZE;
        const auto destinationX = static_cast<size_t>(slotX) * LIGHTMAP_PRIMARY_RAW_WIDTH;
        const auto destinationY = static_cast<size_t>(slotY) * LIGHTMAP_PRIMARY_RAW_HEIGHT;

        for (auto row = 0u; row < LIGHTMAP_PRIMARY_RAW_HEIGHT; row++)
        {
            const auto destinationOffset = (destinationY + row) * atlasWidth + destinationX;
            std::memcpy(out.data() + destinationOffset, source + static_cast<size_t>(row) * LIGHTMAP_PRIMARY_RAW_WIDTH, LIGHTMAP_PRIMARY_RAW_WIDTH);
        }
    }

    void CopySecondaryLightmapRawPageToAtlas(std::vector<std::byte>& out, const std::byte* page, const LightmapAtlasGroup& group, const unsigned packedSlot)
    {
        const auto atlasStride = static_cast<size_t>(group.wideCount) * LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE;
        const auto slotX = packedSlot % group.wideCount;
        const auto slotY = packedSlot / group.wideCount;
        const auto destinationX = static_cast<size_t>(slotX) * LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE;
        constexpr auto rowSize = static_cast<size_t>(LIGHTMAP_SECONDARY_RAW_WIDTH) * LIGHTMAP_SECONDARY_PIXEL_SIZE;

        // Runtime secondary lightmaps keep all page top halves first, followed
        // by all bottom halves. This is the inverse of the raw page layout.
        for (auto row = 0u; row < LIGHTMAP_SECONDARY_HALF_HEIGHT; row++)
        {
            const auto destinationY = static_cast<size_t>(slotY) * LIGHTMAP_SECONDARY_HALF_HEIGHT + row;
            const auto destinationOffset = destinationY * atlasStride + destinationX;
            std::memcpy(out.data() + destinationOffset, page + static_cast<size_t>(row) * rowSize, rowSize);
        }

        for (auto row = 0u; row < LIGHTMAP_SECONDARY_HALF_HEIGHT; row++)
        {
            const auto destinationY = static_cast<size_t>(group.highCount + slotY) * LIGHTMAP_SECONDARY_HALF_HEIGHT + row;
            const auto destinationOffset = destinationY * atlasStride + destinationX;
            const auto sourceOffset = static_cast<size_t>(LIGHTMAP_SECONDARY_HALF_HEIGHT + row) * rowSize;
            std::memcpy(out.data() + destinationOffset, page + sourceOffset, rowSize);
        }
    }

    [[nodiscard]] bool IsUniformReflectionProbePixels(const std::byte* source, const uint8_t b, const uint8_t g, const uint8_t r, const uint8_t a)
    {
        const auto pixelCount = REFLECTION_PROBE_RAW_DATA_SIZE / sizeof(uint32_t);
        for (auto pixelIndex = 0uz; pixelIndex < pixelCount; pixelIndex++)
        {
            const auto* pixel = source + pixelIndex * sizeof(uint32_t);
            if (std::to_integer<uint8_t>(pixel[0]) != b || std::to_integer<uint8_t>(pixel[1]) != g || std::to_integer<uint8_t>(pixel[2]) != r
                || std::to_integer<uint8_t>(pixel[3]) != a)
            {
                return false;
            }
        }

        return true;
    }

    [[nodiscard]] bool IsPlaceholderReflectionProbePixels(const std::byte* source)
    {
        return IsUniformReflectionProbePixels(source, 0u, 0u, 0u, 0u) || IsUniformReflectionProbePixels(source, 0x48u, 0x48u, 0x48u, 0u);
    }

    void FillDefaultAuthoredReflectionProbePixels(char* out)
    {
        const auto pixelCount = REFLECTION_PROBE_RAW_DATA_SIZE / sizeof(uint32_t);
        for (auto pixelIndex = 0uz; pixelIndex < pixelCount; pixelIndex++)
        {
            auto* pixel = out + pixelIndex * sizeof(uint32_t);
            pixel[0] = 0;
            pixel[1] = 0;
            pixel[2] = static_cast<char>(0xFF);
            pixel[3] = static_cast<char>(0xFF);
        }
    }

    [[nodiscard]] BspLoadValue<std::pair<std::vector<std::byte>, std::vector<std::byte>>> BuildLightmapAtlasImages(const IW3::d3dbsp::Lump& lightmaps,
                                                                                                                   const LightmapAtlasGroup& group,
                                                                                                                   const std::vector<GfxLightDef*>& lightDefs,
                                                                                                                   ISearchPath& searchPath)
    {
        const auto primaryAtlasSize =
            static_cast<size_t>(group.wideCount) * LIGHTMAP_PRIMARY_RAW_WIDTH * static_cast<size_t>(group.highCount) * LIGHTMAP_PRIMARY_RAW_HEIGHT;
        const auto secondaryAtlasSize = static_cast<size_t>(group.wideCount) * LIGHTMAP_SECONDARY_RAW_WIDTH * LIGHTMAP_SECONDARY_PIXEL_SIZE
                                        * static_cast<size_t>(group.highCount) * LIGHTMAP_SECONDARY_RAW_HEIGHT;

        std::vector<std::byte> primary(primaryAtlasSize);
        std::vector<std::byte> secondary(secondaryAtlasSize);

        for (auto packedSlot = 0uz; packedSlot < group.rawPageForPackedSlot.size(); packedSlot++)
        {
            const auto rawPage = group.rawPageForPackedSlot[packedSlot];
            const auto* page = lightmaps.data.data() + static_cast<size_t>(rawPage) * LIGHTMAP_RAW_PAGE_SIZE;
            CopySecondaryLightmapRawPageToAtlas(secondary, page, group, static_cast<unsigned>(packedSlot));
            CopyPrimaryLightmapRawPageToAtlas(primary, page, group, static_cast<unsigned>(packedSlot));
        }

        auto attenuationResult = ApplyLightDefAttenuationImages(secondary, group, lightDefs, searchPath);
        if (!attenuationResult)
            return std::unexpected(std::move(attenuationResult.error()));

        return std::make_pair(std::move(primary), std::move(secondary));
    }

    [[nodiscard]] BspLoadResult PopulateWorldLightmaps(GfxWorld& world,
                                                       const IW3::d3dbsp::File& bsp,
                                                       const LightmapAtlasLayout& lightmapLayout,
                                                       const std::vector<GfxLightDef*>& lightDefs,
                                                       ISearchPath& searchPath,
                                                       AssetCreationContext& context,
                                                       AssetRegistration<AssetGfxWorld>& registration,
                                                       MemoryManager& memory)
    {
        const auto* lightmaps = bsp.GetLump(LUMP_LIGHTMAPS);
        if (!lightmaps || lightmaps->data.empty())
            return {};

        if (lightmaps->data.size() % LIGHTMAP_RAW_PAGE_SIZE != 0uz || !FitsInt(lightmaps->data.size() / LIGHTMAP_RAW_PAGE_SIZE))
            return std::unexpected("lightmap lump has funny size");

        const auto pageCount = static_cast<unsigned>(lightmaps->data.size() / LIGHTMAP_RAW_PAGE_SIZE);
        if (pageCount != lightmapLayout.rawPageCount)
            return std::unexpected("lightmap atlas layout does not match lightmap lump");

        world.lightmapCount = static_cast<int>(lightmapLayout.groups.size());
        world.lightmaps = AllocZeroed<GfxLightmapArray>(memory, lightmapLayout.groups.size());
        // These arrays are runtime handles. The fastfile DB loader only
        // allocates them when the serialized pointers are non-null; R_LoadWorld
        // fills them from the generated lightmap images after loading.
        world.lightmapPrimaryTextures = AllocZeroed<GfxTexture>(memory, lightmapLayout.groups.size());
        world.lightmapSecondaryTextures = AllocZeroed<GfxTexture>(memory, lightmapLayout.groups.size());

        for (auto lightmapIndex = 0uz; lightmapIndex < lightmapLayout.groups.size(); lightmapIndex++)
        {
            const auto& group = lightmapLayout.groups[lightmapIndex];
            auto atlasImages = BuildLightmapAtlasImages(*lightmaps, group, lightDefs, searchPath);
            if (!atlasImages)
                return std::unexpected(std::move(atlasImages.error()));

            const auto& primaryPixels = atlasImages->first;
            const auto& secondaryPixels = atlasImages->second;
            const auto primaryName = LightmapImageName(static_cast<unsigned>(lightmapIndex), "primary");
            const auto secondaryName = LightmapImageName(static_cast<unsigned>(lightmapIndex), "secondary");
            constexpr auto lightmapFlags = static_cast<char>(image::iwi6::IMG_FLAG_NOMIPMAPS);

            auto* primary = CreateGeneratedImage(memory,
                                                 primaryName,
                                                 MAPTYPE_2D,
                                                 TS_FUNCTION,
                                                 IMG_CATEGORY_LIGHTMAP,
                                                 static_cast<uint16_t>(group.wideCount * LIGHTMAP_PRIMARY_RAW_WIDTH),
                                                 static_cast<uint16_t>(group.highCount * LIGHTMAP_PRIMARY_RAW_HEIGHT),
                                                 1u,
                                                 oat::D3DFMT_L8,
                                                 lightmapFlags,
                                                 primaryPixels.data(),
                                                 primaryPixels.size());
            auto* secondary = CreateGeneratedImage(memory,
                                                   secondaryName,
                                                   MAPTYPE_2D,
                                                   TS_FUNCTION,
                                                   IMG_CATEGORY_LIGHTMAP,
                                                   static_cast<uint16_t>(group.wideCount * LIGHTMAP_SECONDARY_RAW_WIDTH),
                                                   static_cast<uint16_t>(group.highCount * LIGHTMAP_SECONDARY_RAW_HEIGHT),
                                                   1u,
                                                   oat::D3DFMT_A8R8G8B8,
                                                   lightmapFlags,
                                                   secondaryPixels.data(),
                                                   secondaryPixels.size());

            auto* primaryInfo = AddGeneratedImage(context, registration, primaryName, primary);
            auto* secondaryInfo = AddGeneratedImage(context, registration, secondaryName, secondary);
            if (!primaryInfo || !secondaryInfo)
                return std::unexpected("could not register generated lightmap image");

            world.lightmaps[lightmapIndex].primary = primaryInfo->Asset();
            world.lightmaps[lightmapIndex].secondary = secondaryInfo->Asset();
        }

        return {};
    }

    [[nodiscard]] std::vector<ReflectionProbeColorCorrection> LoadReflectionProbeColorCorrections(ISearchPath& searchPath)
    {
        std::vector<ReflectionProbeColorCorrection> corrections;

        if (const auto file = searchPath.Open("reflections/reflections.csv"); file.IsOpen())
        {
            std::string line;
            std::getline(*file.m_stream, line);
            while (std::getline(*file.m_stream, line))
            {
                std::vector<std::string> columns;
                std::istringstream lineStream(line);
                for (std::string column; std::getline(lineStream, column, ',');)
                    columns.emplace_back(column);

                if (columns.size() < 5uz || columns[0].empty())
                    continue;

                corrections.push_back({
                    .name = columns[0],
                    .blackLevel = std::strtof(columns[1].c_str(), nullptr),
                    .whiteLevel = std::strtof(columns[2].c_str(), nullptr),
                    .gamma = std::strtof(columns[3].c_str(), nullptr),
                    .saturation = std::strtof(columns[4].c_str(), nullptr),
                });
            }
        }

        if (corrections.empty())
            corrections.emplace_back(d3dbsp::KnownReflectionProbeColorCorrections().front());

        return corrections;
    }

    [[nodiscard]] const ReflectionProbeColorCorrection& FindReflectionProbeColorCorrection(const std::vector<ReflectionProbeColorCorrection>& corrections,
                                                                                           const std::byte* nameData)
    {
        const auto* nameBegin = reinterpret_cast<const char*>(nameData);
        std::string_view name(nameBegin, std::find(nameBegin, nameBegin + REFLECTION_PROBE_NAME_SIZE, '\0'));
        if (name.empty())
            name = "default";

        const auto found = std::ranges::find_if(corrections,
                                                [name](const ReflectionProbeColorCorrection& correction)
                                                {
                                                    return utils::StringEqualsIgnoreCase(correction.name, name);
                                                });

        return found != corrections.end() ? *found : corrections.front();
    }

    void CopyTransformedReflectionProbePixels(char* out, const std::byte* source, const ReflectionProbeColorCorrection& correction)
    {
        // cod4map can emit placeholder probe pixels when reflections were not
        // generated. linker_pc normalizes those authored probes to an opaque
        // blue fallback image; preserving/color-correcting the placeholder would
        // produce black probes and a non-canonical d3dbsp after dumping.
        if (IsPlaceholderReflectionProbePixels(source))
        {
            FillDefaultAuthoredReflectionProbePixels(out);
            return;
        }

        const auto pixelCount = REFLECTION_PROBE_RAW_DATA_SIZE / sizeof(uint32_t);
        for (auto pixelIndex = 0uz; pixelIndex < pixelCount; pixelIndex++)
        {
            const auto* pixel = source + pixelIndex * sizeof(uint32_t);
            const auto transformed = TransformReflectionProbeColor(
                correction, std::to_integer<uint8_t>(pixel[0]), std::to_integer<uint8_t>(pixel[1]), std::to_integer<uint8_t>(pixel[2]));
            std::memcpy(out + pixelIndex * sizeof(uint32_t), &transformed, sizeof(transformed));
        }
    }

    [[nodiscard]] BspLoadResult CreateDefaultReflectionProbe(GfxWorld& world,
                                                             const ReflectionProbeColorCorrection& correction,
                                                             AssetCreationContext& context,
                                                             AssetRegistration<AssetGfxWorld>& registration,
                                                             MemoryManager& memory)
    {
        auto* image = CreateGeneratedImage(memory,
                                           "*reflection_probe0",
                                           MAPTYPE_CUBE,
                                           TS_FUNCTION,
                                           IMG_CATEGORY_AUTO_GENERATED,
                                           REFLECTION_PROBE_SIZE,
                                           REFLECTION_PROBE_SIZE,
                                           1u,
                                           oat::D3DFMT_A8R8G8B8,
                                           static_cast<char>(image::iwi6::IMG_FLAG_CUBEMAP),
                                           nullptr,
                                           REFLECTION_PROBE_RAW_DATA_SIZE);

        // R_CreateDefaultProbe fills the raw probe with 0xFFFF0000 pixels, then
        // runs it through the same reflection image generation path as authored
        // probes. In raw byte order that is RGB 0,0,255.
        const auto transformed = TransformReflectionProbeColor(correction, 0u, 0u, 255u);
        for (auto pixelOffset = 0uz; pixelOffset < REFLECTION_PROBE_RAW_DATA_SIZE; pixelOffset += sizeof(uint32_t))
            std::memcpy(image->texture.loadDef->data + pixelOffset, &transformed, sizeof(transformed));

        auto* imageInfo = AddGeneratedImage(context, registration, image->name, image);
        if (!imageInfo)
            return std::unexpected("could not register generated default reflection probe image");

        world.reflectionProbes[0].reflectionImage = imageInfo->Asset();
        return {};
    }

    [[nodiscard]] std::unordered_map<size_t, std::vector<char>> LoadUncorrectedReflectionProbes(ISearchPath& searchPath, const std::string& bspName)
    {
        std::unordered_map<size_t, std::vector<char>> probes;

        const auto file = searchPath.Open(std::format("{}.probes", bspName));
        if (!file.IsOpen())
            return probes;

        while (true)
        {
            uint32_t probeIndex;
            std::vector<char> pixels(REFLECTION_PROBE_RAW_DATA_SIZE);
            file.m_stream->read(reinterpret_cast<char*>(&probeIndex), sizeof(probeIndex));
            file.m_stream->read(pixels.data(), static_cast<std::streamsize>(pixels.size()));
            if (!*file.m_stream)
                break;

            probes.insert_or_assign(probeIndex, std::move(pixels));
        }

        return probes;
    }

    [[nodiscard]] BspLoadResult PopulateWorldReflectionProbes(GfxWorld& world,
                                                              const IW3::d3dbsp::File& bsp,
                                                              ISearchPath& searchPath,
                                                              AssetCreationContext& context,
                                                              AssetRegistration<AssetGfxWorld>& registration,
                                                              MemoryManager& memory)
    {
        const auto corrections = LoadReflectionProbeColorCorrections(searchPath);
        const auto uncorrectedProbes = LoadUncorrectedReflectionProbes(searchPath, world.name ? world.name : "");
        const std::array<std::byte, REFLECTION_PROBE_NAME_SIZE> noName{};
        const auto& defaultCorrection = FindReflectionProbeColorCorrection(corrections, noName.data());

        const auto* reflectionProbes = bsp.GetLump(LUMP_REFLECTION_PROBES);
        if (!reflectionProbes || reflectionProbes->data.empty())
        {
            world.reflectionProbeCount = 1u;
            world.reflectionProbes = AllocZeroed<GfxReflectionProbe>(memory, 1uz);
            world.reflectionProbeTextures = AllocZeroed<GfxTexture>(memory, 1uz);
            return CreateDefaultReflectionProbe(world, defaultCorrection, context, registration, memory);
        }

        if (reflectionProbes->data.size() % REFLECTION_PROBE_RECORD_SIZE != 0uz
            || !FitsUnsigned(reflectionProbes->data.size() / REFLECTION_PROBE_RECORD_SIZE + 1uz))
            return std::unexpected("reflection-probe lump has funny size");

        const auto rawProbeCount = reflectionProbes->data.size() / REFLECTION_PROBE_RECORD_SIZE;
        world.reflectionProbeCount = static_cast<unsigned>(rawProbeCount + 1uz);
        world.reflectionProbes = AllocZeroed<GfxReflectionProbe>(memory, world.reflectionProbeCount);
        // The fastfile DB loader only allocates this runtime array when the
        // serialized pointer is non-null. R_LoadWorld then fills it from each
        // probe image's basemap after the world has been loaded.
        world.reflectionProbeTextures = AllocZeroed<GfxTexture>(memory, world.reflectionProbeCount);

        auto defaultProbeResult = CreateDefaultReflectionProbe(world, defaultCorrection, context, registration, memory);
        if (!defaultProbeResult)
            return std::unexpected(std::move(defaultProbeResult.error()));

        for (auto rawProbeIndex = 0uz; rawProbeIndex < rawProbeCount; rawProbeIndex++)
        {
            const auto probeIndex = rawProbeIndex + 1uz;
            const auto* record = reflectionProbes->data.data() + rawProbeIndex * REFLECTION_PROBE_RECORD_SIZE;
            auto& probe = world.reflectionProbes[probeIndex];
            CopyFloat3(record, probe.origin);

            const auto imageName = std::format("*reflection_probe{}", probeIndex);
            auto* image = CreateGeneratedImage(memory,
                                               imageName,
                                               MAPTYPE_CUBE,
                                               TS_FUNCTION,
                                               IMG_CATEGORY_AUTO_GENERATED,
                                               REFLECTION_PROBE_SIZE,
                                               REFLECTION_PROBE_SIZE,
                                               1u,
                                               oat::D3DFMT_A8R8G8B8,
                                               static_cast<char>(image::iwi6::IMG_FLAG_CUBEMAP),
                                               nullptr,
                                               REFLECTION_PROBE_RAW_DATA_SIZE);
            if (const auto uncorrected = uncorrectedProbes.find(probeIndex); uncorrected != uncorrectedProbes.end())
                std::memcpy(image->texture.loadDef->data, uncorrected->second.data(), REFLECTION_PROBE_RAW_DATA_SIZE);
            else
            {
                const auto& correction = FindReflectionProbeColorCorrection(corrections, record + sizeof(float) * 3uz);
                CopyTransformedReflectionProbePixels(image->texture.loadDef->data, record + sizeof(float) * 3uz + REFLECTION_PROBE_NAME_SIZE, correction);
            }

            auto* imageInfo = AddGeneratedImage(context, registration, imageName, image);
            if (!imageInfo)
                return std::unexpected("could not register generated reflection probe image");

            probe.reflectionImage = imageInfo->Asset();
        }

        return {};
    }

    [[nodiscard]] int CellForPoint(const GfxWorld& world, const float (&origin)[3])
    {
        if (!world.dpvsPlanes.nodes || !world.dpvsPlanes.planes || world.dpvsPlanes.cellCount <= 0)
            return -1;

        const auto cellCountPlusOne = world.dpvsPlanes.cellCount + 1;
        auto* node = world.dpvsPlanes.nodes;
        while (true)
        {
            const auto cellValue = static_cast<int>(node[0]);
            const auto planeIndex = cellValue - cellCountPlusOne;
            if (planeIndex < 0)
                return cellValue - 1;

            if (planeIndex >= world.planeCount)
                return -1;

            const auto& plane = world.dpvsPlanes.planes[planeIndex];
            const auto dist = origin[0] * plane.normal[0] + origin[1] * plane.normal[1] + origin[2] * plane.normal[2] - plane.dist;
            node += dist <= 0.0f ? node[1] : 2u;
        }
    }

    [[nodiscard]] float DistanceSquared(const float (&left)[3], const float (&right)[3])
    {
        const auto x = left[0] - right[0];
        const auto y = left[1] - right[1];
        const auto z = left[2] - right[2];
        return x * x + y * y + z * z;
    }

    [[nodiscard]] unsigned FindNearestReflectionProbe(const GfxWorld& world, const float (&origin)[3])
    {
        auto bestProbe = 0u;
        auto bestProbeDist = std::numeric_limits<float>::max();

        // Probe 0 is the generated default. The linker only falls back to it
        // when there are no authored probes.
        for (auto probeIndex = 1u; probeIndex < world.reflectionProbeCount; probeIndex++)
        {
            const auto testProbeDist = DistanceSquared(origin, world.reflectionProbes[probeIndex].origin);
            if (testProbeDist < bestProbeDist)
            {
                bestProbeDist = testProbeDist;
                bestProbe = probeIndex;
            }
        }

        return bestProbe;
    }

    [[nodiscard]] unsigned FindNearestReflectionProbeInCell(const GfxWorld& world, const GfxCell& cell, const float (&origin)[3])
    {
        if (cell.reflectionProbeCount <= 0 || !cell.reflectionProbes)
            return FindNearestReflectionProbe(world, origin);

        auto bestProbe = 0u;
        auto bestProbeDist = std::numeric_limits<float>::max();
        for (auto cellProbeIndex = 0; cellProbeIndex < cell.reflectionProbeCount; cellProbeIndex++)
        {
            const auto probeIndex = static_cast<unsigned>(static_cast<unsigned char>(cell.reflectionProbes[cellProbeIndex]));
            if (probeIndex >= world.reflectionProbeCount)
                continue;

            const auto testProbeDist = DistanceSquared(origin, world.reflectionProbes[probeIndex].origin);
            if (testProbeDist < bestProbeDist)
            {
                bestProbeDist = testProbeDist;
                bestProbe = probeIndex;
            }
        }

        return bestProbe;
    }

    [[nodiscard]] unsigned CalcReflectionProbeIndex(const GfxWorld& world, const float (&origin)[3])
    {
        const auto cellIndex = CellForPoint(world, origin);
        if (cellIndex < 0 || cellIndex >= world.dpvsPlanes.cellCount || !world.cells)
            return FindNearestReflectionProbe(world, origin);

        return FindNearestReflectionProbeInCell(world, world.cells[cellIndex], origin);
    }

    void PopulateWorldStaticModelReflectionProbes(GfxWorld& world)
    {
        if (world.reflectionProbeCount == 0u || !world.reflectionProbes || world.dpvs.smodelCount == 0u || !world.dpvs.smodelInsts
            || !world.dpvs.smodelDrawInsts)
            return;

        for (auto smodelIndex = 0u; smodelIndex < world.dpvs.smodelCount; smodelIndex++)
        {
            const auto& smodelInst = world.dpvs.smodelInsts[smodelIndex];
            float center[3]{
                (smodelInst.mins[0] + smodelInst.maxs[0]) * 0.5f,
                (smodelInst.mins[1] + smodelInst.maxs[1]) * 0.5f,
                (smodelInst.mins[2] + smodelInst.maxs[2]) * 0.5f,
            };

            world.dpvs.smodelDrawInsts[smodelIndex].reflectionProbeIndex = static_cast<char>(CalcReflectionProbeIndex(world, center));
        }
    }

    void FillLightGridBasisColors(GfxLightGridColors& colors)
    {
        constexpr auto STEP = 0.6666666865348816;

        auto* out = reinterpret_cast<unsigned char*>(&colors);
        auto sampleIndex = 0uz;
        for (auto i = 0; i < 4; i++)
        {
            const auto z = static_cast<float>(i * STEP - 1.0);
            for (auto j = 0; j < 4; j++)
            {
                const auto y = static_cast<float>(j * STEP - 1.0);
                for (auto k = 0; k < 4; k++)
                {
                    if (k >= 1 && k <= 2 && j >= 1 && j <= 2 && i >= 1 && i <= 2)
                        continue;

                    const auto x = static_cast<float>(STEP * k - 1.0);
                    const auto third = static_cast<double>(z) * 0.3333333432674408;
                    const auto a = static_cast<float>(0.4714045226573944 * x + y * 0.0 + third);
                    const auto sixth = static_cast<double>(x) * -0.2357022613286972;
                    const auto b = static_cast<float>(y * 0.4082482755184174 + sixth + third);
                    const auto c = static_cast<float>(third + sixth - y * 0.4082482755184174);

                    auto largest = std::abs(c);
                    if (static_cast<float>(std::abs(b) - largest) >= 0.0f)
                        largest = std::abs(b);
                    if (static_cast<float>(std::abs(a) - largest) >= 0.0f)
                        largest = std::abs(a);

                    const auto scale = static_cast<float>(1.0 / largest);
                    for (const auto component : {a, b, c})
                    {
                        const auto scaled = static_cast<float>(static_cast<double>(scale) * component);
                        out[sampleIndex++] = static_cast<unsigned char>(static_cast<int>((scaled * 0.5 + 0.5) * 255.0));
                    }
                }
            }
        }

        assert(sampleIndex == sizeof(GfxLightGridColors));
    }

    [[nodiscard]] BspLoadResult PopulateWorldLightGrid(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* header = bsp.GetLump(LUMP_LIGHTGRID_HEADER);
        if (header)
        {
            if (header->data.size() < 20uz || (header->data.size() - 20uz) % sizeof(uint16_t) != 0uz)
                return std::unexpected("lightgrid header lump has funny size");

            auto& lightGrid = world.lightGrid;
            std::memcpy(lightGrid.mins, header->data.data(), sizeof(lightGrid.mins));
            std::memcpy(lightGrid.maxs, header->data.data() + sizeof(lightGrid.mins), sizeof(lightGrid.maxs));
            lightGrid.rowAxis = ReadU32(header->data.data(), 12uz);
            lightGrid.colAxis = ReadU32(header->data.data(), 16uz);

            const auto rowCount = (header->data.size() - 20uz) / sizeof(uint16_t);
            lightGrid.rowDataStart = rowCount > 0uz ? AllocZeroed<uint16_t>(memory, rowCount) : nullptr;
            if (rowCount > 0uz)
                std::memcpy(lightGrid.rowDataStart, header->data.data() + 20uz, rowCount * sizeof(uint16_t));
        }

        const auto* rawRows = bsp.GetLump(LUMP_LIGHTGRID_ROWS);
        if (rawRows)
        {
            if (!FitsUnsigned(rawRows->data.size()))
                return std::unexpected("lightgrid raw row lump is too large");

            world.lightGrid.rawRowDataSize = static_cast<unsigned>(rawRows->data.size());
            world.lightGrid.rawRowData = AllocCopy<char>(memory, rawRows->data);
        }

        const auto* entries = bsp.GetLump(LUMP_LIGHTGRID_ENTRIES);
        if (entries)
        {
            if (entries->data.size() % RAW_LIGHTGRID_ENTRY_SIZE != 0uz || !FitsUnsigned(RecordCount(*entries, RAW_LIGHTGRID_ENTRY_SIZE)))
                return std::unexpected("lightgrid entry lump has funny size");

            world.lightGrid.entryCount = static_cast<unsigned>(RecordCount(*entries, RAW_LIGHTGRID_ENTRY_SIZE));
            world.lightGrid.entries = AllocCopy<GfxLightGridEntry>(memory, entries->data);
        }

        const auto* colors = bsp.GetLump(LUMP_LIGHTGRID_COLORS);
        {
            if (colors && (colors->data.size() % RAW_LIGHTGRID_COLOR_SIZE != 0uz || !FitsUnsigned(RecordCount(*colors, RAW_LIGHTGRID_COLOR_SIZE) + 1uz)))
                return std::unexpected("lightgrid color lump has funny size");

            const auto rawColorCount = colors ? RecordCount(*colors, RAW_LIGHTGRID_COLOR_SIZE) : 0uz;
            // The stock linker appends a runtime fallback color set that is not
            // present in the raw BSP. Keep the raw colors first so dumping can
            // drop the synthesized final entry again.
            world.lightGrid.colorCount = static_cast<unsigned>(rawColorCount + 1uz);
            world.lightGrid.colors = AllocZeroed<GfxLightGridColors>(memory, rawColorCount + 1uz);
            if (rawColorCount > 0uz)
                std::memcpy(world.lightGrid.colors, colors->data.data(), rawColorCount * RAW_LIGHTGRID_COLOR_SIZE);
            FillLightGridBasisColors(world.lightGrid.colors[rawColorCount]);
        }

        return {};
    }

    struct WorldAabbTrees
    {
        GfxAabbTree* trees = nullptr;
        int treeCount = 0;
    };

    [[nodiscard]] BspLoadValue<size_t>
        FinishWorldAabbTree_r(const GfxWorld& world, GfxAabbTree* trees, const size_t treeIndex, size_t totalTreesUsed, const size_t treeCount)
    {
        auto& tree = trees[treeIndex];
        ClearBounds(tree.mins, tree.maxs);

        if (tree.childCount > 0u)
        {
            const auto childStart = totalTreesUsed;
            const auto childCount = static_cast<size_t>(tree.childCount);
            if (childStart + childCount > treeCount)
                return std::unexpected(std::format("AABB tree {} children extend past tree count", treeIndex));

            // Raw BSP AABB trees are stored as a flat list. The linker turns
            // each parent into a byte offset to the contiguous child group;
            // runtime mark/DPVS walks use ((char*)tree + childrenOffset).
            tree.childrenOffset = static_cast<int>(reinterpret_cast<const char*>(&trees[childStart]) - reinterpret_cast<const char*>(&tree));

            totalTreesUsed += childCount;
            for (auto childIndex = 0uz; childIndex < childCount; childIndex++)
            {
                const auto childTreeIndex = childStart + childIndex;
                const auto nextTree = FinishWorldAabbTree_r(world, trees, childTreeIndex, totalTreesUsed, treeCount);
                if (!nextTree)
                    return std::unexpected(std::move(nextTree.error()));

                totalTreesUsed = *nextTree;
                ExpandBounds(trees[childTreeIndex].mins, trees[childTreeIndex].maxs, tree.mins, tree.maxs);
            }
        }
        else
        {
            const auto startSurface = static_cast<size_t>(tree.startSurfIndex);
            const auto surfaceCount = static_cast<size_t>(tree.surfaceCount);
            if (startSurface + surfaceCount > static_cast<size_t>(world.surfaceCount))
                return std::unexpected(std::format("AABB tree {} surface range is outside world surfaces", treeIndex));

            for (auto surfaceOffset = 0uz; surfaceOffset < surfaceCount; surfaceOffset++)
                ExpandBounds(world.dpvs.surfaces[startSurface + surfaceOffset].bounds[0],
                             world.dpvs.surfaces[startSurface + surfaceOffset].bounds[1],
                             tree.mins,
                             tree.maxs);
        }

        return totalTreesUsed;
    }

    [[nodiscard]] BspLoadResult FinishWorldAabbTrees(const GfxWorld& world, GfxAabbTree* trees, const size_t treeCount)
    {
        auto treeIndex = 0uz;
        while (treeIndex < treeCount)
        {
            const auto nextTree = FinishWorldAabbTree_r(world, trees, treeIndex, treeIndex + 1uz, treeCount);
            if (!nextTree)
                return std::unexpected(std::move(nextTree.error()));

            treeIndex = *nextTree;
        }

        return {};
    }

    [[nodiscard]] size_t AabbTreeSubtreeCount(const GfxAabbTree& tree)
    {
        auto count = 1uz;
        const auto* children = reinterpret_cast<const GfxAabbTree*>(reinterpret_cast<const char*>(&tree) + tree.childrenOffset);
        for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
            count += AabbTreeSubtreeCount(children[childIndex]);

        return count;
    }

    [[nodiscard]] GfxAabbTree* AabbTreeChildren(GfxAabbTree& tree)
    {
        return reinterpret_cast<GfxAabbTree*>(reinterpret_cast<char*>(&tree) + tree.childrenOffset);
    }

    [[nodiscard]] const GfxAabbTree* AabbTreeChildren(const GfxAabbTree& tree)
    {
        return reinterpret_cast<const GfxAabbTree*>(reinterpret_cast<const char*>(&tree) + tree.childrenOffset);
    }

    [[nodiscard]] BspLoadResult SetAabbTreeChildrenOffset(GfxAabbTree& tree, const GfxAabbTree* children)
    {
        const auto offset = reinterpret_cast<const char*>(children) - reinterpret_cast<const char*>(&tree);
        if (offset < static_cast<std::ptrdiff_t>(std::numeric_limits<int>::min()) || offset > static_cast<std::ptrdiff_t>(std::numeric_limits<int>::max()))
            return std::unexpected("AABB tree children offset is outside int range");

        tree.childrenOffset = static_cast<int>(offset);
        return {};
    }

    [[nodiscard]] BspLoadValue<WorldAabbTrees> BuildWorldAabbTrees(const GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* aabbTrees = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_AABBTREES, LUMP_SIMPLE_AABBTREES);
        if (!aabbTrees || aabbTrees->data.empty())
        {
            const auto treeCount = world.surfaceCount > 0 ? 1 : 0;
            if (treeCount == 0)
                return WorldAabbTrees{};

            auto* result = AllocZeroed<GfxAabbTree>(memory, 1uz);
            std::memcpy(result->mins, world.mins, sizeof(result->mins));
            std::memcpy(result->maxs, world.maxs, sizeof(result->maxs));
            result->surfaceCount = static_cast<uint16_t>(std::min(world.surfaceCount, static_cast<int>(UINT16_MAX)));
            result->surfaceCountNoDecal = result->surfaceCount;
            return WorldAabbTrees{result, treeCount};
        }

        if (aabbTrees->data.size() % RAW_WORLD_AABB_TREE_SIZE != 0uz || !FitsInt(RecordCount(*aabbTrees, RAW_WORLD_AABB_TREE_SIZE)))
            return std::unexpected("world AABB tree lump has funny size");

        const auto treeCount = static_cast<int>(RecordCount(*aabbTrees, RAW_WORLD_AABB_TREE_SIZE));
        auto* result = AllocZeroed<GfxAabbTree>(memory, treeCount);
        for (auto treeIndex = 0uz; treeIndex < static_cast<size_t>(treeCount); treeIndex++)
        {
            const auto* record = aabbTrees->data.data() + treeIndex * RAW_WORLD_AABB_TREE_SIZE;
            auto& tree = result[treeIndex];
            const auto startSurface = ReadU32(record);
            const auto surfaceCount = ReadU32(record, 4uz);
            const auto childCount = ReadU32(record, 8uz);
            if (startSurface > UINT16_MAX || surfaceCount > UINT16_MAX || childCount > UINT16_MAX)
                return std::unexpected(std::format("AABB tree {} value is out of uint16 range", treeIndex));

            tree.startSurfIndex = static_cast<uint16_t>(startSurface);
            tree.surfaceCount = static_cast<uint16_t>(surfaceCount);
            tree.childCount = static_cast<uint16_t>(childCount);
            tree.startSurfIndexNoDecal = tree.startSurfIndex;
            tree.surfaceCountNoDecal = tree.surfaceCount;
        }

        auto finishResult = FinishWorldAabbTrees(world, result, static_cast<size_t>(treeCount));
        if (!finishResult)
            return std::unexpected(std::move(finishResult.error()));

        return WorldAabbTrees{result, treeCount};
    }

    [[nodiscard]] BspLoadResult PopulateWorldCells(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        auto aabbTreesResult = BuildWorldAabbTrees(world, bsp, memory);
        if (!aabbTreesResult)
            return std::unexpected(std::move(aabbTreesResult.error()));

        auto* aabbTrees = aabbTreesResult->trees;
        const auto aabbTreeCount = aabbTreesResult->treeCount;

        const auto* cells = bsp.GetLump(LUMP_CELLS);
        auto cellCount = cells && !cells->data.empty() ? cells->data.size() / RAW_WORLD_CELL_SIZE : 1uz;
        if (cells && cells->data.size() % RAW_WORLD_CELL_SIZE != 0uz)
            return std::unexpected("cell lump has funny size");

        if (!FitsInt(cellCount))
            return std::unexpected("too many cell records");

        world.dpvsPlanes.cellCount = static_cast<int>(cellCount);
        // Stock R_LoadBsp computes this as a byte count for stack/local cell
        // masks, not as a count of 32-bit words.
        world.cellBitsCount = static_cast<int>(16uz * ((cellCount + 127uz) >> 7uz));
        world.cells = AllocZeroed<GfxCell>(memory, cellCount);

        for (auto cellIndex = 0uz; cellIndex < cellCount; cellIndex++)
        {
            auto& cell = world.cells[cellIndex];
            if (cells && !cells->data.empty())
            {
                const auto* record = cells->data.data() + cellIndex * RAW_WORLD_CELL_SIZE;
                CopyFloat3(record, cell.mins);
                CopyFloat3(record + 12uz, cell.maxs);

                constexpr auto SIMPLE_AABB_TREE_INDEX_OFFSET = 26uz;
                const auto aabbTreeIndex = static_cast<size_t>(ReadU16(record, SIMPLE_AABB_TREE_INDEX_OFFSET));
                if (aabbTreeIndex >= static_cast<size_t>(aabbTreeCount))
                    return std::unexpected(std::format("cell {} references invalid AABB tree {}", cellIndex, aabbTreeIndex));

                // v22 stores both layered and simple AABB roots in each cell.
                // The loader currently imports the simple surface/index lumps,
                // so use the simple root index and serialize the contiguous
                // subtree rooted there, matching linker_pc's per-cell fixup.
                cell.aabbTree = &aabbTrees[aabbTreeIndex];
                cell.aabbTreeCount = static_cast<int>(AabbTreeSubtreeCount(*cell.aabbTree));

                constexpr auto REFLECTION_PROBE_LIST_OFFSET = 44uz;
                cell.reflectionProbeCount = static_cast<char>(std::to_integer<unsigned char>(record[REFLECTION_PROBE_LIST_OFFSET]));
                const auto reflectionProbeCount = std::to_integer<unsigned char>(record[REFLECTION_PROBE_LIST_OFFSET]);
                if (reflectionProbeCount > 0u)
                {
                    cell.reflectionProbes = AllocZeroed<char>(memory, reflectionProbeCount);
                    for (auto probeIndex = 0u; probeIndex < reflectionProbeCount && REFLECTION_PROBE_LIST_OFFSET + 1uz + probeIndex < RAW_WORLD_CELL_SIZE;
                         probeIndex++)
                        cell.reflectionProbes[probeIndex] =
                            static_cast<char>(std::to_integer<unsigned char>(record[REFLECTION_PROBE_LIST_OFFSET + 1uz + probeIndex]));
                }
            }
            else
            {
                std::memcpy(cell.mins, world.mins, sizeof(cell.mins));
                std::memcpy(cell.maxs, world.maxs, sizeof(cell.maxs));
                if (aabbTreeCount > 0)
                {
                    cell.aabbTree = aabbTrees;
                    cell.aabbTreeCount = static_cast<int>(AabbTreeSubtreeCount(*cell.aabbTree));
                }
            }
        }

        return {};
    }

    [[nodiscard]] char PortalPlaneSide(const float value, const unsigned axis)
    {
        return static_cast<char>(std::bit_cast<int32_t>(value) <= 0 ? 4u * axis : 12u + 4u * axis);
    }

    void PortalHullAxes(const float (&normal)[3], float (&axes)[2][3])
    {
        const float squares[3]{
            static_cast<float>(static_cast<double>(normal[0]) * normal[0]),
            static_cast<float>(static_cast<double>(normal[1]) * normal[1]),
            static_cast<float>(static_cast<double>(normal[2]) * normal[2]),
        };
        auto axis = squares[0] > squares[1] ? 1uz : 0uz;
        if (squares[axis] > squares[2])
            axis = 2uz;

        auto& perpendicular = axes[0];
        const auto scale = -normal[axis];
        for (auto component = 0uz; component < 3uz; component++)
            perpendicular[component] = static_cast<float>(static_cast<double>(normal[component]) * scale);
        perpendicular[axis] = static_cast<float>(perpendicular[axis] + 1.0);

        const auto lengthSquared =
            static_cast<float>(static_cast<double>(perpendicular[1]) * perpendicular[1] + static_cast<double>(perpendicular[0]) * perpendicular[0]
                               + static_cast<double>(perpendicular[2]) * perpendicular[2]);
        auto length = static_cast<float>(std::sqrt(static_cast<double>(lengthSquared)));
        if (-length >= 0.0f)
            length = 1.0f;
        const auto inverse = static_cast<float>(1.0 / length);
        for (auto& component : perpendicular)
            component = static_cast<float>(static_cast<double>(component) * inverse);

        const auto& v = perpendicular;
        axes[1][0] = static_cast<float>(static_cast<double>(normal[1]) * v[2] - static_cast<double>(normal[2]) * v[1]);
        axes[1][1] = static_cast<float>(static_cast<double>(normal[2]) * v[0] - static_cast<double>(v[2]) * normal[0]);
        axes[1][2] = static_cast<float>(static_cast<double>(v[1]) * normal[0] - static_cast<double>(normal[1]) * v[0]);
    }

    [[nodiscard]] BspLoadResult PopulateWorldPortals(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* portals = bsp.GetLump(LUMP_PORTALS);
        const auto* portalVerts = bsp.GetLump(LUMP_PORTALVERTS);
        const auto* cells = bsp.GetLump(LUMP_CELLS);
        if (!portals || !portalVerts || !cells || !world.cells || !world.dpvsPlanes.planes)
            return {};

        if (portals->data.size() % RAW_WORLD_PORTAL_SIZE != 0uz || portalVerts->data.size() % RAW_VEC3_SIZE != 0uz
            || cells->data.size() % RAW_WORLD_CELL_SIZE != 0uz)
            return std::unexpected("portal, portal-vertex, or cell lump has funny size");

        const auto portalCount = RecordCount(*portals, RAW_WORLD_PORTAL_SIZE);
        const auto portalVertCount = RecordCount(*portalVerts, RAW_VEC3_SIZE);
        const auto cellCount = RecordCount(*cells, RAW_WORLD_CELL_SIZE);
        if (!FitsInt(portalCount) || cellCount > static_cast<size_t>(std::max(world.dpvsPlanes.cellCount, 0)))
            return std::unexpected("portal or cell count is invalid");

        auto* vertexData = portalVertCount > 0uz ? AllocZeroed<vec3_t>(memory, portalVertCount) : nullptr;
        for (auto vertexIndex = 0uz; vertexIndex < portalVertCount; vertexIndex++)
            std::memcpy(vertexData[vertexIndex].v, portalVerts->data.data() + vertexIndex * RAW_VEC3_SIZE, RAW_VEC3_SIZE);

        auto* portalData = portalCount > 0uz ? AllocZeroed<GfxPortal>(memory, portalCount) : nullptr;
        for (auto portalIndex = 0uz; portalIndex < portalCount; portalIndex++)
        {
            const auto* record = portals->data.data() + portalIndex * RAW_WORLD_PORTAL_SIZE;
            const auto planeIndex = static_cast<size_t>(ReadU32(record));
            const auto cellIndex = static_cast<size_t>(ReadU32(record, 4uz));
            const auto firstVertex = static_cast<size_t>(ReadU32(record, 8uz));
            const auto vertexCount = std::to_integer<unsigned>(record[12]);

            if (planeIndex >= static_cast<size_t>(world.planeCount))
                return std::unexpected(std::format("portal {} references invalid plane {}", portalIndex, planeIndex));

            if (cellIndex >= static_cast<size_t>(world.dpvsPlanes.cellCount))
                return std::unexpected(std::format("portal {} references invalid cell {}", portalIndex, cellIndex));

            if (firstVertex + vertexCount > portalVertCount)
                return std::unexpected(std::format("portal {} vertex range is outside portal vertices", portalIndex));

            auto& portal = portalData[portalIndex];
            const auto& plane = world.dpvsPlanes.planes[planeIndex];
            portal.plane.coeffs[0] = plane.normal[0];
            portal.plane.coeffs[1] = plane.normal[1];
            portal.plane.coeffs[2] = plane.normal[2];
            portal.plane.coeffs[3] = -plane.dist;
            portal.plane.side[0] = PortalPlaneSide(portal.plane.coeffs[0], 0u);
            portal.plane.side[1] = PortalPlaneSide(portal.plane.coeffs[1], 1u);
            portal.plane.side[2] = PortalPlaneSide(portal.plane.coeffs[2], 2u);
            portal.cell = &world.cells[cellIndex];
            portal.vertices = vertexData ? &vertexData[firstVertex] : nullptr;
            portal.vertexCount = static_cast<char>(vertexCount);
            PortalHullAxes(plane.normal, portal.hullAxis);
        }

        for (auto cellIndex = 0uz; cellIndex < cellCount; cellIndex++)
        {
            const auto* record = cells->data.data() + cellIndex * RAW_WORLD_CELL_SIZE;
            const auto firstPortal = static_cast<size_t>(ReadU32(record, 28uz));
            const auto portalCountForCell = ReadU32(record, 32uz);
            if (firstPortal + portalCountForCell > portalCount)
                return std::unexpected(std::format("cell {} portal range is outside portals", cellIndex));

            auto& cell = world.cells[cellIndex];
            cell.portalCount = static_cast<int>(portalCountForCell);
            cell.portals = portalCountForCell > 0u ? &portalData[firstPortal] : nullptr;
        }

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateWorldModels(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* models = bsp.GetLump(LUMP_MODELS);
        if (!models)
            return {};

        if (models->data.size() % RAW_MODEL_SIZE != 0uz || !FitsInt(RecordCount(*models, RAW_MODEL_SIZE)))
            return std::unexpected("world model lump has funny size");

        world.modelCount = static_cast<int>(RecordCount(*models, RAW_MODEL_SIZE));
        world.models = AllocZeroed<GfxBrushModel>(memory, world.modelCount);

        for (auto modelIndex = 0uz; modelIndex < static_cast<size_t>(world.modelCount); modelIndex++)
        {
            const auto* record = models->data.data() + modelIndex * RAW_MODEL_SIZE;
            auto& model = world.models[modelIndex];
            CopyFloat3(record, model.bounds[0]);
            CopyFloat3(record + 12uz, model.bounds[1]);
            // The raw model record keeps the no-decal surface split separately.
            // Radiant recomputes this from AABB/surface data and asserts it
            // still matches, so preserving it matters for round-tripped BSPs.
            model.startSurfIndex = ReadU16(record, 26uz);
            model.surfaceCountNoDecal = ReadU16(record, 28uz);
            model.surfaceCount = ReadU16(record, 30uz);
        }

        if (world.modelCount > 0)
        {
            // The raw BSP loader recomputes the no-decal split while loading,
            // but the stock BSP already carries enough of the split in model0
            // to tell us whether AABB ranges need the decal-safe fallback when
            // dumping again. Without this, imported maps with decal surfaces get
            // dumped as if every static surface belonged to the no-decal range.
            world.dpvs.staticSurfaceCountNoDecal = world.models[0].surfaceCountNoDecal;
        }

        return {};
    }

    [[nodiscard]] uint32_t FloatKeyBits(const float value)
    {
        uint32_t result;
        std::memcpy(&result, &value, sizeof(result));
        if ((result & 0x7fffffffu) == 0u)
            return 0u;

        return result;
    }

    struct TriangleKey
    {
        std::array<uint32_t, 9> values{};

        bool operator==(const TriangleKey& other) const
        {
            return values == other.values;
        }
    };

    struct TriangleKeyHash
    {
        static uint64_t Mix(uint64_t value)
        {
            value ^= value >> 30u;
            value *= 0xbf58476d1ce4e5b9ull;
            value ^= value >> 27u;
            value *= 0x94d049bb133111ebull;
            value ^= value >> 31u;
            return value;
        }

        std::size_t operator()(const TriangleKey& key) const
        {
            // MSVC's 32-bit unordered_map only sees the low bits of size_t.
            // Final avalanche mixing keeps coincident-triangle lookups from
            // collapsing into large buckets on dense map geometry.
            auto result = 0x9e3779b97f4a7c15ull;
            for (const auto value : key.values)
            {
                result ^= Mix(static_cast<uint64_t>(value) + 0x9e3779b97f4a7c15ull + (result << 6u) + (result >> 2u));
            }

            return static_cast<std::size_t>(Mix(result));
        }
    };

    using DecalTriangleMaterialMap = std::unordered_map<TriangleKey, unsigned, TriangleKeyHash>;

    struct DecalTriangleData
    {
        unsigned firstSurfaceIndex = 0u;
        DecalTriangleMaterialMap minMaterialForTriangle;
        std::vector<std::optional<TriangleKey>> firstSurfaceTriangleKey;
    };

    [[nodiscard]] std::optional<TriangleKey> BuildTriangleKey(const GfxWorld& world, const GfxSurface& surface, const int baseIndex)
    {
        if (!world.indices || !world.vd.vertices || baseIndex < 0 || baseIndex + 2 >= world.indexCount)
            return std::nullopt;

        std::array<std::array<uint32_t, 3>, 3> points{};
        for (auto triVertex = 0uz; triVertex < 3uz; triVertex++)
        {
            const auto vertexIndex = surface.tris.firstVertex + world.indices[baseIndex + static_cast<int>(triVertex)];
            if (vertexIndex < 0 || static_cast<unsigned>(vertexIndex) >= world.vertexCount)
                return std::nullopt;

            const auto* xyz = world.vd.vertices[vertexIndex].xyz;
            for (auto axis = 0uz; axis < 3uz; axis++)
                points[triVertex][axis] = FloatKeyBits(xyz[axis]);
        }

        // Stock R_DoWorldTrisCoincide accepts cyclic shifts of the same
        // winding. Canonicalize only those rotations; reversed winding remains
        // distinct, as in the linker.
        TriangleKey best;
        auto initialized = false;
        for (auto rotation = 0uz; rotation < 3uz; rotation++)
        {
            TriangleKey rotated;
            for (auto triVertex = 0uz; triVertex < 3uz; triVertex++)
            {
                const auto& point = points[(rotation + triVertex) % 3uz];
                for (auto axis = 0uz; axis < 3uz; axis++)
                    rotated.values[triVertex * 3uz + axis] = point[axis];
            }

            if (!initialized || rotated.values < best.values)
            {
                best = rotated;
                initialized = true;
            }
        }

        return best;
    }

    [[nodiscard]] DecalTriangleData BuildDecalTriangleData(const GfxWorld& world, const unsigned modelSurfIndexBegin, const unsigned modelSurfIndexEnd)
    {
        DecalTriangleData result;
        result.firstSurfaceIndex = modelSurfIndexBegin;
        result.firstSurfaceTriangleKey.resize(modelSurfIndexEnd - modelSurfIndexBegin);

        auto totalTriCount = 0uz;
        for (auto surfIndex = modelSurfIndexBegin; surfIndex < modelSurfIndexEnd; surfIndex++)
            totalTriCount += world.dpvs.surfaces[surfIndex].tris.triCount;

        result.minMaterialForTriangle.reserve(totalTriCount);
        for (auto surfIndex = modelSurfIndexBegin; surfIndex < modelSurfIndexEnd; surfIndex++)
        {
            const auto& surface = world.dpvs.surfaces[surfIndex];
            if (!surface.material)
                continue;

            auto& firstSurfaceTriangleKey = result.firstSurfaceTriangleKey[surfIndex - modelSurfIndexBegin];
            const auto materialSortedIndex = static_cast<unsigned>(surface.material->info.drawSurf.fields.materialSortedIndex);
            for (auto triIter = 0u; triIter < surface.tris.triCount; triIter++)
            {
                const auto triangleKey = BuildTriangleKey(world, surface, surface.tris.baseIndex + static_cast<int>(3u * triIter));
                if (!triangleKey)
                    continue;

                if (!firstSurfaceTriangleKey)
                    firstSurfaceTriangleKey = *triangleKey;

                auto [entry, inserted] = result.minMaterialForTriangle.emplace(*triangleKey, materialSortedIndex);
                if (!inserted)
                    entry->second = std::min(entry->second, materialSortedIndex);
            }
        }

        return result;
    }

    [[nodiscard]] bool IsSurfaceDecalLayer(const GfxWorld& world, const DecalTriangleData& decalTriangleData, const unsigned surfIndex)
    {
        const auto& surface = world.dpvs.surfaces[surfIndex];
        if (!surface.material || surface.tris.triCount == 0u)
            return false;

        const auto& firstSurfaceTriangleKey = decalTriangleData.firstSurfaceTriangleKey[surfIndex - decalTriangleData.firstSurfaceIndex];
        if (!firstSurfaceTriangleKey)
            return false;

        // linker_pc's R_IsSurfaceDecalLayer loops over triCount, but passes
        // surf->tris.baseIndex to R_DoesTriCoverAnyOtherTri each time. That
        // makes the first triangle decide the whole surface's decal flag.
        const auto materialSortedIndex = static_cast<unsigned>(surface.material->info.drawSurf.fields.materialSortedIndex);
        const auto existingTriangle = decalTriangleData.minMaterialForTriangle.find(*firstSurfaceTriangleKey);
        return existingTriangle != decalTriangleData.minMaterialForTriangle.end() && materialSortedIndex > existingTriangle->second;
    }

    [[nodiscard]] bool CompareWorldSurfaces(const GfxSurface& left, const GfxSurface& right)
    {
        const auto leftHasLit = MaterialHasWorldLitTechnique(left.material);
        const auto rightHasLit = MaterialHasWorldLitTechnique(right.material);
        if (leftHasLit != rightHasLit)
            return leftHasLit > rightHasLit;

        if (!leftHasLit)
        {
            const auto leftHasEmissive = MaterialHasWorldEmissiveTechnique(left.material);
            const auto rightHasEmissive = MaterialHasWorldEmissiveTechnique(right.material);
            if (leftHasEmissive != rightHasEmissive)
                return leftHasEmissive > rightHasEmissive;
        }

        const auto leftPrimarySortKey = left.material ? left.material->info.drawSurf.fields.primarySortKey : 0u;
        const auto rightPrimarySortKey = right.material ? right.material->info.drawSurf.fields.primarySortKey : 0u;
        if (leftPrimarySortKey != rightPrimarySortKey)
            return leftPrimarySortKey < rightPrimarySortKey;

        if (U8(left.primaryLightIndex) != U8(right.primaryLightIndex))
            return U8(left.primaryLightIndex) < U8(right.primaryLightIndex);

        const auto leftMaterialSortedIndex = left.material ? left.material->info.drawSurf.fields.materialSortedIndex : 0u;
        const auto rightMaterialSortedIndex = right.material ? right.material->info.drawSurf.fields.materialSortedIndex : 0u;
        if (leftMaterialSortedIndex != rightMaterialSortedIndex)
            return leftMaterialSortedIndex < rightMaterialSortedIndex;

        if (U8(left.reflectionProbeIndex) != U8(right.reflectionProbeIndex))
            return U8(left.reflectionProbeIndex) < U8(right.reflectionProbeIndex);

        if (U8(left.lightmapIndex) != U8(right.lightmapIndex))
            return U8(left.lightmapIndex) < U8(right.lightmapIndex);

        if (left.tris.firstVertex != right.tris.firstVertex)
            return left.tris.firstVertex < right.tris.firstVertex;

        return left.tris.vertexCount < right.tris.vertexCount;
    }

    void ClassifySortedSurfaceRanges(GfxWorld& world, const unsigned surfaceCount)
    {
        auto surfIndex = 0u;
        world.dpvs.litSurfsBegin = 0u;
        while (surfIndex < surfaceCount)
        {
            const auto* material = world.dpvs.surfaces[surfIndex].material;
            if (!material || !material->techniqueSet || !MaterialHasWorldLitTechnique(material) || material->info.sortKey >= 0x18u)
                break;

            surfIndex++;
        }

        world.dpvs.litSurfsEnd = surfIndex;
        world.dpvs.decalSurfsBegin = surfIndex;
        while (surfIndex < surfaceCount)
        {
            const auto* material = world.dpvs.surfaces[surfIndex].material;
            if (!material || !material->techniqueSet || !MaterialHasWorldLitTechnique(material))
                break;

            surfIndex++;
        }

        world.dpvs.decalSurfsEnd = surfIndex;
        world.dpvs.emissiveSurfsBegin = surfIndex;
        while (surfIndex < surfaceCount)
        {
            const auto* material = world.dpvs.surfaces[surfIndex].material;
            if (!material || !material->techniqueSet || !MaterialHasWorldEmissiveTechnique(material))
                break;

            surfIndex++;
        }

        world.dpvs.emissiveSurfsEnd = surfIndex;
    }

    [[nodiscard]] BspLoadResult AppendNoDecalAabbTreeSurfaces(
        const GfxWorld& world, GfxAabbTree& tree, std::vector<uint16_t>& sortedSurfIndex, const unsigned sourceSurfaceCount, unsigned& writeIndex)
    {
        if (writeIndex > UINT16_MAX)
            return std::unexpected("no-decal AABB tree start surface index is out of uint16 range");

        tree.startSurfIndexNoDecal = static_cast<uint16_t>(writeIndex);
        if (tree.childCount > 0u)
        {
            auto* children = reinterpret_cast<GfxAabbTree*>(reinterpret_cast<char*>(&tree) + tree.childrenOffset);
            for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
            {
                auto childResult = AppendNoDecalAabbTreeSurfaces(world, children[childIndex], sortedSurfIndex, sourceSurfaceCount, writeIndex);
                if (!childResult)
                    return std::unexpected(std::move(childResult.error()));
            }
        }
        else
        {
            const auto firstSurfaceIndex = static_cast<unsigned>(tree.startSurfIndex);
            const auto surfaceCount = static_cast<unsigned>(tree.surfaceCount);
            if (firstSurfaceIndex > sourceSurfaceCount || surfaceCount > sourceSurfaceCount - firstSurfaceIndex)
                return std::unexpected("AABB tree no-decal source surface range is out of bounds");

            for (auto surfaceOffset = 0u; surfaceOffset < surfaceCount; surfaceOffset++)
            {
                const auto surfaceIndex = sortedSurfIndex[firstSurfaceIndex + surfaceOffset];
                if (surfaceIndex >= world.dpvs.staticSurfaceCount)
                    return std::unexpected("AABB tree no-decal source references invalid surface");

                if ((U8(world.dpvs.surfaces[surfaceIndex].flags) & 2u) != 0u)
                    continue;

                if (writeIndex >= sortedSurfIndex.size())
                    return std::unexpected("too many no-decal AABB tree surfaces");

                sortedSurfIndex[writeIndex++] = surfaceIndex;
            }
        }

        const auto surfaceCountNoDecal = writeIndex - static_cast<unsigned>(tree.startSurfIndexNoDecal);
        if (surfaceCountNoDecal > UINT16_MAX)
            return std::unexpected("no-decal AABB tree surface count is out of uint16 range");

        tree.surfaceCountNoDecal = static_cast<uint16_t>(surfaceCountNoDecal);
        return {};
    }

    [[nodiscard]] BspLoadValue<unsigned> BuildNoDecalSubModels(GfxWorld& world, std::vector<uint16_t>& sortedSurfIndex)
    {
        if (!world.models || world.modelCount <= 0)
            return 0u;

        for (auto modelIndex = 0; modelIndex < world.modelCount; modelIndex++)
        {
            auto& model = world.models[modelIndex];
            model.surfaceCountNoDecal = 0;
            if (model.surfaceCount == 0u)
                continue;

            const auto begin = static_cast<unsigned>(model.startSurfIndex);
            const auto end = begin + static_cast<unsigned>(model.surfaceCount);
            if (end > static_cast<unsigned>(world.surfaceCount))
                return std::unexpected(std::format("world model {} surface range is out of bounds", modelIndex));

            const auto decalTriangleData = BuildDecalTriangleData(world, begin, end);
            for (auto surfIndex = begin; surfIndex < end; surfIndex++)
            {
                auto& surface = world.dpvs.surfaces[surfIndex];
                surface.flags = static_cast<char>(U8(surface.flags) & ~2u);
                if (IsSurfaceDecalLayer(world, decalTriangleData, surfIndex))
                    surface.flags = static_cast<char>(U8(surface.flags) | 2u);
                else
                    model.surfaceCountNoDecal++;
            }
        }

        const auto& rootModel = world.models[0];
        const auto rootSurfaceCount = static_cast<unsigned>(rootModel.surfaceCount);
        auto writeIndex = rootSurfaceCount;
        if (world.dpvsPlanes.cellCount > 0 && world.cells)
        {
            // linker_pc appends the no-decal duplicate surface range by walking
            // each cell's AABB tree, not by scanning model0 linearly. The same
            // pass also rewrites startSurfIndexNoDecal/surfaceCountNoDecal on
            // every tree node for runtime DPVS traversal.
            for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount; cellIndex++)
            {
                auto& cell = world.cells[cellIndex];
                if (!cell.aabbTree)
                    continue;

                auto appendResult = AppendNoDecalAabbTreeSurfaces(world, *cell.aabbTree, sortedSurfIndex, rootSurfaceCount, writeIndex);
                if (!appendResult)
                    return std::unexpected(std::move(appendResult.error()));
            }
        }
        else
        {
            for (auto originalSurfIndex = 0u; originalSurfIndex < rootSurfaceCount; originalSurfIndex++)
            {
                const auto sortedIndex = sortedSurfIndex[originalSurfIndex];
                if ((U8(world.dpvs.surfaces[sortedIndex].flags) & 2u) == 0u)
                    sortedSurfIndex[writeIndex++] = sortedIndex;
            }
        }

        return writeIndex - rootSurfaceCount;
    }

    [[nodiscard]] BspLoadResult PopulateWorldSurfaceOrganization(GfxWorld& world, MemoryManager& memory)
    {
        if (!world.models || world.modelCount <= 0 || !world.dpvs.surfaces)
            return {};

        auto& rootModel = world.models[0];
        if (rootModel.surfaceCount == 0u)
            return {};

        if (rootModel.startSurfIndex != 0u)
            return std::unexpected("root world model does not start at surface 0");

        const auto surfaceCount = static_cast<unsigned>(rootModel.surfaceCount);
        if (surfaceCount > static_cast<unsigned>(world.surfaceCount) || !FitsUint16(surfaceCount * 2uz))
            return std::unexpected("root world model surface count is invalid");

        std::vector<uint16_t> sortedSurfIndex(static_cast<size_t>(surfaceCount) * 2uz);
        for (auto surfIndex = 0u; surfIndex < surfaceCount; surfIndex++)
        {
            auto& surface = world.dpvs.surfaces[surfIndex];
            sortedSurfIndex[surfIndex] = surface.tris.vertexCount;
            surface.tris.vertexCount = static_cast<uint16_t>(surfIndex);
        }

        std::sort(&world.dpvs.surfaces[0], &world.dpvs.surfaces[surfaceCount], CompareWorldSurfaces);

        for (auto surfIndex = 0u; surfIndex < surfaceCount; surfIndex++)
        {
            auto& surface = world.dpvs.surfaces[surfIndex];
            const auto originalSurfIndex = static_cast<unsigned>(surface.tris.vertexCount);
            if (originalSurfIndex >= surfaceCount)
                return std::unexpected("surface sort produced an invalid original surface index");

            surface.tris.vertexCount = sortedSurfIndex[originalSurfIndex];
            sortedSurfIndex[originalSurfIndex] = static_cast<uint16_t>(surfIndex);
        }

        ClassifySortedSurfaceRanges(world, surfaceCount);

        auto noDecalSurfaceCount = BuildNoDecalSubModels(world, sortedSurfIndex);
        if (!noDecalSurfaceCount)
            return std::unexpected(std::move(noDecalSurfaceCount.error()));

        const auto finalSortedCount = static_cast<size_t>(surfaceCount) + *noDecalSurfaceCount;
        world.dpvs.sortedSurfIndex = AllocZeroed<uint16_t>(memory, finalSortedCount);
        std::memcpy(world.dpvs.sortedSurfIndex, sortedSurfIndex.data(), finalSortedCount * sizeof(uint16_t));
        world.dpvs.staticSurfaceCount = surfaceCount;
        world.dpvs.staticSurfaceCountNoDecal = *noDecalSurfaceCount;
        rootModel.surfaceCountNoDecal = static_cast<uint16_t>(*noDecalSurfaceCount);
        return {};
    }

    void ParseGfxLightRecord(const std::byte* record, GfxLight& light)
    {
        light = {};
        light.type = ReadRawByte(record, RAW_LIGHT_TYPE_OFFSET);
        light.canUseShadowMap = ReadRawByte(record, RAW_LIGHT_CAN_USE_SHADOW_MAP_OFFSET);
        light.unused[0] = ReadRawByte(record, RAW_LIGHT_UNUSED_OFFSET);
        light.unused[1] = ReadRawByte(record, RAW_LIGHT_UNUSED_OFFSET + 1uz);
        CopyFloat3(record + RAW_LIGHT_COLOR_OFFSET, light.color);
        CopyFloat3(record + RAW_LIGHT_DIR_OFFSET, light.dir);
        CopyFloat3(record + RAW_LIGHT_ORIGIN_OFFSET, light.origin);
        CopyUnaligned(record + RAW_LIGHT_RADIUS_OFFSET, light.radius);
        CopyUnaligned(record + RAW_LIGHT_COS_HALF_FOV_OUTER_OFFSET, light.cosHalfFovOuter);
        CopyUnaligned(record + RAW_LIGHT_COS_HALF_FOV_INNER_OFFSET, light.cosHalfFovInner);
        light.exponent = ReadI32(record, RAW_LIGHT_EXPONENT_OFFSET);
    }

    [[nodiscard]] BspLoadValue<unsigned> InferWorldPrimaryLightCount(const IW3::d3dbsp::File& bsp, const size_t rawPrimaryLightCount)
    {
        const auto* regionCounts = bsp.GetLump(LUMP_LIGHT_REGION_COUNTS);
        if (regionCounts && !regionCounts->data.empty())
        {
            if (!FitsUnsigned(regionCounts->data.size()))
                return std::unexpected("light-region count lump is too large");

            // The primary-light lump is ComWorld data. GfxWorld primary-light
            // arrays are sized by the light-region count lump when it exists.
            return static_cast<unsigned>(regionCounts->data.size());
        }

        const auto* surfaces = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_TRI_SOUPS, LUMP_SIMPLE_TRI_SOUPS);
        auto maxPrimaryLightIndex = 0u;
        auto foundSurface = false;

        if (surfaces && !surfaces->data.empty())
        {
            if (surfaces->data.size() % RAW_WORLD_SURFACE_SIZE != 0uz)
                return std::unexpected("world surface lump has funny size");

            const auto surfaceCount = RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE);
            for (auto surfaceIndex = 0uz; surfaceIndex < surfaceCount; surfaceIndex++)
            {
                const auto* record = surfaces->data.data() + surfaceIndex * RAW_WORLD_SURFACE_SIZE;
                maxPrimaryLightIndex = std::max(maxPrimaryLightIndex, std::to_integer<unsigned>(record[4]));
                foundSurface = true;
            }
        }

        return foundSurface ? maxPrimaryLightIndex + 1u : static_cast<unsigned>(std::min(rawPrimaryLightCount, static_cast<size_t>(UINT32_MAX)));
    }

    [[nodiscard]] BspLoadResult PopulateWorldPrimaryLights(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* primaryLights = bsp.GetLump(LUMP_PRIMARY_LIGHTS);
        const auto size = primaryLights ? primaryLights->data.size() : 0uz;
        if (size % IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE != 0uz || !FitsUnsigned(size / IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE))
            return std::unexpected("primary-light lump has funny size");

        const auto rawPrimaryLightCount = size / IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE;
        auto primaryLightCount = InferWorldPrimaryLightCount(bsp, rawPrimaryLightCount);
        if (!primaryLightCount)
            return std::unexpected(std::move(primaryLightCount.error()));
        world.primaryLightCount = *primaryLightCount;

        if (world.primaryLightCount > rawPrimaryLightCount)
            return std::unexpected(
                std::format("GfxWorld primary light count {} exceeds raw primary-light record count {}", world.primaryLightCount, rawPrimaryLightCount));

        if (rawPrimaryLightCount == 0uz)
            return {};

        // Stock v22 maps normally reserve primary light 0 as "none" and store
        // the sun at index 1. The stock loader uses that exact convention
        // instead of scanning for any sun record.
        world.sunPrimaryLightIndex = 0u;
        if (rawPrimaryLightCount > 1uz)
        {
            const auto* candidateSunRecord = primaryLights->data.data() + IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE;
            if (ReadRawByte(candidateSunRecord, RAW_LIGHT_TYPE_OFFSET) == 1)
                world.sunPrimaryLightIndex = 1u;
        }

        world.lightGrid.sunPrimaryLightIndex = world.sunPrimaryLightIndex;
        return {};
    }

    void NormalizeSunColor(float (&color)[3])
    {
        auto max = color[0];
        if (max < color[1])
            max = color[1];
        if (color[2] > max)
            max = color[2];

        if (max == 0.0f)
        {
            color[0] = color[1] = color[2] = 1.0f;
            return;
        }

        const auto scale = static_cast<float>(1.0 / static_cast<double>(max));
        for (auto& component : color)
            component = static_cast<float>(static_cast<double>(component) * scale);
    }

    void ParseSunColor(const std::string& value, float (&color)[3])
    {
        color[0] = color[1] = color[2] = 0.0f;
        std::istringstream stream(value);
        for (auto& component : color)
        {
            std::string text;
            if (!(stream >> text))
                break;
            component = static_cast<float>(std::strtod(text.c_str(), nullptr));
        }
    }

    void PopulateWorldSunParse(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        auto& params = world.sunParse;
        params.ambientScale = 0.0f;
        params.diffuseColorHasBeenSet = false;
        params.sunLight = 0.0f;
        params.diffuseFraction = 0.5f;
        for (auto& component : params.ambientColor)
            component = 0.0f;
        for (auto& component : params.sunColor)
            component = 0.0f;
        for (auto& component : params.diffuseColor)
            component = 0.0f;

        if (const auto* entities = bsp.GetLump(LUMP_ENTITIES); entities && !entities->data.empty())
        {
            const std::string text(reinterpret_cast<const char*>(entities->data.data()), entities->data.size());
            const auto end = text.find('}');
            const auto worldspawn = text.substr(0, end);
            for (const auto& [key, value] : QuotedEntityFields(worldspawn))
            {
                if (utils::StringEqualsIgnoreCase(key, "ambient"))
                {
                    params.ambientScale = static_cast<float>(std::strtod(value.c_str(), nullptr));
                    if (params.ambientScale > 2.0f)
                        params.ambientScale = static_cast<float>(static_cast<double>(params.ambientScale) * 0.01568627543747425);
                }
                else if (utils::StringEqualsIgnoreCase(key, "_color"))
                    ParseSunColor(value, params.ambientColor);
                else if (utils::StringEqualsIgnoreCase(key, "diffuseFraction"))
                    params.diffuseFraction = static_cast<float>(std::strtod(value.c_str(), nullptr));
                else if (utils::StringEqualsIgnoreCase(key, "suncolor"))
                {
                    ParseSunColor(value, params.sunColor);
                    NormalizeSunColor(params.sunColor);
                }
                else if (utils::StringEqualsIgnoreCase(key, "sundiffusecolor"))
                {
                    ParseSunColor(value, params.diffuseColor);
                    NormalizeSunColor(params.diffuseColor);
                    params.diffuseColorHasBeenSet = true;
                }
                else if (utils::StringEqualsIgnoreCase(key, "sunlight"))
                    params.sunLight = static_cast<float>(std::strtod(value.c_str(), nullptr));
                else if (utils::StringEqualsIgnoreCase(key, "sundirection"))
                    ParseSunColor(value, params.angles);
                else if (utils::StringEqualsIgnoreCase(key, "name"))
                    std::strncpy(params.name, value.c_str(), sizeof(params.name) - 1u);
            }
        }

        auto intensity = static_cast<float>(static_cast<double>(params.sunLight) - static_cast<double>(params.ambientScale));
        intensity = static_cast<float>(static_cast<double>(intensity) * (1.0 - static_cast<double>(params.diffuseFraction)));

        world.sunLight = AllocZeroed<GfxLight>(memory);
        world.sunLight->type = 1;
        for (auto component = 0uz; component < 3uz; component++)
            world.sunLight->color[component] = static_cast<float>(static_cast<double>(params.sunColor[component]) * static_cast<double>(intensity));

        const auto direction = sun::AnglesToForward(params.angles[0], params.angles[1]);
        std::ranges::copy(direction, world.sunLight->dir);
    }

    [[nodiscard]] BspLoadResult PopulateWorldLightRegions(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        if (world.primaryLightCount == 0u)
            return {};

        const auto* counts = bsp.GetLump(LUMP_LIGHT_REGION_COUNTS);
        if (!counts || counts->data.empty())
            return {};

        world.lightGrid.hasLightRegions = true;
        world.lightRegion = AllocZeroed<GfxLightRegion>(memory, world.primaryLightCount);

        const auto* hulls = bsp.GetLump(LUMP_LIGHT_REGION_HULLS);
        const auto* axes = bsp.GetLump(LUMP_LIGHT_REGION_AXES);
        auto hullOffset = 0uz;
        auto axisOffset = 0uz;

        for (auto lightIndex = 0uz; lightIndex < world.primaryLightCount && lightIndex < counts->data.size(); lightIndex++)
        {
            const auto hullCount = std::to_integer<unsigned char>(counts->data[lightIndex]);
            if (hullCount == 0u)
                continue;

            if (!hulls || hullOffset + static_cast<size_t>(hullCount) * RAW_LIGHT_REGION_HULL_SIZE > hulls->data.size())
                return std::unexpected("light-region hull lump is truncated");

            auto& region = world.lightRegion[lightIndex];
            region.hullCount = hullCount;
            region.hulls = AllocZeroed<GfxLightRegionHull>(memory, hullCount);

            for (auto hullIndex = 0uz; hullIndex < hullCount; hullIndex++)
            {
                const auto* hullRecord = hulls->data.data() + hullOffset;
                auto& hull = region.hulls[hullIndex];
                std::memcpy(hull.kdopMidPoint, hullRecord, sizeof(hull.kdopMidPoint));
                std::memcpy(hull.kdopHalfSize, hullRecord + sizeof(hull.kdopMidPoint), sizeof(hull.kdopHalfSize));
                hull.axisCount = ReadU32(hullRecord, 72uz);
                hullOffset += RAW_LIGHT_REGION_HULL_SIZE;

                if (hull.axisCount == 0u)
                    continue;

                if (!axes || axisOffset + static_cast<size_t>(hull.axisCount) * RAW_LIGHT_REGION_AXIS_SIZE > axes->data.size())
                    return std::unexpected("light-region axis lump is truncated");

                hull.axis = AllocZeroed<GfxLightRegionAxis>(memory, hull.axisCount);
                std::memcpy(hull.axis, axes->data.data() + axisOffset, static_cast<size_t>(hull.axisCount) * RAW_LIGHT_REGION_AXIS_SIZE);
                axisOffset += static_cast<size_t>(hull.axisCount) * RAW_LIGHT_REGION_AXIS_SIZE;
            }
        }

        return {};
    }

    [[nodiscard]] bool PopulateWorldShadowGeometry(GfxWorld& world, MemoryManager& memory)
    {
        if (world.primaryLightCount == 0u || world.shadowGeom)
            return true;

        // R_AllocShadowGeometryHeaderMemory creates one zeroed header per
        // primary light while loading raw BSPs. Fastfile loading expects that
        // array to already exist before R_SetPrimaryLightShadowSurfaces clears
        // and rebuilds the surface counts at runtime.
        world.shadowGeom = AllocZeroed<GfxShadowGeometry>(memory, world.primaryLightCount);
        return true;
    }

    [[nodiscard]] float Dot3(const float (&left)[3], const float (&right)[3])
    {
        return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
    }

    [[nodiscard]] float LengthSquared3(const float (&value)[3])
    {
        return Dot3(value, value);
    }

    [[nodiscard]] bool CullBoxFromSphere(const float (&sphereOrigin)[3], const float radius, const float (&boxCenter)[3], const float (&boxHalfSize)[3])
    {
        float distFromBoxToMid[3]{};
        for (auto axis = 0uz; axis < 3uz; axis++)
            distFromBoxToMid[axis] = std::max(0.0f, std::fabs(sphereOrigin[axis] - boxCenter[axis]) - boxHalfSize[axis]);

        return radius * radius < LengthSquared3(distFromBoxToMid);
    }

    [[nodiscard]] bool CullBoxFromConicSectionOfSphere(const float (&coneOrigin)[3],
                                                       const float (&coneDir)[3],
                                                       const float cosHalfFov,
                                                       const float radius,
                                                       const float (&boxCenter)[3],
                                                       const float (&boxHalfSize)[3])
    {
        float deltaMid[3]{boxCenter[0] - coneOrigin[0], boxCenter[1] - coneOrigin[1], boxCenter[2] - coneOrigin[2]};
        float distFromBoxToMid[3]{};
        for (auto axis = 0uz; axis < 3uz; axis++)
            distFromBoxToMid[axis] = std::max(0.0f, std::fabs(deltaMid[axis]) - boxHalfSize[axis]);

        if (radius * radius < LengthSquared3(distFromBoxToMid))
            return true;

        float farCorner[3]{};
        for (auto axis = 0uz; axis < 3uz; axis++)
            farCorner[axis] = deltaMid[axis] - boxHalfSize[axis] * (coneDir[axis] < 0.0f ? -1.0f : 1.0f);

        const auto dist = Dot3(farCorner, coneDir);
        if (dist >= 0.0f)
            return true;

        float perpendicular[3]{
            farCorner[0] + (-dist) * coneDir[0],
            farCorner[1] + (-dist) * coneDir[1],
            farCorner[2] + (-dist) * coneDir[2],
        };

        const auto perpLenSq = LengthSquared3(perpendicular);
        const auto cosHalfFovSq = cosHalfFov * cosHalfFov;
        const auto sinHalfFovSq = 1.0f - cosHalfFovSq;
        if (dist * dist * sinHalfFovSq >= perpLenSq * cosHalfFovSq)
            return false;

        const auto scale = cosHalfFov / std::sqrt(perpLenSq * sinHalfFovSq);
        float scaledSepAxis[3]{
            coneDir[0] + scale * perpendicular[0],
            coneDir[1] + scale * perpendicular[1],
            coneDir[2] + scale * perpendicular[2],
        };
        auto scaledSepDist = Dot3(scaledSepAxis, deltaMid);
        for (auto axis = 0uz; axis < 3uz; axis++)
            scaledSepDist -= std::fabs(scaledSepAxis[axis] * boxHalfSize[axis]);

        return scaledSepDist >= 0.0f;
    }

    [[nodiscard]] bool CullBoxFromPrimaryLight(const ComPrimaryLight& light, const float (&boxCenter)[3], const float (&boxHalfSize)[3])
    {
        if (U8(light.type) == 2u && light.cosHalfFovExpanded >= 0.0f)
            return CullBoxFromConicSectionOfSphere(light.origin, light.dir, light.cosHalfFovExpanded, light.radius, boxCenter, boxHalfSize);

        return CullBoxFromSphere(light.origin, light.radius, boxCenter, boxHalfSize);
    }

    void TransformPlacementPoint(const GfxPackedPlacement& placement, const vec3_t& local, float (&out)[3])
    {
        for (auto component = 0uz; component < 3uz; component++)
        {
            out[component] =
                placement.origin[component]
                + placement.scale
                      * (placement.axis[0][component] * local.v[0] + placement.axis[1][component] * local.v[1] + placement.axis[2][component] * local.v[2]);
        }
    }

    [[nodiscard]] bool GetModelSurfaces(const XModel& model, const unsigned lod, const XSurface*& surfaces, unsigned& surfaceCount)
    {
        constexpr auto XMODEL_LOD_COUNT = 4u;
        // Referenced or placeholder models can have incomplete render data.
        // Treat that as "no vertex vote"; linker_pc leaves the model with no primary light in that case.
        if (!model.surfs || model.numLods == 0u || lod >= model.numLods || lod >= XMODEL_LOD_COUNT || model.numsurfs == 0u)
            return false;

        const auto& lodInfo = model.lodInfo[lod];
        const auto firstSurface = static_cast<unsigned>(lodInfo.surfIndex);
        const auto surfacesInLod = static_cast<unsigned>(lodInfo.numsurfs);
        if (surfacesInLod == 0u || firstSurface >= model.numsurfs || firstSurface + surfacesInLod > model.numsurfs)
            return false;

        surfaces = &model.surfs[firstSurface];
        surfaceCount = surfacesInLod;
        return true;
    }

    [[nodiscard]] bool PointInLightRegionHull(const GfxLightRegionHull& hull, const float (&relativePoint)[3])
    {
        const float points[9]{
            relativePoint[0],
            relativePoint[1],
            relativePoint[2],
            relativePoint[0] + relativePoint[1],
            relativePoint[0] - relativePoint[1],
            relativePoint[0] + relativePoint[2],
            relativePoint[0] - relativePoint[2],
            relativePoint[1] + relativePoint[2],
            relativePoint[1] - relativePoint[2],
        };

        for (auto axis = 0uz; axis < 9uz; axis++)
        {
            if (hull.kdopHalfSize[axis] <= std::fabs(points[axis] - hull.kdopMidPoint[axis]))
                return false;
        }

        if (hull.axisCount > 0u && !hull.axis)
            return false;

        for (auto axisIndex = 0u; axisIndex < hull.axisCount; axisIndex++)
        {
            const auto& axis = hull.axis[axisIndex];
            const auto midpointAlongDir = Dot3(relativePoint, axis.dir);
            if (axis.halfSize <= std::fabs(midpointAlongDir - axis.midPoint))
                return false;
        }

        return true;
    }

    constexpr auto WORLD_TRACE_CONTENTS = 0x2001;
    constexpr auto WORLD_TRACE_EPSILON = 0.125f;

    struct WorldTrace
    {
        float start[3];
        float end[3];
        float invDelta[3];
        float delta[3];
    };

    [[nodiscard]] std::optional<float> TraceWorldBrush(const WorldTrace& trace, const cbrush_t& brush, const float fraction)
    {
        auto enterFrac = 0.0f;
        auto leaveFrac = fraction;
        auto hasLeadSide = false;
        auto allSolid = true;

        const float* bounds[2]{brush.mins, brush.maxs};
        for (auto side = 0uz; side < 2uz; side++)
        {
            const auto sign = side == 0uz ? -1.0f : 1.0f;
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                const auto d1 = static_cast<float>((static_cast<double>(trace.start[axis]) - bounds[side][axis]) * sign);
                const auto d2 = static_cast<float>((static_cast<double>(trace.end[axis]) - bounds[side][axis]) * sign);
                if (d1 <= 0.0f)
                {
                    if (d2 > 0.0f)
                    {
                        const auto f = static_cast<float>(static_cast<double>(d1) * trace.invDelta[axis] * sign);
                        if (enterFrac >= f)
                            return std::nullopt;

                        allSolid = false;
                        if (f - leaveFrac < 0.0f)
                            leaveFrac = f;
                    }

                    continue;
                }

                if (std::min(d1, WORLD_TRACE_EPSILON) <= d2)
                    return std::nullopt;

                const auto f = static_cast<float>((static_cast<double>(d1) - WORLD_TRACE_EPSILON) * trace.invDelta[axis] * sign);
                if (leaveFrac <= f)
                    return std::nullopt;

                if (d2 > 0.0f)
                    allSolid = false;

                if (enterFrac >= f)
                {
                    if (hasLeadSide)
                        continue;
                }
                else
                    enterFrac = f;

                hasLeadSide = true;
            }
        }

        for (auto sideIndex = 0u; sideIndex < brush.numsides; sideIndex++)
        {
            const auto& plane = *brush.sides[sideIndex].plane;
            const auto dist = plane.dist;
            const auto startDot =
                static_cast<float>(static_cast<double>(plane.normal[0]) * trace.start[0] + static_cast<double>(plane.normal[1]) * trace.start[1]
                                   + static_cast<double>(plane.normal[2]) * trace.start[2]);
            const auto endDot = static_cast<float>(static_cast<double>(trace.end[0]) * plane.normal[0] + static_cast<double>(plane.normal[1]) * trace.end[1]
                                                   + static_cast<double>(plane.normal[2]) * trace.end[2]);
            const auto d1 = startDot - dist;
            const auto d2 = endDot - dist;
            if (d1 <= 0.0f)
            {
                if (d2 > 0.0f)
                {
                    const auto delta = d1 - d2;
                    if (static_cast<double>(delta) * leaveFrac < d1)
                    {
                        leaveFrac = d1 / delta;
                        if (leaveFrac <= enterFrac)
                            return std::nullopt;
                    }

                    allSolid = false;
                }

                continue;
            }

            if (std::min(d1, WORLD_TRACE_EPSILON) <= d2)
                return std::nullopt;

            if (d2 > 0.0f)
                allSolid = false;

            const auto delta = d1 - d2;
            const auto offset = d1 - WORLD_TRACE_EPSILON;
            if (static_cast<double>(delta) * enterFrac < offset)
            {
                enterFrac = offset / delta;
                if (leaveFrac <= enterFrac)
                    return std::nullopt;
            }

            hasLeadSide = true;
        }

        if (hasLeadSide)
            return enterFrac;

        if (allSolid)
            return 0.0f;

        return std::nullopt;
    }

    [[nodiscard]] bool SightTraceWorldBrush(const WorldTrace& trace, const cbrush_t& brush)
    {
        auto enterFrac = 0.0f;
        auto leaveFrac = 1.0f;

        const float* bounds[2]{brush.mins, brush.maxs};
        for (auto side = 0uz; side < 2uz; side++)
        {
            const auto sign = side == 0uz ? -1.0L : 1.0L;
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                const auto d1 = static_cast<float>((static_cast<long double>(trace.start[axis]) - bounds[side][axis]) * sign);
                const auto d2 = static_cast<float>((static_cast<long double>(trace.end[axis]) - bounds[side][axis]) * sign);
                if (d1 > 0.0f)
                {
                    if (d2 > 0.0f)
                        return false;

                    const auto f = static_cast<float>(static_cast<long double>(d1) * trace.invDelta[axis] * sign);
                    if (leaveFrac <= f)
                        return false;
                    if (enterFrac < f)
                        enterFrac = f;
                }
                else if (d2 > 0.0f)
                {
                    const auto f = static_cast<float>(static_cast<long double>(d1) * trace.invDelta[axis] * sign);
                    if (enterFrac >= f)
                        return false;
                    if (f < leaveFrac)
                        leaveFrac = f;
                }
            }
        }

        for (auto sideIndex = 0u; sideIndex < brush.numsides; sideIndex++)
        {
            const auto& plane = *brush.sides[sideIndex].plane;
            const auto dot = [&plane](const float (&point)[3])
            {
                return static_cast<float>(static_cast<long double>(plane.normal[1]) * point[1] + static_cast<long double>(plane.normal[0]) * point[0]
                                          + static_cast<long double>(point[2]) * plane.normal[2]);
            };

            const auto d1 = static_cast<float>(static_cast<long double>(dot(trace.start)) - plane.dist);
            const auto d2 = static_cast<float>(static_cast<long double>(dot(trace.end)) - plane.dist);
            if (d1 > 0.0f)
            {
                if (d2 > 0.0f)
                    return false;

                const auto delta = static_cast<float>(static_cast<long double>(d1) - d2);
                if (static_cast<long double>(delta) * enterFrac < d1)
                {
                    enterFrac = static_cast<float>(static_cast<long double>(d1) / delta);
                    if (leaveFrac <= enterFrac)
                        return false;
                }
            }
            else if (d2 > 0.0f)
            {
                const auto delta = static_cast<float>(static_cast<long double>(d1) - d2);
                if (static_cast<long double>(delta) * leaveFrac < d1)
                {
                    leaveFrac = static_cast<float>(static_cast<long double>(d1) / delta);
                    if (leaveFrac <= enterFrac)
                        return false;
                }
            }
        }

        return true;
    }

    void CrossTrace(const float* a, const float* b, float* out)
    {
        out[0] = static_cast<float>(static_cast<double>(a[1]) * b[2] - static_cast<double>(a[2]) * b[1]);
        out[1] = static_cast<float>(static_cast<double>(a[2]) * b[0] - static_cast<double>(b[2]) * a[0]);
        out[2] = static_cast<float>(static_cast<double>(b[1]) * a[0] - static_cast<double>(a[1]) * b[0]);
    }

    [[nodiscard]] float DotTrace(const float* a, const float* b)
    {
        return static_cast<float>(static_cast<double>(a[1]) * b[1] + static_cast<double>(a[0]) * b[0] + static_cast<double>(a[2]) * b[2]);
    }

    [[nodiscard]] std::optional<float> TraceWorldTriangle(const WorldTrace& trace, const float* v0, const float* v1, const float* v2, const float fraction)
    {
        const float e1[3]{v0[0] - v1[0], v0[1] - v1[1], v0[2] - v1[2]};
        const float e2[3]{v0[0] - v2[0], v0[1] - v2[1], v0[2] - v2[2]};
        float normal[3];
        CrossTrace(e2, e1, normal);

        const auto facing = static_cast<float>(static_cast<double>(trace.delta[0]) * normal[0] + static_cast<double>(trace.delta[1]) * normal[1]
                                               + static_cast<double>(trace.delta[2]) * normal[2]);
        if (facing >= 0.0f)
            return std::nullopt;

        const float toStart[3]{v0[0] - trace.start[0], v0[1] - trace.start[1], v0[2] - trace.start[2]};
        const auto dist = static_cast<float>(static_cast<double>(normal[0]) * toStart[0] + static_cast<double>(normal[1]) * toStart[1]
                                             + static_cast<double>(normal[2]) * toStart[2]);
        if (dist > 0.0f || static_cast<double>(facing) * fraction >= dist)
            return std::nullopt;

        float side[3];
        CrossTrace(trace.delta, toStart, side);
        const auto along1 =
            static_cast<float>(static_cast<double>(side[1]) * e1[1] + static_cast<double>(side[0]) * e1[0] + static_cast<double>(side[2]) * e1[2]);
        if (along1 > 0.0f || facing > along1)
            return std::nullopt;

        const auto along2 = DotTrace(side, e2);
        if (along2 < 0.0f || facing > static_cast<double>(along1) - along2)
            return std::nullopt;

        return dist / facing;
    }

    void CollectTraceLeafBrushes(const clipMap_t& clipMap, const size_t nodeIndex, std::vector<uint8_t>& brushUsed)
    {
        if (nodeIndex >= clipMap.leafbrushNodesCount)
            return;

        const auto& node = clipMap.leafbrushNodes[nodeIndex];
        if ((node.contents & WORLD_TRACE_CONTENTS) == 0)
            return;

        if (node.leafBrushCount > 0)
        {
            for (auto i = 0; i < node.leafBrushCount; i++)
            {
                const auto brush = node.data.leaf.brushes[i];
                if (brush < brushUsed.size())
                    brushUsed[brush] = 1u;
            }

            return;
        }

        if (node.leafBrushCount < 0)
            CollectTraceLeafBrushes(clipMap, nodeIndex + 1uz, brushUsed);

        CollectTraceLeafBrushes(clipMap, nodeIndex + node.data.children.childOffset[0], brushUsed);
        CollectTraceLeafBrushes(clipMap, nodeIndex + node.data.children.childOffset[1], brushUsed);
    }

    void CollectTracePartitions(const clipMap_t& clipMap, const size_t treeIndex, std::vector<uint8_t>& partitionUsed)
    {
        if (treeIndex >= static_cast<size_t>(clipMap.aabbTreeCount))
            return;

        const auto& tree = clipMap.aabbTrees[treeIndex];
        if (tree.childCount != 0u)
        {
            for (auto child = 0u; child < tree.childCount; child++)
                CollectTracePartitions(clipMap, static_cast<size_t>(tree.u.firstChildIndex) + child, partitionUsed);

            return;
        }

        if (tree.u.partitionIndex >= 0 && tree.u.partitionIndex < clipMap.partitionCount)
            partitionUsed[static_cast<size_t>(tree.u.partitionIndex)] = 1u;
    }

    struct WorldTraceCandidates
    {
        std::vector<size_t> brushes;
        std::vector<size_t> triangles;
        std::vector<size_t> aabbTrees;
    };

    [[nodiscard]] WorldTraceCandidates CollectWorldTraceCandidates(const clipMap_t& clipMap)
    {
        std::vector<uint8_t> leafUsed(clipMap.numLeafs);
        std::vector<size_t> nodeStack;
        if (clipMap.numNodes > 0u)
            nodeStack.emplace_back(0uz);
        else if (clipMap.numLeafs > 0u)
            leafUsed[0] = 1u;

        while (!nodeStack.empty())
        {
            const auto nodeIndex = nodeStack.back();
            nodeStack.pop_back();
            for (const auto child : clipMap.nodes[nodeIndex].children)
            {
                if (child >= 0)
                {
                    if (static_cast<size_t>(child) < clipMap.numNodes)
                        nodeStack.emplace_back(static_cast<size_t>(child));
                }
                else if (static_cast<size_t>(-1 - child) < leafUsed.size())
                    leafUsed[static_cast<size_t>(-1 - child)] = 1u;
            }
        }

        WorldTraceCandidates result;
        std::vector<uint8_t> brushUsed(clipMap.numBrushes);
        std::vector<uint8_t> partitionUsed(static_cast<size_t>(std::max(clipMap.partitionCount, 0)));
        std::vector<uint8_t> treeUsed(static_cast<size_t>(std::max(clipMap.aabbTreeCount, 0)));
        for (auto leafIndex = 0u; leafIndex < clipMap.numLeafs; leafIndex++)
        {
            if (!leafUsed[leafIndex])
                continue;

            const auto& leaf = clipMap.leafs[leafIndex];
            if ((leaf.brushContents & WORLD_TRACE_CONTENTS) != 0 && leaf.leafBrushNode != 0)
                CollectTraceLeafBrushes(clipMap, static_cast<size_t>(leaf.leafBrushNode), brushUsed);

            if ((leaf.terrainContents & WORLD_TRACE_CONTENTS) == 0)
                continue;

            for (auto i = 0u; i < leaf.collAabbCount; i++)
            {
                const auto treeIndex = static_cast<size_t>(leaf.firstCollAabbIndex) + i;
                if (treeIndex >= static_cast<size_t>(clipMap.aabbTreeCount))
                    continue;

                const auto materialIndex = clipMap.aabbTrees[treeIndex].materialIndex;
                if (materialIndex < clipMap.numMaterials && (clipMap.materials[materialIndex].contentFlags & WORLD_TRACE_CONTENTS) != 0)
                {
                    CollectTracePartitions(clipMap, treeIndex, partitionUsed);
                    if (!treeUsed[treeIndex])
                    {
                        treeUsed[treeIndex] = 1u;
                        result.aabbTrees.emplace_back(treeIndex);
                    }
                }
            }
        }

        for (auto brushIndex = 0uz; brushIndex < brushUsed.size(); brushIndex++)
        {
            if (brushUsed[brushIndex] && (clipMap.brushes[brushIndex].contents & WORLD_TRACE_CONTENTS) != 0)
                result.brushes.emplace_back(brushIndex);
        }

        for (auto partitionIndex = 0uz; partitionIndex < partitionUsed.size(); partitionIndex++)
        {
            if (!partitionUsed[partitionIndex])
                continue;

            const auto& partition = clipMap.partitions[partitionIndex];
            for (auto tri = 0u; tri < partition.triCount; tri++)
            {
                const auto triIndex = static_cast<size_t>(partition.firstTri) + tri;
                if (triIndex < static_cast<size_t>(clipMap.triCount))
                    result.triangles.emplace_back(triIndex);
            }
        }

        return result;
    }

    void TriangleBounds(const clipMap_t& clipMap, const size_t triIndex, float (&lo)[3], float (&hi)[3])
    {
        constexpr auto big = std::numeric_limits<float>::max();
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            lo[axis] = big;
            hi[axis] = -big;
        }

        for (auto corner = 0uz; corner < 3uz; corner++)
        {
            const auto* v = clipMap.verts[clipMap.triIndices[triIndex * 3uz + corner]].v;
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                lo[axis] = std::min(lo[axis], v[axis]);
                hi[axis] = std::max(hi[axis], v[axis]);
            }
        }
    }

    [[nodiscard]] WorldTrace MakeWorldTrace(const float (&start)[3], const float (&end)[3])
    {
        WorldTrace trace{};
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            trace.start[axis] = start[axis];
            trace.end[axis] = end[axis];
            const auto delta = trace.start[axis] - trace.end[axis];
            trace.invDelta[axis] = delta == 0.0f ? 0.0f : static_cast<float>(1.0 / delta);
            trace.delta[axis] = trace.end[axis] - trace.start[axis];
        }

        return trace;
    }

    class WorldSightTracer
    {
    public:
        explicit WorldSightTracer(const clipMap_t& clipMap)
            : m_clip_map(clipMap)
        {
            const auto candidates = CollectWorldTraceCandidates(clipMap);

            struct Entry
            {
                Candidate candidate;
                float lo[3];
                float hi[3];
            };

            std::vector<Entry> entries;
            for (const auto brushIndex : candidates.brushes)
            {
                Entry entry{
                    .candidate = {.triangle = false, .index = brushIndex}
                };
                std::memcpy(entry.lo, clipMap.brushes[brushIndex].mins, sizeof(entry.lo));
                std::memcpy(entry.hi, clipMap.brushes[brushIndex].maxs, sizeof(entry.hi));
                entries.emplace_back(entry);
            }

            for (const auto treeIndex : candidates.aabbTrees)
            {
                Entry entry{
                    .candidate = {.triangle = true, .index = treeIndex}
                };
                const auto& tree = clipMap.aabbTrees[treeIndex];
                for (auto axis = 0uz; axis < 3uz; axis++)
                {
                    entry.lo[axis] = tree.origin[axis] - tree.halfSize[axis];
                    entry.hi[axis] = tree.origin[axis] + tree.halfSize[axis];
                }
                entries.emplace_back(entry);
            }

            if (entries.empty())
                return;

            m_mins[0] = m_mins[1] = std::numeric_limits<float>::max();
            auto maxs = std::array{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
            for (const auto& entry : entries)
            {
                for (auto axis = 0uz; axis < 2uz; axis++)
                {
                    m_mins[axis] = std::min(m_mins[axis], entry.lo[axis]);
                    maxs[axis] = std::max(maxs[axis], entry.hi[axis]);
                }
            }

            for (auto axis = 0uz; axis < 2uz; axis++)
                m_size[axis] = static_cast<int>((maxs[axis] - m_mins[axis]) / BUCKET_SIZE) + 1;

            m_buckets.resize(static_cast<size_t>(m_size[0]) * static_cast<size_t>(m_size[1]));
            for (const auto& entry : entries)
            {
                for (auto y = Bucket(1, entry.lo[1]); y <= Bucket(1, entry.hi[1]); y++)
                {
                    for (auto x = Bucket(0, entry.lo[0]); x <= Bucket(0, entry.hi[0]); x++)
                        m_buckets[static_cast<size_t>(y) * static_cast<size_t>(m_size[0]) + static_cast<size_t>(x)].emplace_back(entry.candidate);
                }
            }
        }

        [[nodiscard]] bool Blocked(const float (&start)[3], const float (&end)[3]) const
        {
            if (m_buckets.empty())
                return false;

            const auto trace = MakeWorldTrace(start, end);
            for (auto y = Bucket(1, std::min(start[1], end[1])); y <= Bucket(1, std::max(start[1], end[1])); y++)
            {
                for (auto x = Bucket(0, std::min(start[0], end[0])); x <= Bucket(0, std::max(start[0], end[0])); x++)
                {
                    for (const auto& candidate : m_buckets[static_cast<size_t>(y) * static_cast<size_t>(m_size[0]) + static_cast<size_t>(x)])
                    {
                        if (candidate.triangle ? TreeBlocked(trace, candidate.index) : SightTraceWorldBrush(trace, m_clip_map.brushes[candidate.index]))
                            return true;
                    }
                }
            }

            return false;
        }

    private:
        static constexpr auto BUCKET_SIZE = 256.0f;

        [[nodiscard]] static bool CullAabbTree(const WorldTrace& trace, const CollisionAabbTree& tree)
        {
            float mid[3];
            float halfDelta[3];
            float absHalfDelta[3];
            float d[3];
            float e[3];
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                mid[axis] = static_cast<float>((static_cast<double>(trace.start[axis]) + trace.end[axis]) * 0.5);
                halfDelta[axis] = static_cast<float>(static_cast<double>(trace.delta[axis]) * 0.5);
                absHalfDelta[axis] = std::abs(halfDelta[axis]);
                d[axis] = mid[axis] - tree.origin[axis];
                e[axis] = tree.halfSize[axis];

                if (absHalfDelta[axis] + e[axis] < std::abs(d[axis]))
                    return true;
            }

            const auto cross = [&halfDelta, &absHalfDelta, &d, &e](const size_t a, const size_t b)
            {
                const auto distance = std::abs(static_cast<float>(static_cast<double>(halfDelta[a]) * d[b] - static_cast<double>(halfDelta[b]) * d[a]));
                const auto radius = static_cast<float>(static_cast<double>(absHalfDelta[a]) * e[b] + static_cast<double>(e[a]) * absHalfDelta[b]);
                return radius < distance;
            };

            return cross(1uz, 2uz) || cross(2uz, 0uz) || cross(0uz, 1uz);
        }

        [[nodiscard]] bool TreeBlocked(const WorldTrace& trace, const size_t treeIndex) const
        {
            if (treeIndex >= static_cast<size_t>(m_clip_map.aabbTreeCount))
                return false;

            const auto& tree = m_clip_map.aabbTrees[treeIndex];
            if (CullAabbTree(trace, tree))
                return false;

            if (tree.childCount != 0u)
            {
                for (auto child = 0u; child < tree.childCount; child++)
                {
                    if (TreeBlocked(trace, static_cast<size_t>(tree.u.firstChildIndex) + child))
                        return true;
                }

                return false;
            }

            if (tree.u.partitionIndex < 0 || tree.u.partitionIndex >= m_clip_map.partitionCount)
                return false;

            const auto& partition = m_clip_map.partitions[tree.u.partitionIndex];
            for (auto tri = 0u; tri < partition.triCount; tri++)
            {
                const auto* indices = &m_clip_map.triIndices[(static_cast<size_t>(partition.firstTri) + tri) * 3uz];
                if (TraceWorldTriangle(trace, m_clip_map.verts[indices[0]].v, m_clip_map.verts[indices[1]].v, m_clip_map.verts[indices[2]].v, 1.0f))
                    return true;
            }

            return false;
        }

        struct Candidate
        {
            bool triangle;
            size_t index;
        };

        [[nodiscard]] int Bucket(const size_t axis, const float value) const
        {
            return std::clamp(static_cast<int>(std::floor((value - m_mins[axis]) / BUCKET_SIZE)), 0, m_size[axis] - 1);
        }

        const clipMap_t& m_clip_map;
        float m_mins[2]{};
        int m_size[2]{};
        std::vector<std::vector<Candidate>> m_buckets;
    };

    [[nodiscard]] unsigned
        PrimaryLightForModelVertex(const GfxWorld& world, const ComWorld& comWorld, const std::vector<bool>& checkLight, const float (&point)[3])
    {
        for (auto primaryLightIndex = 0u; primaryLightIndex < world.primaryLightCount && primaryLightIndex < comWorld.primaryLightCount; primaryLightIndex++)
        {
            if (!checkLight[primaryLightIndex])
                continue;

            const auto& light = comWorld.primaryLights[primaryLightIndex];
            float relativePoint[3]{point[0] - light.origin[0], point[1] - light.origin[1], point[2] - light.origin[2]};
            const auto lenSq = LengthSquared3(relativePoint);
            if (lenSq > light.radius * light.radius)
                continue;

            if (U8(light.type) == 2u)
            {
                const auto cosHalfFov = light.cosHalfFovExpanded;
                const auto dot = Dot3(relativePoint, light.dir);
                if (cosHalfFov >= 0.0f)
                {
                    if (dot > 0.0f || cosHalfFov * cosHalfFov * lenSq > dot * dot)
                        continue;
                }
                else if (dot > 0.0f && cosHalfFov * cosHalfFov * lenSq < dot * dot)
                {
                    continue;
                }
            }

            if (!world.lightRegion || world.lightRegion[primaryLightIndex].hullCount == 0u)
                return primaryLightIndex;

            const auto& region = world.lightRegion[primaryLightIndex];
            if (!region.hulls)
                continue;

            for (auto hullIndex = 0u; hullIndex < region.hullCount; hullIndex++)
            {
                if (PointInLightRegionHull(region.hulls[hullIndex], relativePoint))
                    return primaryLightIndex;
            }
        }

        return 0u;
    }

    [[nodiscard]] unsigned GetPrimaryLightForModel(
        const GfxWorld& world, const ComWorld& comWorld, const GfxStaticModelDrawInst& drawInst, const float (&mins)[3], const float (&maxs)[3])
    {
        const auto* model = StaticModelGeometry(drawInst.model);
        if (!model || !comWorld.primaryLights)
            return 0u;

        const float boxCenter[3]{
            (mins[0] + maxs[0]) * 0.5f,
            (mins[1] + maxs[1]) * 0.5f,
            (mins[2] + maxs[2]) * 0.5f,
        };
        const float boxHalfSize[3]{boxCenter[0] - mins[0], boxCenter[1] - mins[1], boxCenter[2] - mins[2]};

        std::vector<bool> checkLight(std::min(world.primaryLightCount, comWorld.primaryLightCount));
        auto checkCount = 0u;
        for (auto primaryLightIndex = 0u; primaryLightIndex < world.primaryLightCount && primaryLightIndex < comWorld.primaryLightCount; primaryLightIndex++)
        {
            const auto& light = comWorld.primaryLights[primaryLightIndex];
            const auto lightType = U8(light.type);
            if (lightType != 0u && lightType != 1u && !CullBoxFromPrimaryLight(light, boxCenter, boxHalfSize))
            {
                checkLight[primaryLightIndex] = true;
                checkCount++;
            }
        }

        if (checkCount == 0u)
            return 0u;

        const auto lod = model->numLods > 0u ? static_cast<unsigned>(model->numLods - 1u) : 0u;
        const XSurface* surfaces = nullptr;
        unsigned surfaceCount = 0u;
        if (!GetModelSurfaces(*model, lod, surfaces, surfaceCount))
            return 0u;

        std::vector<unsigned> votes(checkLight.size());
        auto mostVotes = 0u;
        auto bestLight = 0u;
        for (auto surfaceIndex = 0u; surfaceIndex < surfaceCount; surfaceIndex++)
        {
            const auto& surface = surfaces[surfaceIndex];
            if (!surface.verts0)
                continue;

            for (auto vertexIndex = 0u; vertexIndex < surface.vertCount; vertexIndex++)
            {
                float point[3]{};
                TransformPlacementPoint(drawInst.placement, surface.verts0[vertexIndex].xyz, point);
                const auto chosenLight = PrimaryLightForModelVertex(world, comWorld, checkLight, point);
                if (chosenLight >= votes.size())
                    continue;

                votes[chosenLight]++;
                if (chosenLight && votes[chosenLight] > mostVotes)
                {
                    mostVotes = votes[chosenLight];
                    bestLight = chosenLight;
                    if (checkCount == 1u)
                        break;
                }
            }
        }

        return bestLight;
    }

    [[nodiscard]] unsigned RecomputeStaticModelPrimaryLight(
        const GfxWorld& world, const ComWorld& comWorld, const GfxStaticModelDrawInst& drawInst, const float (&mins)[3], const float (&maxs)[3])
    {
        const auto primaryLightIndex = GetPrimaryLightForModel(world, comWorld, drawInst, mins, maxs);
        return primaryLightIndex < world.primaryLightCount ? primaryLightIndex : 0u;
    }

    void FindLightGridEntries(const GfxLightGrid& grid, const unsigned (&pos)[3], const GfxLightGridEntry* (&out)[4])
    {
        out[0] = out[1] = out[2] = out[3] = nullptr;

        const auto rowAxis = grid.rowAxis;
        const auto colAxis = grid.colAxis;
        const auto rowIndex = pos[rowAxis] - grid.mins[rowAxis];
        if (!grid.rowDataStart || !grid.rawRowData || rowIndex >= static_cast<unsigned>(grid.maxs[rowAxis]) - grid.mins[rowAxis] + 1u)
            return;

        const auto rowStart = grid.rowDataStart[rowIndex];
        if (rowStart == 0xFFFFu || 4uz * rowStart + 12uz > grid.rawRowDataSize)
            return;

        const auto* row = reinterpret_cast<const uint8_t*>(grid.rawRowData) + 4uz * rowStart;
        const auto* rowEnd = reinterpret_cast<const uint8_t*>(grid.rawRowData) + grid.rawRowDataSize;
        const auto read16 = [](const uint8_t* p)
        {
            return static_cast<unsigned>(p[0] | (p[1] << 8));
        };
        const auto colStart = read16(row);
        const auto colCount = read16(row + 2);
        const auto zStart = read16(row + 4);
        const auto zCount = read16(row + 6);
        const auto firstEntry = static_cast<unsigned>(row[8] | (row[9] << 8) | (row[10] << 16) | (static_cast<unsigned>(row[11]) << 24));

        auto col = pos[colAxis] - colStart;
        const auto z = pos[2] - zStart;
        if (col + 1u > colCount || z + 1u > zCount)
            return;

        const auto wide = zCount > 0xFFu;
        const auto entry = [&grid](const unsigned index) -> const GfxLightGridEntry*
        {
            return index < grid.entryCount ? &grid.entries[index] : nullptr;
        };
        const auto runZStart = [wide](const uint8_t* run)
        {
            return run[2] + (wide ? static_cast<unsigned>(run[3]) << 8 : 0u);
        };
        const auto runSize = [wide](const uint8_t* run)
        {
            return run[1] != 0u ? (wide ? 4uz : 3uz) : 2uz;
        };

        auto entryIndex = firstEntry;
        const auto* run = row + 12;

        if (col == std::numeric_limits<unsigned>::max())
        {
            const auto runZ = z - runZStart(run);
            const auto index = runZ + entryIndex;
            out[2] = runZ < run[1] ? entry(index) : nullptr;
            out[3] = runZ + 1u < run[1] ? entry(index + 1u) : nullptr;
            return;
        }

        while (col >= run[0])
        {
            if (run[0] == 0u || run + runSize(run) + 4 > rowEnd)
                return;

            entryIndex += static_cast<unsigned>(run[0]) * run[1];
            col -= run[0];
            run += runSize(run);
        }

        if (run[1] != 0u)
        {
            const auto runZ = z - runZStart(run);
            const auto index = entryIndex + runZ + col * run[1];
            out[0] = runZ < run[1] ? entry(index) : nullptr;
            out[1] = runZ + 1u < run[1] ? entry(index + 1u) : nullptr;
            if (col + 1u < run[0])
            {
                out[2] = runZ < run[1] ? entry(index + run[1]) : nullptr;
                out[3] = runZ + 1u < run[1] ? entry(index + run[1] + 1u) : nullptr;
                return;
            }
        }
        else if (col + 1u < run[0])
            return;

        if (pos[colAxis] + 1u == colCount + colStart)
            return;

        const auto runEntries = static_cast<unsigned>(run[0]) * run[1];
        const auto* next = run + runSize(run);
        if (next + 4 > rowEnd)
            return;

        const auto nextZ = z - runZStart(next);
        const auto index = nextZ + runEntries + entryIndex;
        out[2] = nextZ < next[1] ? entry(index) : nullptr;
        out[3] = nextZ + 1u < next[1] ? entry(index + 1u) : nullptr;
    }

    [[nodiscard]] bool LightGridCornerVisible(
        const GfxLightGrid& grid, const WorldSightTracer& tracer, const unsigned entryIndex, const float (&point)[3], const unsigned (&pos)[3])
    {
        float corner[3]{
            static_cast<float>(static_cast<double>(pos[0]) * 32.0 - 131072.0),
            static_cast<float>(static_cast<double>(pos[1]) * 32.0 - 131072.0),
            static_cast<float>(static_cast<double>(pos[2]) * 64.0 - 131072.0),
        };
        corner[grid.rowAxis] = static_cast<float>(static_cast<double>(8u * (entryIndex & 4u)) + corner[grid.rowAxis]);
        corner[grid.colAxis] = static_cast<float>(static_cast<double>(16u * (entryIndex & 2u)) + corner[grid.colAxis]);
        corner[2] = static_cast<float>(static_cast<double>((entryIndex & 1u) << 6u) + corner[2]);

        float dir[3]{point[0] - corner[0], point[1] - corner[1], point[2] - corner[2]};
        const auto lengthSquared =
            static_cast<float>(static_cast<double>(dir[1]) * dir[1] + static_cast<double>(dir[0]) * dir[0] + static_cast<double>(dir[2]) * dir[2]);
        auto length = static_cast<float>(std::sqrt(static_cast<double>(lengthSquared)));
        if (-length >= 0.0f)
            length = 1.0f;

        const auto scale = static_cast<float>(1.0 / length);
        float end[3];
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            dir[axis] = dir[axis] * scale;
            end[axis] = static_cast<float>(static_cast<double>(dir[axis]) * 0.009999999776482582 + corner[axis]);
        }

        return !tracer.Blocked(point, end);
    }

    [[nodiscard]] unsigned char
        LightGridPrimaryLight(const GfxLightGrid& grid, const WorldSightTracer& tracer, const float (&point)[3], const unsigned char defaultLight)
    {
        if (grid.rowAxis > 1u || grid.colAxis > 1u || grid.rowAxis == grid.colAxis || !grid.entries)
            return defaultLight;

        const auto cellOf = [](const float value, const int shift)
        {
            return static_cast<unsigned>((static_cast<int>(std::floor(value)) + 0x20000) >> shift);
        };

        unsigned pos[3]{cellOf(point[0], 5), cellOf(point[1], 5), cellOf(point[2], 6)};
        const auto rowAxis = grid.rowAxis;
        const auto colAxis = grid.colAxis;

        const auto rowFrac =
            static_cast<double>(static_cast<float>((static_cast<double>(point[rowAxis]) + 131072.0) * 0.03125 - static_cast<double>(pos[rowAxis])));
        const auto colFrac =
            static_cast<double>(static_cast<float>((static_cast<double>(point[colAxis]) + 131072.0) * 0.03125 - static_cast<double>(pos[colAxis])));
        const auto zFrac = static_cast<double>(static_cast<float>((static_cast<double>(point[2]) + 131072.0) * 0.015625 - static_cast<double>(pos[2])));

        float weights[8];
        const auto setPair = [&weights, rowFrac](const size_t index, const double colAndZ)
        {
            const auto both = static_cast<double>(static_cast<float>(colAndZ));
            weights[index] = static_cast<float>(both * (1.0 - rowFrac));
            weights[index + 4uz] = static_cast<float>(both * rowFrac);
        };
        setPair(0uz, (1.0 - colFrac) * (1.0 - zFrac));
        setPair(1uz, (1.0 - colFrac) * zFrac);
        setPair(2uz, (1.0 - zFrac) * colFrac);
        setPair(3uz, zFrac * colFrac);

        const GfxLightGridEntry* entries[8]{};
        const GfxLightGridEntry* quad[4];
        FindLightGridEntries(grid, pos, quad);
        std::copy_n(quad, 4, entries);
        pos[rowAxis]++;
        FindLightGridEntries(grid, pos, quad);
        std::copy_n(quad, 4, entries + 4);
        pos[rowAxis]--;

        auto best = static_cast<unsigned char>(0u);
        auto bestWeight = 0.0f;
        auto found = false;
        for (auto i = 0u; i < 8u; i++)
        {
            const auto bit = (1u << i) & 0xFFu;
            const auto* e = entries[i];
            if (!e)
                continue;

            if (weights[i] < 0.001f)
            {
                entries[i] = nullptr;
                continue;
            }

            auto visible = true;
            if ((bit & static_cast<unsigned char>(e->needsTrace)) != 0u && !LightGridCornerVisible(grid, tracer, i, point, pos))
            {
                if (found)
                {
                    entries[i] = nullptr;
                    continue;
                }

                visible = false;
            }

            const auto light = static_cast<unsigned char>(e->primaryLightIndex);
            if (!found && visible)
            {
                best = light;
                bestWeight = weights[i];
                found = true;
                std::fill_n(entries, i, nullptr);
                continue;
            }

            if (best == 0u || (light != 0u && (best == 0xFFu || (light != 0xFFu && weights[i] > bestWeight))))
            {
                best = light;
                bestWeight = weights[i];
            }
        }

        if (best == 0xFFu)
            best = defaultLight;

        for (const auto* e : entries)
        {
            if (!e)
                continue;

            const auto light = static_cast<unsigned char>(e->primaryLightIndex);
            if (light != 0xFFu && (light == 0u || light == best))
                return best;
        }

        return defaultLight;
    }

    void PopulateStaticModelGroundLighting(const GfxWorld& world,
                                           const ComWorld& comWorld,
                                           const WorldSightTracer* tracer,
                                           const EntityBlock& block,
                                           GfxStaticModelInst& inst,
                                           GfxStaticModelDrawInst& drawInst)
    {
        const auto gndLt = EntityField(block, "gndLt");
        auto groundLightContainsValidData = gndLt.size() >= 10uz;

        auto b = groundLightContainsValidData ? ParseHexByte(gndLt, 0uz) : std::optional<uint8_t>{static_cast<uint8_t>(0xffu)};
        auto g = groundLightContainsValidData ? ParseHexByte(gndLt, 2uz) : std::optional<uint8_t>{static_cast<uint8_t>(0u)};
        auto r = groundLightContainsValidData ? ParseHexByte(gndLt, 4uz) : std::optional<uint8_t>{static_cast<uint8_t>(0u)};
        auto a = groundLightContainsValidData ? ParseHexByte(gndLt, 6uz) : std::optional<uint8_t>{static_cast<uint8_t>(0u)};
        auto primaryLightIndex = groundLightContainsValidData ? ParseHexByte(gndLt, 8uz) : std::optional<uint8_t>{static_cast<uint8_t>(0u)};
        if (!b || !g || !r || !a || !primaryLightIndex)
            groundLightContainsValidData = false;

        drawInst.primaryLightIndex = static_cast<char>(primaryLightIndex.value_or(0u));

        // linker_pc only preserves the parsed misc_model ground-light color
        // when the model has XModel::flags bit 0 set and the color is non-zero.
        const auto* model = StaticModelGeometry(drawInst.model);
        if (!model || (static_cast<unsigned char>(model->flags) & 1u) == 0u || !groundLightContainsValidData
            || (r.value_or(0u) == 0u && g.value_or(0u) == 0u && b.value_or(0u) == 0u && a.value_or(0u) == 0u))
        {
            inst.groundLighting.packed = 0;
            drawInst.primaryLightIndex = static_cast<char>(RecomputeStaticModelPrimaryLight(world, comWorld, drawInst, inst.mins, inst.maxs));

            if (drawInst.primaryLightIndex == 0 && world.sunPrimaryLightIndex == 1u && tracer)
            {
                const float center[3]{
                    static_cast<float>((static_cast<double>(inst.mins[0]) + inst.maxs[0]) * 0.5),
                    static_cast<float>((static_cast<double>(inst.maxs[1]) + inst.mins[1]) * 0.5),
                    static_cast<float>((static_cast<double>(inst.maxs[2]) + inst.mins[2]) * 0.5),
                };
                drawInst.primaryLightIndex = LightGridPrimaryLight(world.lightGrid, *tracer, center, 1u) == 1u ? 1 : 0;
            }

            return;
        }

        // The linker parses gndLt as B,G,R,A,primaryLightIndex. Runtime
        // GfxColor is stored in R,G,B,A byte order.
        inst.groundLighting.array[0] = static_cast<char>(*r);
        inst.groundLighting.array[1] = static_cast<char>(*g);
        inst.groundLighting.array[2] = static_cast<char>(*b);
        inst.groundLighting.array[3] = static_cast<char>(*a);
    }

    [[nodiscard]] bool StaticModelVertexBounds(
        const XModel& model, const float (&axis)[3][3], const std::array<float, 3>& origin, const float scale, float (&mins)[3], float (&maxs)[3])
    {
        const XSurface* surfaces = nullptr;
        unsigned surfaceCount = 0u;
        if (!GetModelSurfaces(model, 0u, surfaces, surfaceCount))
            return false;

        for (auto component = 0uz; component < 3uz; component++)
        {
            mins[component] = std::numeric_limits<float>::max();
            maxs[component] = std::numeric_limits<float>::lowest();
        }

        auto found = false;
        for (auto surfaceIndex = 0u; surfaceIndex < surfaceCount; surfaceIndex++)
        {
            const auto& surface = surfaces[surfaceIndex];
            if (!surface.verts0)
                return false;

            for (auto vertexIndex = 0u; vertexIndex < surface.vertCount; vertexIndex++)
            {
                const auto& xyz = surface.verts0[vertexIndex].xyz;
                for (auto component = 0uz; component < 3uz; component++)
                {
                    const auto value =
                        static_cast<float>(static_cast<long double>(axis[0][component]) * xyz.x + static_cast<long double>(axis[1][component]) * xyz.y
                                           + static_cast<long double>(axis[2][component]) * xyz.z);
                    if (value < mins[component])
                        mins[component] = value;
                    if (maxs[component] < value)
                        maxs[component] = value;
                }

                found = true;
            }
        }

        if (!found)
            return false;

        for (auto component = 0uz; component < 3uz; component++)
        {
            mins[component] = static_cast<float>(static_cast<long double>(mins[component]) * scale + origin[component]);
            maxs[component] = static_cast<float>(static_cast<long double>(maxs[component]) * scale + origin[component]);
        }

        return true;
    }

    [[nodiscard]] BspLoadResult PopulateWorldStaticModels(GfxWorld& world,
                                                          const ComWorld& comWorld,
                                                          const clipMap_t* clipMap,
                                                          const std::vector<const EntityBlock*>& staticModelBlocks,
                                                          const std::vector<XAssetInfo<XModel>*>& staticModelDependencies,
                                                          MemoryManager& memory)
    {
        std::optional<WorldSightTracer> tracer;
        if (clipMap)
            tracer.emplace(*clipMap);

        std::vector<std::pair<const EntityBlock*, XModel*>> validStaticModels;
        validStaticModels.reserve(staticModelBlocks.size());
        for (auto i = 0uz; i < staticModelBlocks.size(); i++)
        {
            if (i < staticModelDependencies.size() && staticModelDependencies[i])
                validStaticModels.emplace_back(staticModelBlocks[i], staticModelDependencies[i]->Asset());
        }

        if (!FitsUnsigned(validStaticModels.size()))
            return std::unexpected("too many static model records");

        world.dpvs.smodelCount = static_cast<unsigned>(validStaticModels.size());
        if (validStaticModels.empty())
            return {};

        world.dpvs.smodelDrawInsts = AllocZeroed<GfxStaticModelDrawInst>(memory, validStaticModels.size());
        world.dpvs.smodelInsts = AllocZeroed<GfxStaticModelInst>(memory, validStaticModels.size());

        for (auto modelIndex = 0uz; modelIndex < validStaticModels.size(); modelIndex++)
        {
            const auto& [block, model] = validStaticModels[modelIndex];
            auto& drawInst = world.dpvs.smodelDrawInsts[modelIndex];
            auto& inst = world.dpvs.smodelInsts[modelIndex];
            const auto origin = ParseLinkerFloat3(EntityField(*block, "origin")).value_or(std::array<float, 3>{});
            const auto angles = ParseLinkerFloat3(EntityField(*block, "angles")).value_or(std::array<float, 3>{});
            const auto scale = StaticModelScale(*block);

            float axis[3][3]{};
            AnglesToAxis(angles, axis);

            const auto* geometry = StaticModelGeometry(model);
            drawInst.cullDist = geometry && geometry->numLods > 0
                                    ? static_cast<float>(static_cast<double>(geometry->lodInfo[geometry->numLods - 1].dist) * scale)
                                    : std::numeric_limits<float>::max();
            drawInst.model = model;
            drawInst.placement.scale = scale;
            std::copy(origin.begin(), origin.end(), drawInst.placement.origin);
            std::memcpy(drawInst.placement.axis, axis, sizeof(drawInst.placement.axis));
            // Static model cache slots are runtime state. Zero means uncached;
            // R_CacheStaticModelSurface allocates a cache entry on demand.
            // 0xffff is SMODEL_INDEX_NONE for cache leaves, not for draw insts.

            if ((ParseInt(EntityField(*block, "spawnflags")) & 2) != 0)
                drawInst.flags = 1;

            if (const auto* geometry = StaticModelGeometry(model); geometry && StaticModelVertexBounds(*geometry, axis, origin, scale, inst.mins, inst.maxs))
            {
            }
            else if (clipMap && clipMap->staticModelList && modelIndex < clipMap->numStaticModels)
            {
                std::memcpy(inst.mins, clipMap->staticModelList[modelIndex].absmin, sizeof(inst.mins));
                std::memcpy(inst.maxs, clipMap->staticModelList[modelIndex].absmax, sizeof(inst.maxs));
            }
            else if (model)
            {
                float mins[3]{};
                float maxs[3]{};
                for (auto axisIndex = 0uz; axisIndex < 3uz; axisIndex++)
                {
                    mins[axisIndex] = std::numeric_limits<float>::max();
                    maxs[axisIndex] = std::numeric_limits<float>::lowest();
                }

                for (auto corner = 0u; corner < 8u; corner++)
                {
                    const auto x = (corner & 1u) != 0u ? model->maxs.x : model->mins.x;
                    const auto y = (corner & 2u) != 0u ? model->maxs.y : model->mins.y;
                    const auto z = (corner & 4u) != 0u ? model->maxs.z : model->mins.z;
                    float transformed[3]{};
                    TransformStaticModelPoint(axis, origin, scale, x, y, z, transformed);
                    for (auto axisIndex = 0uz; axisIndex < 3uz; axisIndex++)
                    {
                        mins[axisIndex] = std::min(mins[axisIndex], transformed[axisIndex]);
                        maxs[axisIndex] = std::max(maxs[axisIndex], transformed[axisIndex]);
                    }
                }

                std::memcpy(inst.mins, mins, sizeof(inst.mins));
                std::memcpy(inst.maxs, maxs, sizeof(inst.maxs));
            }

            PopulateStaticModelGroundLighting(world, comWorld, tracer ? &*tracer : nullptr, *block, inst, drawInst);
        }

        return {};
    }

    using StaticModelSortOrder = std::unordered_map<const XModel*, size_t>;

    struct StaticModelCombinedInst
    {
        GfxStaticModelDrawInst drawInst;
        GfxStaticModelInst inst;
    };

    [[nodiscard]] StaticModelSortOrder BuildStaticModelSortOrder(const GfxWorld& world)
    {
        StaticModelSortOrder result;
        if (!world.dpvs.smodelDrawInsts)
            return result;

        for (auto smodelIndex = 0u; smodelIndex < world.dpvs.smodelCount; smodelIndex++)
        {
            const auto* model = world.dpvs.smodelDrawInsts[smodelIndex].model;
            if (model && !result.contains(model))
                result.emplace(model, result.size());
        }

        return result;
    }

    [[nodiscard]] unsigned StaticModelPrimaryLightType(const ComWorld& comWorld, const GfxStaticModelDrawInst& drawInst)
    {
        const auto primaryLightIndex = static_cast<unsigned char>(drawInst.primaryLightIndex);
        if (!comWorld.primaryLights || primaryLightIndex >= comWorld.primaryLightCount)
            return 0u;

        return static_cast<unsigned char>(comWorld.primaryLights[primaryLightIndex].type);
    }

    [[nodiscard]] size_t StaticModelOrder(const StaticModelSortOrder& modelOrder, const XModel* model)
    {
        const auto existing = modelOrder.find(model);
        return existing != modelOrder.end() ? existing->second : std::numeric_limits<size_t>::max();
    }

    void SortWorldStaticModels(GfxWorld& world, const ComWorld& comWorld, const StaticModelSortOrder& modelOrder)
    {
        if (world.dpvs.smodelCount == 0u || !world.dpvs.smodelDrawInsts || !world.dpvs.smodelInsts)
            return;

        std::vector<StaticModelCombinedInst> combined;
        combined.reserve(world.dpvs.smodelCount);
        for (auto smodelIndex = 0u; smodelIndex < world.dpvs.smodelCount; smodelIndex++)
            combined.push_back({world.dpvs.smodelDrawInsts[smodelIndex], world.dpvs.smodelInsts[smodelIndex]});

        // linker_pc sorts combined draw/inst records before it filters static
        // models into world cells. The stock tie-breaker compares XModel
        // pointers; first-seen model order gives us the same deterministic
        // ordering without depending on OAT allocator addresses.
        utils::MsvcSort(combined.begin(),
                        combined.end(),
                        [&comWorld, &modelOrder](const StaticModelCombinedInst& lhs, const StaticModelCombinedInst& rhs)
                        {
                            const auto lhsLightType = StaticModelPrimaryLightType(comWorld, lhs.drawInst);
                            const auto rhsLightType = StaticModelPrimaryLightType(comWorld, rhs.drawInst);
                            if (lhsLightType != rhsLightType)
                                return lhsLightType < rhsLightType;

                            const auto lhsPrimaryLightIndex = static_cast<unsigned char>(lhs.drawInst.primaryLightIndex);
                            const auto rhsPrimaryLightIndex = static_cast<unsigned char>(rhs.drawInst.primaryLightIndex);
                            if (lhsPrimaryLightIndex != rhsPrimaryLightIndex)
                                return lhsPrimaryLightIndex < rhsPrimaryLightIndex;

                            const auto lhsModelOrder = StaticModelOrder(modelOrder, lhs.drawInst.model);
                            const auto rhsModelOrder = StaticModelOrder(modelOrder, rhs.drawInst.model);
                            if (lhsModelOrder != rhsModelOrder)
                                return lhsModelOrder < rhsModelOrder;

                            return static_cast<unsigned char>(lhs.drawInst.reflectionProbeIndex)
                                   < static_cast<unsigned char>(rhs.drawInst.reflectionProbeIndex);
                        });

        for (auto smodelIndex = 0u; smodelIndex < world.dpvs.smodelCount; smodelIndex++)
        {
            world.dpvs.smodelDrawInsts[smodelIndex] = combined[smodelIndex].drawInst;
            world.dpvs.smodelInsts[smodelIndex] = combined[smodelIndex].inst;
        }
    }

    [[nodiscard]] bool BoundsContain(const float (&outerMins)[3], const float (&outerMaxs)[3], const float (&innerMins)[3], const float (&innerMaxs)[3])
    {
        return outerMins[0] <= innerMins[0] && outerMins[1] <= innerMins[1] && outerMins[2] <= innerMins[2] && outerMaxs[0] >= innerMaxs[0]
               && outerMaxs[1] >= innerMaxs[1] && outerMaxs[2] >= innerMaxs[2];
    }

    [[nodiscard]] int BoxOnPlaneSide(const float (&mins)[3], const float (&maxs)[3], const cplane_s& plane)
    {
        const auto dist = plane.dist;
        const auto planeType = static_cast<unsigned char>(plane.type);
        if (planeType < 3u)
        {
            if (mins[planeType] >= dist)
                return 1;
            if (maxs[planeType] <= dist)
                return 2;

            return 3;
        }

        auto minDist = 0.0f;
        auto maxDist = 0.0f;
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            const auto normal = plane.normal[axis];
            if (normal >= 0.0f)
            {
                minDist += normal * mins[axis];
                maxDist += normal * maxs[axis];
            }
            else
            {
                minDist += normal * maxs[axis];
                maxDist += normal * mins[axis];
            }
        }

        if (minDist >= dist)
            return 1;
        if (maxDist <= dist)
            return 2;

        return 3;
    }

    using StaticModelIndexLists = std::unordered_map<GfxAabbTree*, std::vector<uint16_t>>;

    void AddStaticModelToTreeList(StaticModelIndexLists& staticModelIndexesByTree, GfxAabbTree& tree, const uint16_t staticModelIndex)
    {
        auto& indexes = staticModelIndexesByTree[&tree];
        if (indexes.empty() || indexes.back() != staticModelIndex)
            indexes.emplace_back(staticModelIndex);
    }

    void MoveStaticModelTreeList(StaticModelIndexLists& staticModelIndexesByTree, GfxAabbTree& oldTree, GfxAabbTree& newTree)
    {
        auto existing = staticModelIndexesByTree.find(&oldTree);
        if (existing == staticModelIndexesByTree.end())
            return;

        auto indexes = std::move(existing->second);
        staticModelIndexesByTree.erase(existing);
        auto& targetIndexes = staticModelIndexesByTree[&newTree];
        targetIndexes.insert(targetIndexes.end(), std::make_move_iterator(indexes.begin()), std::make_move_iterator(indexes.end()));
    }

    [[nodiscard]] BspLoadResult CopyAabbTreeToNewAddress(StaticModelIndexLists& staticModelIndexesByTree, GfxAabbTree& oldTree, GfxAabbTree& newTree)
    {
        newTree = oldTree;
        MoveStaticModelTreeList(staticModelIndexesByTree, oldTree, newTree);

        if (oldTree.childCount > 0u)
            return SetAabbTreeChildrenOffset(newTree, AabbTreeChildren(oldTree));

        newTree.childrenOffset = 0;
        return {};
    }

    [[nodiscard]] BspLoadResult AppendStaticModelOnlyChild(StaticModelIndexLists& staticModelIndexesByTree,
                                                           GfxAabbTree& tree,
                                                           const GfxStaticModelInst& smodelInst,
                                                           MemoryManager& memory)
    {
        if (tree.childCount == std::numeric_limits<uint16_t>::max())
            return std::unexpected("too many AABB tree children");

        const auto oldChildCount = tree.childCount;
        auto* oldChildren = AabbTreeChildren(tree);
        auto* newChildren = AllocZeroed<GfxAabbTree>(memory, static_cast<size_t>(oldChildCount) + 1uz);
        for (auto childIndex = 0u; childIndex < oldChildCount; childIndex++)
        {
            auto result = CopyAabbTreeToNewAddress(staticModelIndexesByTree, oldChildren[childIndex], newChildren[childIndex]);
            if (!result)
                return std::unexpected(std::move(result.error()));
        }

        if (auto result = SetAabbTreeChildrenOffset(tree, newChildren); !result)
            return std::unexpected(std::move(result.error()));

        auto& newChild = newChildren[oldChildCount];
        std::memcpy(newChild.mins, smodelInst.mins, sizeof(newChild.mins));
        std::memcpy(newChild.maxs, smodelInst.maxs, sizeof(newChild.maxs));
        tree.childCount = static_cast<uint16_t>(oldChildCount + 1u);
        return {};
    }

    [[nodiscard]] BspLoadResult AddStaticModelToAabbTree_r(
        const GfxWorld& world, StaticModelIndexLists& staticModelIndexesByTree, GfxAabbTree& tree, const uint16_t staticModelIndex, MemoryManager& memory)
    {
        AddStaticModelToTreeList(staticModelIndexesByTree, tree, staticModelIndex);

        if (tree.childCount == 0u || tree.childrenOffset == 0)
            return {};

        const auto& smodelInst = world.dpvs.smodelInsts[staticModelIndex];
        auto* children = AabbTreeChildren(tree);

        // linker_pc descends through the one child that fully contains the
        // static model bounds. If none contains it, it reuses an existing
        // static-model-only child or appends a new one; it does not fan out to
        // all overlapping children. This tree mutation is required for the
        // SIMPLE_AABBTREES lump to reach the same fixed point as linker_pc.
        for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
        {
            auto& child = children[childIndex];
            if (BoundsContain(child.mins, child.maxs, smodelInst.mins, smodelInst.maxs))
            {
                return AddStaticModelToAabbTree_r(world, staticModelIndexesByTree, child, staticModelIndex, memory);
            }
        }

        for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
        {
            auto& child = children[childIndex];
            if (child.surfaceCount == 0u)
            {
                ExpandBounds(smodelInst.mins, smodelInst.maxs, child.mins, child.maxs);
                return AddStaticModelToAabbTree_r(world, staticModelIndexesByTree, child, staticModelIndex, memory);
            }
        }

        if (auto result = AppendStaticModelOnlyChild(staticModelIndexesByTree, tree, smodelInst, memory); !result)
            return std::unexpected(std::move(result.error()));

        children = AabbTreeChildren(tree);
        return AddStaticModelToAabbTree_r(world, staticModelIndexesByTree, children[tree.childCount - 1u], staticModelIndex, memory);
    }

    [[nodiscard]] BspLoadResult AddStaticModelToCell(
        const GfxWorld& world, StaticModelIndexLists& staticModelIndexesByTree, const uint16_t staticModelIndex, const int cellIndex, MemoryManager& memory)
    {
        if (cellIndex < 0 || cellIndex >= world.dpvsPlanes.cellCount || !world.cells)
            return std::unexpected("static model references invalid cell");

        auto& cell = world.cells[cellIndex];
        if (!cell.aabbTree)
            return {};

        const auto existing = staticModelIndexesByTree.find(cell.aabbTree);
        if (existing != staticModelIndexesByTree.end() && !existing->second.empty() && existing->second.back() == staticModelIndex)
            return {};

        return AddStaticModelToAabbTree_r(world, staticModelIndexesByTree, *cell.aabbTree, staticModelIndex, memory);
    }

    [[nodiscard]] BspLoadResult FilterStaticModelIntoCells_r(const GfxWorld& world,
                                                             StaticModelIndexLists& staticModelIndexesByTree,
                                                             const uint16_t staticModelIndex,
                                                             const uint16_t* node,
                                                             const float (&mins)[3],
                                                             const float (&maxs)[3],
                                                             MemoryManager& memory)
    {
        while (true)
        {
            if (!node)
                return std::unexpected("world node stream is missing");

            const auto cellValue = static_cast<int>(node[0]);
            const auto planeIndex = cellValue - world.dpvsPlanes.cellCount - 1;
            if (planeIndex < 0)
                return cellValue != 0 ? AddStaticModelToCell(world, staticModelIndexesByTree, staticModelIndex, cellValue - 1, memory) : BspLoadResult{};

            if (planeIndex >= world.planeCount || !world.dpvsPlanes.planes)
                return std::unexpected("world node stream references invalid plane");

            const auto& plane = world.dpvsPlanes.planes[planeIndex];
            const auto boxSide = BoxOnPlaneSide(mins, maxs, plane);
            if (boxSide == 3)
            {
                const auto* rightNode = node + node[1];
                const auto planeType = static_cast<unsigned char>(plane.type);
                if (planeType >= 3u)
                {
                    auto result = FilterStaticModelIntoCells_r(world, staticModelIndexesByTree, staticModelIndex, node + 2, mins, maxs, memory);
                    if (!result)
                        return std::unexpected(std::move(result.error()));
                }
                else
                {
                    float frontMins[3]{mins[0], mins[1], mins[2]};
                    float backMaxs[3]{maxs[0], maxs[1], maxs[2]};
                    frontMins[planeType] = plane.dist;
                    backMaxs[planeType] = plane.dist;

                    if (maxs[planeType] > plane.dist)
                    {
                        auto result = FilterStaticModelIntoCells_r(world, staticModelIndexesByTree, staticModelIndex, node + 2, frontMins, maxs, memory);
                        if (!result)
                            return std::unexpected(std::move(result.error()));
                    }

                    return FilterStaticModelIntoCells_r(world, staticModelIndexesByTree, staticModelIndex, rightNode, mins, backMaxs, memory);
                }

                node = rightNode;
                continue;
            }

            if (boxSide == 1)
            {
                node += 2;
                continue;
            }

            if (boxSide == 2)
            {
                node += node[1];
                continue;
            }

            return std::unexpected("world node plane-side classification failed");
        }
    }

    [[nodiscard]] BspLoadResult CommitStaticModelAabbTreeIndexes(StaticModelIndexLists& staticModelIndexesByTree, MemoryManager& memory)
    {
        for (auto& [tree, indexes] : staticModelIndexesByTree)
        {
            std::sort(indexes.begin(), indexes.end());

            if (!FitsUint16(indexes.size()))
                return std::unexpected("too many static model indexes in world AABB tree");

            tree->smodelIndexCount = static_cast<uint16_t>(indexes.size());
            if (!indexes.empty())
            {
                tree->smodelIndexes = AllocZeroed<uint16_t>(memory, indexes.size());
                std::copy(indexes.begin(), indexes.end(), tree->smodelIndexes);
            }
        }

        return {};
    }

    [[nodiscard]] unsigned
        SortGfxAabbTreeChildren(const GfxWorld& world, const float (&mins)[3], const float (&maxs)[3], uint16_t* staticModels, const unsigned staticModelCount)
    {
        auto childCount = 0u;
        for (auto staticModelOffset = 0u; staticModelOffset < staticModelCount; staticModelOffset++)
        {
            const auto staticModelIndex = staticModels[staticModelOffset];
            const auto& smodelInst = world.dpvs.smodelInsts[staticModelIndex];
            if (!BoundsContain(mins, maxs, smodelInst.mins, smodelInst.maxs))
                continue;

            std::swap(staticModels[childCount], staticModels[staticModelOffset]);
            childCount++;
        }

        return childCount < 2u ? 0u : childCount;
    }

    [[nodiscard]] BspLoadResult
        AddSortedStaticModelChild(GfxAabbTree& tree, uint16_t*& smodelIndexes, unsigned& remainingModelCount, const unsigned childModelCount)
    {
        if (childModelCount == 0u)
            return {};

        if (tree.childCount == std::numeric_limits<uint16_t>::max())
            return std::unexpected("too many sorted AABB tree children");

        auto* children = AabbTreeChildren(tree);
        auto& childTree = children[tree.childCount++];
        childTree.smodelIndexCount = static_cast<uint16_t>(childModelCount);
        childTree.smodelIndexes = smodelIndexes;
        smodelIndexes += childModelCount;
        remainingModelCount -= childModelCount;
        return {};
    }

    [[nodiscard]] BspLoadResult SortGfxAabbTree(const GfxWorld& world, GfxAabbTree& tree, MemoryManager& memory)
    {
        if (tree.smodelIndexCount > 1u)
            std::sort(tree.smodelIndexes, tree.smodelIndexes + tree.smodelIndexCount);

        if (tree.childCount > 0u)
        {
            auto* children = AabbTreeChildren(tree);
            for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
            {
                auto result = SortGfxAabbTree(world, children[childIndex], memory);
                if (!result)
                    return std::unexpected(std::move(result.error()));
            }

            return {};
        }

        float mins[3]{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        float maxs[3]{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
        for (auto smodelOffset = 0u; smodelOffset < tree.smodelIndexCount; smodelOffset++)
        {
            const auto& smodelInst = world.dpvs.smodelInsts[tree.smodelIndexes[smodelOffset]];
            ExpandBounds(smodelInst.mins, smodelInst.maxs, mins, maxs);
        }

        if (tree.surfaceCount == 0u)
        {
            std::memcpy(tree.mins, mins, sizeof(tree.mins));
            std::memcpy(tree.maxs, maxs, sizeof(tree.maxs));
        }

        if (tree.smodelIndexCount < 8u)
            return {};

        const float middle[3]{(mins[0] + maxs[0]) * 0.5f, (mins[1] + maxs[1]) * 0.5f, (mins[2] + maxs[2]) * 0.5f};
        auto* smodelIndexes = tree.smodelIndexes;
        auto remainingModelCount = static_cast<unsigned>(tree.smodelIndexCount);
        unsigned childModelCounts[4]{};

        float childMins[3]{mins[0], mins[1], mins[2]};
        float childMaxs[3]{middle[0], maxs[1], maxs[2]};
        childModelCounts[0] = SortGfxAabbTreeChildren(world, childMins, childMaxs, smodelIndexes, remainingModelCount);
        smodelIndexes += childModelCounts[0];
        remainingModelCount -= childModelCounts[0];

        childMins[0] = middle[0];
        childMins[1] = mins[1];
        childMins[2] = mins[2];
        childMaxs[0] = maxs[0];
        childMaxs[1] = maxs[1];
        childMaxs[2] = maxs[2];
        childModelCounts[1] = SortGfxAabbTreeChildren(world, childMins, childMaxs, smodelIndexes, remainingModelCount);
        smodelIndexes += childModelCounts[1];
        remainingModelCount -= childModelCounts[1];

        childMins[0] = mins[0];
        childMins[1] = mins[1];
        childMins[2] = mins[2];
        childMaxs[0] = maxs[0];
        childMaxs[1] = middle[1];
        childMaxs[2] = maxs[2];
        childModelCounts[2] = SortGfxAabbTreeChildren(world, childMins, childMaxs, smodelIndexes, remainingModelCount);
        smodelIndexes += childModelCounts[2];
        remainingModelCount -= childModelCounts[2];

        childMins[0] = mins[0];
        childMins[1] = middle[1];
        childMins[2] = mins[2];
        childMaxs[0] = maxs[0];
        childMaxs[1] = maxs[1];
        childMaxs[2] = maxs[2];
        childModelCounts[3] = SortGfxAabbTreeChildren(world, childMins, childMaxs, smodelIndexes, remainingModelCount);
        smodelIndexes += childModelCounts[3];
        remainingModelCount -= childModelCounts[3];

        auto childCount = 0u;
        for (const auto childModelCount : childModelCounts)
            childCount += childModelCount != 0u ? 1u : 0u;

        if (childCount == 0u)
            return {};

        if (tree.surfaceCount > 0u)
            childCount++;
        if (remainingModelCount > 0u)
            childCount++;

        auto* children = AllocZeroed<GfxAabbTree>(memory, childCount);
        if (auto result = SetAabbTreeChildrenOffset(tree, children); !result)
            return std::unexpected(std::move(result.error()));

        tree.childCount = 0u;
        if (tree.surfaceCount > 0u)
        {
            auto& childTree = children[tree.childCount++];
            std::memcpy(childTree.mins, tree.mins, sizeof(childTree.mins));
            std::memcpy(childTree.maxs, tree.maxs, sizeof(childTree.maxs));
            childTree.startSurfIndex = tree.startSurfIndex;
            childTree.surfaceCount = tree.surfaceCount;
            childTree.startSurfIndexNoDecal = tree.startSurfIndexNoDecal;
            childTree.surfaceCountNoDecal = tree.surfaceCountNoDecal;
        }

        smodelIndexes = tree.smodelIndexes;
        remainingModelCount = tree.smodelIndexCount;
        for (const auto childModelCount : childModelCounts)
        {
            auto result = AddSortedStaticModelChild(tree, smodelIndexes, remainingModelCount, childModelCount);
            if (!result)
                return std::unexpected(std::move(result.error()));

            if (childModelCount > 0u)
            {
                result = SortGfxAabbTree(world, children[tree.childCount - 1u], memory);
                if (!result)
                    return std::unexpected(std::move(result.error()));
            }
        }

        if (remainingModelCount > 0u)
        {
            auto result = AddSortedStaticModelChild(tree, smodelIndexes, remainingModelCount, remainingModelCount);
            if (!result)
                return std::unexpected(std::move(result.error()));

            result = SortGfxAabbTree(world, children[tree.childCount - 1u], memory);
            if (!result)
                return std::unexpected(std::move(result.error()));
        }

        return {};
    }

    [[nodiscard]] GfxAabbTree* MoveAabbTree_r(GfxAabbTree& tree, GfxAabbTree& newTree, GfxAabbTree* nextChild)
    {
        newTree = tree;
        newTree.childrenOffset = static_cast<int>(reinterpret_cast<char*>(nextChild) - reinterpret_cast<char*>(&newTree));
        if (tree.childCount == 0u)
            return nextChild;

        auto* children = AabbTreeChildren(tree);
        auto* nextFreeTree = nextChild + tree.childCount;
        for (auto childIndex = 0u; childIndex < tree.childCount; childIndex++)
            nextFreeTree = MoveAabbTree_r(children[childIndex], nextChild[childIndex], nextFreeTree);

        return nextFreeTree;
    }

    [[nodiscard]] BspLoadResult FixupGfxAabbTrees(GfxCell& cell, MemoryManager& memory)
    {
        if (!cell.aabbTree)
            return {};

        const auto treeCount = AabbTreeSubtreeCount(*cell.aabbTree);
        if (!FitsInt(treeCount))
            return std::unexpected("too many AABB tree nodes after static model sort");

        auto* newTree = AllocZeroed<GfxAabbTree>(memory, treeCount);
        const auto* nextTree = MoveAabbTree_r(*cell.aabbTree, *newTree, newTree + 1);
        if (nextTree != newTree + treeCount)
            return std::unexpected("AABB tree fixup produced an unexpected node count");

        cell.aabbTree = newTree;
        cell.aabbTreeCount = static_cast<int>(treeCount);
        return {};
    }

    [[nodiscard]] BspLoadResult FixupWorldAabbTrees(GfxWorld& world, MemoryManager& memory)
    {
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount && world.cells; cellIndex++)
        {
            auto result = FixupGfxAabbTrees(world.cells[cellIndex], memory);
            if (!result)
                return std::unexpected(std::move(result.error()));
        }

        return {};
    }

    void ConvertAabbTreeOffsetsForGame(GfxWorld& world)
    {
        constexpr auto GAME_AABB_TREE_SIZE = 44;
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount && world.cells; cellIndex++)
        {
            auto& cell = world.cells[cellIndex];
            for (auto treeIndex = 0; treeIndex < cell.aabbTreeCount && cell.aabbTree; treeIndex++)
            {
                auto& tree = cell.aabbTree[treeIndex];
                tree.childrenOffset = tree.childrenOffset / static_cast<int>(sizeof(GfxAabbTree)) * GAME_AABB_TREE_SIZE;
            }
        }
    }

    [[nodiscard]] BspLoadResult
        PopulateWorldStaticModelAabbTrees(GfxWorld& world, const ComWorld& comWorld, const StaticModelSortOrder& modelOrder, MemoryManager& memory)
    {
        if (world.dpvs.smodelCount == 0u || !world.dpvs.smodelInsts || !world.cells || world.dpvsPlanes.cellCount <= 0)
            return FixupWorldAabbTrees(world, memory);

        if (world.dpvs.smodelCount > std::numeric_limits<uint16_t>::max())
            return std::unexpected("too many static models for AABB tree indexes");

        SortWorldStaticModels(world, comWorld, modelOrder);

        StaticModelIndexLists staticModelIndexesByTree;
        for (auto smodelIndex = 0u; smodelIndex < world.dpvs.smodelCount; smodelIndex++)
        {
            const auto packedIndex = static_cast<uint16_t>(smodelIndex);
            const auto& smodelInst = world.dpvs.smodelInsts[smodelIndex];

            if (world.dpvsPlanes.nodes)
            {
                auto result = FilterStaticModelIntoCells_r(
                    world, staticModelIndexesByTree, packedIndex, world.dpvsPlanes.nodes, smodelInst.mins, smodelInst.maxs, memory);
                if (!result)
                    return std::unexpected(std::move(result.error()));
            }
            else if (auto result = AddStaticModelToCell(world, staticModelIndexesByTree, packedIndex, 0, memory); !result)
            {
                return std::unexpected(std::move(result.error()));
            }
        }

        if (auto result = CommitStaticModelAabbTreeIndexes(staticModelIndexesByTree, memory); !result)
            return std::unexpected(std::move(result.error()));

        // After static models are assigned, linker_pc recursively sorts each
        // tree, splits heavy static-model leaves into smaller buckets, then
        // flattens every cell tree into a contiguous array. The raw
        // SIMPLE_AABBTREES lump is derived from these fixed-up runtime trees.
        for (auto cellIndex = 0; cellIndex < world.dpvsPlanes.cellCount; cellIndex++)
        {
            auto& cell = world.cells[cellIndex];
            if (cell.aabbTree)
            {
                auto result = SortGfxAabbTree(world, *cell.aabbTree, memory);
                if (!result)
                    return std::unexpected(std::move(result.error()));
            }
        }

        return FixupWorldAabbTrees(world, memory);
    }

    [[nodiscard]] bool CullBoxFromLightRegionHull(const GfxLightRegionHull& hull, const float (&center)[3], const float (&halfSize)[3])
    {
        const auto f = [](const double value)
        {
            return static_cast<float>(value);
        };

        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            const auto distance = std::fabs(f(static_cast<double>(center[axis]) - hull.kdopMidPoint[axis]));
            if (static_cast<double>(hull.kdopHalfSize[axis]) + halfSize[axis] <= distance)
                return true;
        }

        constexpr struct
        {
            size_t first;
            size_t second;
            bool sum;
        } diagonals[]{
            {0uz, 1uz, true },
            {0uz, 1uz, false},
            {0uz, 2uz, true },
            {0uz, 2uz, false},
            {1uz, 2uz, true },
            {1uz, 2uz, false},
        };

        for (auto i = 0uz; i < std::size(diagonals); i++)
        {
            const auto& [first, second, sum] = diagonals[i];
            const auto halfSum = f(static_cast<double>(halfSize[second]) + halfSize[first]);
            const auto point = sum ? f(static_cast<double>(center[second]) + center[first]) : f(static_cast<double>(center[first]) - center[second]);
            const auto distance = std::fabs(f(static_cast<double>(point) - hull.kdopMidPoint[3uz + i]));
            if (f(static_cast<double>(hull.kdopHalfSize[3uz + i]) + halfSum) <= distance)
                return true;
        }

        for (auto axisIndex = 0u; axisIndex < hull.axisCount && hull.axis; axisIndex++)
        {
            const auto& axis = hull.axis[axisIndex];
            const auto dot =
                f(static_cast<double>(axis.dir[0]) * center[0] + static_cast<double>(center[1]) * axis.dir[1] + static_cast<double>(axis.dir[2]) * center[2]);
            const auto distance = std::fabs(f(static_cast<double>(dot) - axis.midPoint));
            const auto extent = f(static_cast<double>(std::fabs(axis.dir[1])) * halfSize[1] + static_cast<double>(std::fabs(axis.dir[0])) * halfSize[0]
                                  + static_cast<double>(std::fabs(axis.dir[2])) * halfSize[2]);
            if (f(static_cast<double>(extent) + axis.halfSize) <= distance)
                return true;
        }

        return false;
    }

    [[nodiscard]] bool CullBoxFromLightRegion(const GfxLightRegion& region, const float (&origin)[3], const float (&center)[3], const float (&halfSize)[3])
    {
        if (region.hullCount == 0u || !region.hulls)
            return false;

        const float relativeCenter[3]{center[0] - origin[0], center[1] - origin[1], center[2] - origin[2]};
        for (auto hullIndex = 0u; hullIndex < region.hullCount; hullIndex++)
        {
            if (!CullBoxFromLightRegionHull(region.hulls[hullIndex], relativeCenter, halfSize))
                return false;
        }

        return true;
    }

    void PopulateWorldShadowGeometryLists(GfxWorld& world, const ComWorld& comWorld, MemoryManager& memory)
    {
        if (!world.shadowGeom || world.primaryLightCount == 0u)
            return;

        constexpr auto MTL_GAMEFLAG_CASTS_SHADOW = 0x40u;
        constexpr auto MTL_GAMEFLAG_OWN_PRIMARY_LIGHT = 0x2u;

        const auto lightCount = static_cast<size_t>(world.primaryLightCount);
        std::vector<std::vector<uint16_t>> surfaces(lightCount);
        const auto surfaceCount = world.models && world.modelCount > 0 ? static_cast<size_t>(world.models[0].surfaceCount) : 0uz;
        for (auto surfIndex = 0uz; surfIndex < surfaceCount && world.dpvs.surfaces; surfIndex++)
        {
            const auto& surface = world.dpvs.surfaces[surfIndex];
            const auto gameFlags = surface.material ? static_cast<unsigned>(surface.material->info.gameFlags) : 0u;
            if ((gameFlags & MTL_GAMEFLAG_CASTS_SHADOW) == 0u)
                continue;

            if ((gameFlags & MTL_GAMEFLAG_OWN_PRIMARY_LIGHT) != 0u)
            {
                if (U8(surface.primaryLightIndex) < lightCount)
                    surfaces[U8(surface.primaryLightIndex)].emplace_back(static_cast<uint16_t>(surfIndex));
                continue;
            }

            float center[3];
            float halfSize[3];
            for (auto axis = 0uz; axis < 3uz; axis++)
            {
                center[axis] = static_cast<float>((static_cast<double>(surface.bounds[0][axis]) + surface.bounds[1][axis]) * 0.5);
                halfSize[axis] = center[axis] - surface.bounds[0][axis];
            }

            for (auto& component : halfSize)
                component = static_cast<float>(static_cast<double>(component) + 1.0);

            for (auto lightIndex = static_cast<size_t>(world.sunPrimaryLightIndex) + 1uz; lightIndex < lightCount && lightIndex < comWorld.primaryLightCount;
                 lightIndex++)
            {
                const auto& light = comWorld.primaryLights[lightIndex];
                if (CullBoxFromPrimaryLight(light, center, halfSize))
                    continue;

                if (world.lightRegion && CullBoxFromLightRegion(world.lightRegion[lightIndex], light.origin, center, halfSize))
                    continue;

                surfaces[lightIndex].emplace_back(static_cast<uint16_t>(surfIndex));
            }
        }

        surfaces[0].clear();
        if (world.sunPrimaryLightIndex < lightCount)
            surfaces[world.sunPrimaryLightIndex].clear();

        std::vector<std::vector<uint16_t>> staticModels(lightCount);
        for (auto smodelIndex = 0u; smodelIndex < world.dpvs.smodelCount && world.dpvs.smodelDrawInsts; smodelIndex++)
        {
            const auto lightIndex = U8(world.dpvs.smodelDrawInsts[smodelIndex].primaryLightIndex);
            if (lightIndex < lightCount)
                staticModels[lightIndex].emplace_back(static_cast<uint16_t>(smodelIndex));
        }

        const auto copy = [&memory](const std::vector<uint16_t>& indexes) -> uint16_t*
        {
            if (indexes.empty())
                return nullptr;

            auto* result = AllocZeroed<uint16_t>(memory, indexes.size());
            std::ranges::copy(indexes, result);
            return result;
        };

        for (auto lightIndex = 0uz; lightIndex < lightCount; lightIndex++)
        {
            auto& geometry = world.shadowGeom[lightIndex];
            geometry.surfaceCount = static_cast<uint16_t>(surfaces[lightIndex].size());
            geometry.sortedSurfIndex = copy(surfaces[lightIndex]);
            geometry.smodelCount = static_cast<uint16_t>(staticModels[lightIndex].size());
            geometry.smodelIndex = copy(staticModels[lightIndex]);
        }
    }

    [[nodiscard]] float StaticModelDistanceSquared2D(const float (&point)[2], const GfxStaticModelDrawInst& drawInst)
    {
        const auto x = drawInst.placement.origin[0] - point[0];
        const auto y = drawInst.placement.origin[1] - point[1];
        return static_cast<float>(static_cast<double>(y) * y + static_cast<double>(x) * x);
    }

    [[nodiscard]] unsigned EstimateStaticModelLodCount(LinkerRandomState& random,
                                                       const float (&mins)[2],
                                                       const float (&maxs)[2],
                                                       const std::vector<const GfxStaticModelDrawInst*>& drawInsts,
                                                       const float nearDist,
                                                       const float farDist)
    {
        const auto count = static_cast<unsigned>(drawInsts.size());
        const float center[2]{
            static_cast<float>((static_cast<double>(mins[0]) + maxs[0]) * 0.5),
            static_cast<float>((static_cast<double>(maxs[1]) + mins[1]) * 0.5),
        };
        const float halfSize[2]{center[0] - mins[0], center[1] - mins[1]};
        const auto nearSquared = static_cast<float>(static_cast<double>(nearDist) * nearDist);
        const auto farSquared = static_cast<float>(static_cast<double>(farDist) * farDist);
        const auto tries = std::max(100u, count >> 2u);

        auto best = 0u;
        for (auto attempt = 0u; attempt < tries; attempt++)
        {
            const auto angleFraction = random.NextFloat();
            const auto radiusSquared = random.NextFloat();
            const auto radius = static_cast<float>(std::sqrt(static_cast<double>(radiusSquared)));
            const auto angle = static_cast<float>(static_cast<double>(angleFraction) * 6.283185482025146);
            const auto cosine = static_cast<float>(std::cos(static_cast<double>(angle)));
            const auto sine = static_cast<float>(std::sin(static_cast<double>(angle)));
            const auto unitX = static_cast<float>(static_cast<double>(cosine) * radius);
            const auto unitY = static_cast<float>(static_cast<double>(radius) * sine);
            const float point[2]{
                static_cast<float>(static_cast<double>(halfSize[0]) * unitX + center[0]),
                static_cast<float>(static_cast<double>(halfSize[1]) * unitY + center[1]),
            };

            if (count != best)
            {
                auto seen = 0u;
                auto limit = count - best;
                for (auto i = 0u; i < limit; i++)
                {
                    const auto distanceSquared = StaticModelDistanceSquared2D(point, *drawInsts[i]);
                    if (nearSquared < distanceSquared && farSquared > distanceSquared)
                    {
                        seen++;
                        if (limit < count)
                            limit++;
                    }
                }

                if (best < seen)
                {
                    best = seen;
                    if (seen == count)
                        break;
                }
            }
        }

        return best;
    }

    [[nodiscard]] unsigned StaticModelCacheAllocBits(const XModel& model, const unsigned lod)
    {
        const XSurface* surfaces = nullptr;
        unsigned surfaceCount = 0u;
        auto vertexCount = 0u;
        auto triCount = 0u;
        if (GetModelSurfaces(model, lod, surfaces, surfaceCount))
        {
            for (auto surfaceIndex = 0u; surfaceIndex < surfaceCount; surfaceIndex++)
            {
                vertexCount += surfaces[surfaceIndex].vertCount;
                triCount += surfaces[surfaceIndex].triCount;
            }
        }

        const auto size = std::max(4u * vertexCount, 3u * triCount);
        const auto blocks = (static_cast<int>(size) + 3) / 4 - 1;
        const auto bits = blocks > 0 ? static_cast<unsigned>(std::bit_width(static_cast<unsigned>(blocks))) : (blocks == 0 ? 0u : 32u);
        return std::max(bits, 4u);
    }

    void AssignStaticModelCacheSlots(GfxWorld& world, const StaticModelSortOrder& modelOrder, LinkerRandomState& random)
    {
        constexpr auto MAX_ENTRIES = 512u;
        constexpr auto MIN_INSTANCES = 16u;
        constexpr auto MAX_ALLOC_BITS = 9u;

        if (world.dpvs.smodelCount == 0u || !world.dpvs.smodelDrawInsts)
            return;

        std::vector<const GfxStaticModelDrawInst*> drawInsts;
        drawInsts.reserve(world.dpvs.smodelCount);
        for (auto i = 0u; i < world.dpvs.smodelCount; i++)
            drawInsts.emplace_back(&world.dpvs.smodelDrawInsts[i]);

        utils::MsvcSort(drawInsts.begin(),
                        drawInsts.end(),
                        [&modelOrder](const GfxStaticModelDrawInst* lhs, const GfxStaticModelDrawInst* rhs)
                        {
                            return StaticModelOrder(modelOrder, lhs->model) < StaticModelOrder(modelOrder, rhs->model);
                        });

        struct Entry
        {
            XModel* model;
            unsigned lod;
            unsigned allocBits;
            unsigned count;
        };

        std::vector<Entry> entries;
        for (auto first = 0uz; first < drawInsts.size();)
        {
            auto last = first;
            while (last < drawInsts.size() && drawInsts[last]->model == drawInsts[first]->model)
                last++;

            const std::vector group(drawInsts.begin() + static_cast<std::ptrdiff_t>(first), drawInsts.begin() + static_cast<std::ptrdiff_t>(last));
            first = last;

            auto* model = group.front()->model;
            const auto* geometry = StaticModelGeometry(model);
            if (group.size() < MIN_INSTANCES || !geometry)
                continue;

            const auto lodCount = static_cast<unsigned>(geometry->numLods);
            if (entries.size() + lodCount > MAX_ENTRIES)
                continue;

            float mins[2]{131072.0f, 131072.0f};
            float maxs[2]{-131072.0f, -131072.0f};
            for (const auto* drawInst : group)
            {
                for (auto axis = 0uz; axis < 2uz; axis++)
                {
                    mins[axis] = std::min(mins[axis], drawInst->placement.origin[axis]);
                    maxs[axis] = std::max(maxs[axis], drawInst->placement.origin[axis]);
                }
            }

            auto nearDist = 0.0f;
            for (auto lod = 0u; lod < lodCount && lod < std::size(geometry->lodInfo); lod++)
            {
                const auto farDist = geometry->lodInfo[lod].dist;
                const auto allocBits = StaticModelCacheAllocBits(*geometry, lod);
                if (allocBits <= MAX_ALLOC_BITS)
                {
                    const auto count = EstimateStaticModelLodCount(random, mins, maxs, group, nearDist, farDist);
                    if (count >= MIN_INSTANCES)
                        entries.emplace_back(Entry{.model = model, .lod = lod, .allocBits = allocBits, .count = count});
                }

                nearDist = farDist;
            }
        }

        utils::MsvcSort(entries.begin(),
                        entries.end(),
                        [](const Entry& lhs, const Entry& rhs)
                        {
                            return rhs.count << lhs.allocBits < lhs.count << rhs.allocBits;
                        });

        unsigned used[4]{};
        for (const auto& entry : entries)
        {
            const auto size = std::min(1u << (16u - entry.allocBits), entry.count) << entry.allocBits;
            auto cache = used[1] < used[0] ? 1u : 0u;
            if (used[2] < used[cache])
                cache = 2u;
            if (used[3] < used[cache])
                cache = 3u;
            used[cache] += size;

            if (entry.model->name && entry.model->name[0] == ',')
                continue;

            auto& lodInfo = entry.model->lodInfo[entry.lod];
            lodInfo.smcIndexPlusOne = static_cast<char>(cache + 1u);
            lodInfo.smcAllocBits = static_cast<char>(entry.allocBits);
        }
    }

    [[nodiscard]] BspLoadResult PopulateWorldDynamicEntities(GfxWorld& world, const clipMap_t* clipMap, MemoryManager& memory)
    {
        if (!clipMap)
            return {};

        if (world.dpvsPlanes.cellCount < 0)
            return std::unexpected("negative world cell count");

        const auto nonSunLightCount = NonSunPrimaryLightCount(world);
        if (nonSunLightCount > 0uz)
        {
            // linker_pc emits this runtime shadow visibility buffer zeroed. It
            // is not sourced from a named d3dbsp lump, but its serialized size
            // is derived from the number of non-sun primary lights.
            world.primaryLightEntityShadowVis = AllocZeroed<unsigned int>(memory, nonSunLightCount * 4096uz);
        }

        for (auto dynType = 0uz; dynType < 2uz; dynType++)
        {
            const auto count = static_cast<unsigned>(clipMap->dynEntCount[dynType]);
            world.dpvsDyn.dynEntClientCount[dynType] = count;
            world.dpvsDyn.dynEntClientWordCount[dynType] = (count + 31u) / 32u;

            if (count == 0u)
                continue;

            // These buffers are runtime visibility state. linker_pc emits them
            // zeroed while sizing them from the clipmap dynamic entity counts.
            if (dynType == 0uz)
                world.sceneDynModel = AllocZeroed<GfxSceneDynModel4>(memory, count);
            else
                world.sceneDynBrush = AllocZeroed<GfxSceneDynBrush>(memory, count);

            const auto wordCount = static_cast<size_t>(world.dpvsDyn.dynEntClientWordCount[dynType]);
            const auto cellCount = static_cast<size_t>(world.dpvsPlanes.cellCount);
            if (cellCount > 0uz)
                world.dpvsDyn.dynEntCellBits[dynType] = AllocZeroed<unsigned int>(memory, wordCount * cellCount);

            for (auto viewIndex = 0uz; viewIndex < 3uz; viewIndex++)
                world.dpvsDyn.dynEntVisData[dynType][viewIndex] = AllocZeroed<raw_byte16>(memory, 32uz * wordCount);

            if (nonSunLightCount > 0uz)
                world.primaryLightDynEntShadowVis[dynType] = AllocZeroed<unsigned int>(memory, static_cast<size_t>(count) * nonSunLightCount);
        }

        if (world.dpvsDyn.dynEntClientCount[0] > 0u)
            world.nonSunPrimaryLightForModelDynEnt = AllocZeroed<char>(memory, world.dpvsDyn.dynEntClientCount[0]);

        return {};
    }

    void PopulateWorldRuntimeData(GfxWorld& world, MemoryManager& memory)
    {
        const auto cellCount = static_cast<size_t>(std::max(world.dpvsPlanes.cellCount, 0));
        const auto cellWordCount = (cellCount + 31uz) >> 5uz;

        // R_LoadWorldRuntime derives these runtime DPVS buffers after raw BSP
        // loading. They are serialized into fastfiles by linker_pc, but they do
        // not have dedicated d3dbsp lumps.
        world.cellBitsCount = static_cast<int>(16uz * ((cellCount + 127uz) >> 7uz));
        if (cellCount > 0uz)
        {
            if (!world.cellCasterBits)
                world.cellCasterBits = AllocZeroed<unsigned int>(memory, cellCount * cellWordCount);
            if (!world.dpvsPlanes.sceneEntCellBits)
                world.dpvsPlanes.sceneEntCellBits = AllocZeroed<unsigned int>(memory, cellCount * 0x100uz);
        }

        if (world.modelCount > 0 && world.models)
        {
            world.dpvs.staticSurfaceCount = world.models[0].surfaceCount;
            world.dpvs.staticSurfaceCountNoDecal = world.models[0].surfaceCountNoDecal;
        }

        if (world.dpvs.staticSurfaceCount > 0u)
        {
            world.dpvs.litSurfsBegin = 0u;
            if (world.dpvs.litSurfsEnd == 0u || world.dpvs.litSurfsEnd > world.dpvs.staticSurfaceCount)
                world.dpvs.litSurfsEnd = world.dpvs.staticSurfaceCount;
            if (world.dpvs.decalSurfsBegin == 0u && world.dpvs.decalSurfsEnd == 0u)
            {
                world.dpvs.decalSurfsBegin = world.dpvs.staticSurfaceCount;
                world.dpvs.decalSurfsEnd = world.dpvs.staticSurfaceCount;
            }
            if (world.dpvs.emissiveSurfsBegin == 0u && world.dpvs.emissiveSurfsEnd == 0u)
            {
                world.dpvs.emissiveSurfsBegin = world.dpvs.staticSurfaceCount;
                world.dpvs.emissiveSurfsEnd = world.dpvs.staticSurfaceCount;
            }
        }

        world.dpvs.smodelVisDataCount = 4u * ((world.dpvs.smodelCount + 127u) >> 7u);
        world.dpvs.surfaceVisDataCount = 4u * ((world.dpvs.staticSurfaceCount + 127u) >> 7u);

        for (auto viewIndex = 0uz; viewIndex < 3uz; viewIndex++)
        {
            if (world.dpvs.smodelCount > 0u && !world.dpvs.smodelVisData[viewIndex])
                world.dpvs.smodelVisData[viewIndex] = AllocZeroed<char>(memory, world.dpvs.smodelCount);
            if (world.dpvs.staticSurfaceCount > 0u && !world.dpvs.surfaceVisData[viewIndex])
                world.dpvs.surfaceVisData[viewIndex] = AllocZeroed<char>(memory, world.dpvs.staticSurfaceCount);
        }

        if (world.dpvs.smodelCount > 0u && !world.dpvs.lodData)
            world.dpvs.lodData = AllocZeroed<raw_uint128>(memory, 2uz * world.dpvs.smodelVisDataCount);

        if (world.dpvs.staticSurfaceCount > 0u)
        {
            if (!world.dpvs.surfaceMaterials)
                world.dpvs.surfaceMaterials = AllocZeroed<GfxDrawSurf>(memory, world.dpvs.staticSurfaceCount);
            if (!world.dpvs.surfaceCastsSunShadow)
                world.dpvs.surfaceCastsSunShadow = AllocZeroed<raw_uint128>(memory, world.dpvs.surfaceVisDataCount);
        }

        const auto sortedSurfIndexCount = static_cast<size_t>(world.dpvs.staticSurfaceCount + world.dpvs.staticSurfaceCountNoDecal);
        if (sortedSurfIndexCount > 0uz && !world.dpvs.sortedSurfIndex)
        {
            world.dpvs.sortedSurfIndex = AllocZeroed<uint16_t>(memory, sortedSurfIndexCount);
            for (auto i = 0uz; i < sortedSurfIndexCount; i++)
            {
                const auto sourceIndex = world.surfaceCount > 0 ? i % static_cast<size_t>(world.surfaceCount) : 0uz;
                world.dpvs.sortedSurfIndex[i] = static_cast<uint16_t>(std::min(sourceIndex, static_cast<size_t>(UINT16_MAX)));
            }
        }
    }

    struct DpvsNodeLoad
    {
        int planeIndex = -1;
        int children[2]{};
        int cellIndex = -2;
    };

    [[nodiscard]] bool SetDpvsNodeCells_r(std::vector<DpvsNodeLoad>& nodes, std::vector<uint8_t>& visitState, const size_t nodeIndex, const size_t rawNodeCount)
    {
        if (nodeIndex >= nodes.size())
            return false;

        if (nodeIndex >= rawNodeCount)
            return true;

        if (visitState[nodeIndex] == 1u)
            return false;

        if (visitState[nodeIndex] == 2u)
            return true;

        visitState[nodeIndex] = 1u;
        auto& node = nodes[nodeIndex];
        if (!SetDpvsNodeCells_r(nodes, visitState, static_cast<size_t>(node.children[0]), rawNodeCount)
            || !SetDpvsNodeCells_r(nodes, visitState, static_cast<size_t>(node.children[1]), rawNodeCount))
        {
            return false;
        }

        node.cellIndex = -2;
        if (nodes[static_cast<size_t>(node.children[0])].cellIndex == nodes[static_cast<size_t>(node.children[1])].cellIndex)
            node.cellIndex = nodes[static_cast<size_t>(node.children[0])].cellIndex;

        visitState[nodeIndex] = 2u;
        return true;
    }

    [[nodiscard]] bool CountDpvsNodeStream_r(const std::vector<DpvsNodeLoad>& nodes, const size_t nodeIndex, size_t& count)
    {
        if (nodeIndex >= nodes.size())
            return false;

        const auto& node = nodes[nodeIndex];
        if (node.cellIndex != -2)
        {
            count++;
            return true;
        }

        count += 2uz;
        return CountDpvsNodeStream_r(nodes, static_cast<size_t>(node.children[0]), count)
               && CountDpvsNodeStream_r(nodes, static_cast<size_t>(node.children[1]), count);
    }

    [[nodiscard]] bool WriteDpvsNodeStream_r(const std::vector<DpvsNodeLoad>& nodes, const size_t nodeIndex, const int cellCount, uint16_t*& out)
    {
        const auto& node = nodes[nodeIndex];
        if (node.cellIndex != -2)
        {
            const auto cellValue = node.cellIndex + 1;
            if (cellValue < 0 || cellValue > static_cast<int>(std::numeric_limits<uint16_t>::max()))
                return false;

            *out++ = static_cast<uint16_t>(cellValue);
            return true;
        }

        const auto internalValue = cellCount + node.planeIndex + 1;
        if (internalValue < 0 || internalValue > static_cast<int>(std::numeric_limits<uint16_t>::max()))
            return false;

        auto* current = out;
        *out++ = static_cast<uint16_t>(internalValue);
        auto* rightChildOffset = out++;

        if (!WriteDpvsNodeStream_r(nodes, static_cast<size_t>(node.children[0]), cellCount, out))
            return false;

        const auto offset = static_cast<size_t>(out - current);
        if (!FitsUint16(offset))
            return false;

        *rightChildOffset = static_cast<uint16_t>(offset);
        return WriteDpvsNodeStream_r(nodes, static_cast<size_t>(node.children[1]), cellCount, out);
    }

    [[nodiscard]] BspLoadResult PopulateWorldDpvsNodes(GfxWorld& world, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        const auto* rawNodes = bsp.GetLump(LUMP_NODES);
        const auto* rawLeafs = bsp.GetLump(LUMP_LEAFS);
        if (!rawNodes || rawNodes->data.empty() || !rawLeafs || rawLeafs->data.empty())
        {
            if (world.dpvsPlanes.cellCount <= 0)
                return {};

            // A valid runtime world still needs a root node for bounds-to-cell
            // filtering. A single leaf routes all dynamic entities to cell 0.
            world.nodeCount = 1;
            world.dpvsPlanes.nodes = AllocZeroed<uint16_t>(memory, 1uz);
            world.dpvsPlanes.nodes[0] = 1u;
            return {};
        }

        if (rawNodes->data.size() % RAW_CLIP_NODE_SIZE != 0uz || rawLeafs->data.size() % RAW_LEAF_SIZE != 0uz)
            return std::unexpected("world node/leaf lump has funny size");

        const auto rawNodeCount = RecordCount(*rawNodes, RAW_CLIP_NODE_SIZE);
        const auto rawLeafCount = RecordCount(*rawLeafs, RAW_LEAF_SIZE);
        if (rawNodeCount == 0uz || rawLeafCount == 0uz)
            return std::unexpected("world node tree is empty");

        if (!FitsInt(rawNodeCount) || rawLeafCount > std::numeric_limits<size_t>::max() - rawNodeCount || !FitsInt(rawNodeCount + rawLeafCount))
            return std::unexpected("world node tree is too large");

        std::vector<DpvsNodeLoad> nodes(rawNodeCount + rawLeafCount);
        for (auto nodeIndex = 0uz; nodeIndex < rawNodeCount; nodeIndex++)
        {
            const auto* record = rawNodes->data.data() + nodeIndex * RAW_CLIP_NODE_SIZE;
            auto& node = nodes[nodeIndex];
            node.planeIndex = ReadI32(record);
            node.cellIndex = -2;

            if (node.planeIndex < 0 || node.planeIndex >= world.planeCount)
                return std::unexpected("world node references invalid plane");

            for (auto childIndex = 0uz; childIndex < 2uz; childIndex++)
            {
                const auto rawChild = ReadI32(record, 4uz + childIndex * sizeof(int32_t));
                const auto convertedChild = rawChild < 0 ? static_cast<int64_t>(rawNodeCount) - 1ll - rawChild : static_cast<int64_t>(rawChild);
                if (convertedChild < 0 || static_cast<size_t>(convertedChild) >= nodes.size())
                    return std::unexpected("world node references invalid child");

                node.children[childIndex] = static_cast<int>(convertedChild);
            }
        }

        for (auto leafIndex = 0uz; leafIndex < rawLeafCount; leafIndex++)
        {
            const auto cellIndex = ReadI32(rawLeafs->data.data() + leafIndex * RAW_LEAF_SIZE, RAW_LEAF_CELL_INDEX_OFFSET);
            if (cellIndex < -1 || cellIndex >= world.dpvsPlanes.cellCount)
                return std::unexpected("world leaf references invalid cell");

            nodes[rawNodeCount + leafIndex].cellIndex = cellIndex;
        }

        std::vector<uint8_t> visitState(rawNodeCount);
        if (!SetDpvsNodeCells_r(nodes, visitState, 0uz, rawNodeCount))
            return std::unexpected("world node tree is cyclic or invalid");

        auto streamCount = 0uz;
        if (!CountDpvsNodeStream_r(nodes, 0uz, streamCount) || !FitsInt(streamCount))
            return std::unexpected("world node stream is too large");

        world.nodeCount = static_cast<int>(streamCount);
        world.dpvsPlanes.nodes = AllocZeroed<uint16_t>(memory, streamCount);

        auto* out = world.dpvsPlanes.nodes;
        if (!WriteDpvsNodeStream_r(nodes, 0uz, world.dpvsPlanes.cellCount, out) || static_cast<size_t>(out - world.dpvsPlanes.nodes) != streamCount)
            return std::unexpected("world node stream could not be packed");

        return {};
    }

    [[nodiscard]] BspLoadResult PopulateWorldDpvsPlanes(GfxWorld& world, const clipMap_t* clipMap, const IW3::d3dbsp::File& bsp, MemoryManager& memory)
    {
        if (!clipMap)
            return {};

        if (clipMap->planeCount > 0 && clipMap->planes)
        {
            world.planeCount = clipMap->planeCount;
            world.dpvsPlanes.planes = clipMap->planes;
        }

        return PopulateWorldDpvsNodes(world, bsp, memory);
    }

    struct BuiltClipMap
    {
        clipMap_t* clipMap;
        std::vector<XAssetInfo<XModel>*> staticModelDependencies;
        std::vector<DynModelDependency> dynModelDependencies;
    };

    [[nodiscard]] BspLoadValue<BuiltClipMap>
        BuildClipMapOnce(const std::string& assetName, const IW3::d3dbsp::File& bsp, AssetCreationContext& context, MemoryManager& memory);

    class BuiltClipMapCache final : public IZoneAssetCreationState
    {
    public:
        std::unordered_map<std::string, BspLoadValue<BuiltClipMap>> m_clip_maps;
    };

    [[nodiscard]] BspLoadValue<BuiltClipMap>
        BuildClipMap(const std::string& assetName, const IW3::d3dbsp::File& bsp, AssetCreationContext& context, MemoryManager& memory)
    {
        auto& cache = context.GetZoneAssetCreationState<BuiltClipMapCache>().m_clip_maps;
        if (const auto existing = cache.find(assetName); existing != cache.end())
            return existing->second;

        auto built = BuildClipMapOnce(assetName, bsp, context, memory);
        cache.emplace(assetName, built);
        return built;
    }

    [[nodiscard]] BspLoadValue<BuiltClipMap>
        BuildClipMapOnce(const std::string& assetName, const IW3::d3dbsp::File& bsp, AssetCreationContext& context, MemoryManager& memory)
    {
        auto* clipMap = AllocZeroed<clipMap_t>(memory);
        clipMap->name = memory.Dup(assetName.c_str());

        clipMap->isInUse = 0;

        const auto multiplayer = assetName.starts_with("maps/mp/");
        if (auto result = PopulateClipMap(*clipMap, bsp, multiplayer, memory); !result)
            return std::unexpected(result.error());

        std::vector<EntityBlock> entityBlocks;
        if (const auto* entityLump = bsp.GetLump(LUMP_ENTITIES))
        {
            auto parsedEntityBlocks = ParseEntityBlocks(entityLump->data);
            if (!parsedEntityBlocks)
                return std::unexpected(parsedEntityBlocks.error());
            entityBlocks = std::move(*parsedEntityBlocks);
        }

        const auto staticModelBlocks = StaticModelEntityBlocks(entityBlocks);
        auto staticModelDependencies = LoadStaticModelDependencies(staticModelBlocks, context);
        const auto dynModelBlocks = DynModelEntityBlocks(entityBlocks);
        auto dynModelDependencies = LoadDynModelDependencies(dynModelBlocks, context);
        PopulateStaticModels(*clipMap, staticModelBlocks, staticModelDependencies, memory);
        PopulateDynModelEntities(*clipMap, dynModelBlocks, dynModelDependencies, context, memory);
        PopulateDynBrushEntities(*clipMap, dynModelBlocks, dynModelDependencies, context, memory);

        return BuiltClipMap{
            .clipMap = clipMap,
            .staticModelDependencies = std::move(staticModelDependencies),
            .dynModelDependencies = std::move(dynModelDependencies),
        };
    }

    class ClipMapPvsLoader final : public AssetCreator<AssetClipMapPvs>
    {
    public:
        ClipMapPvsLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return BspWasInvalid(assetName, m_search_path, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();

            auto built = BuildClipMap(assetName, *bsp, context, m_memory);
            if (!built)
            {
                con::error("Could not create clipmap \"{}\" from {}: {}", assetName, bsp->m_file_name, built.error());
                return AssetCreationResult::Failure();
            }
            auto* clipMap = built->clipMap;
            const auto& staticModelDependencies = built->staticModelDependencies;
            const auto& dynModelDependencies = built->dynModelDependencies;

            auto* mapEntsDependency = context.LoadDependency<AssetMapEnts>(assetName);
            if (mapEntsDependency)
                clipMap->mapEnts = mapEntsDependency->Asset();

            AssetRegistration<AssetClipMapPvs> registration(assetName, clipMap);
            if (mapEntsDependency)
                registration.AddDependency(mapEntsDependency);
            for (auto* dependency : staticModelDependencies)
            {
                if (dependency)
                    registration.AddDependency(dependency);
            }
            for (const auto& dependency : dynModelDependencies)
            {
                if (dependency.model)
                    registration.AddDependency(dependency.model);
                if (dependency.physPreset)
                    registration.AddDependency(dependency.physPreset);
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class MapEntsLoader final : public AssetCreator<AssetMapEnts>
    {
    public:
        MapEntsLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return BspWasInvalid(assetName, m_search_path, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();

            const auto* entities = bsp->GetLump(LUMP_ENTITIES);
            if (!entities)
            {
                con::error("Could not create MapEnts \"{}\" from {}: missing entity lump", assetName, bsp->m_file_name);
                return AssetCreationResult::Failure();
            }

            auto entityBlocks = ParseEntityBlocks(entities->data);
            if (!entityBlocks)
            {
                con::error("Could not create MapEnts \"{}\" from {}: {}", assetName, bsp->m_file_name, entityBlocks.error());
                return AssetCreationResult::Failure();
            }

            const auto compiledEntityString = CompileMapEntsEntityString(*entityBlocks);
            const auto entityCharCount = compiledEntityString.size();
            if (!FitsInt(entityCharCount))
            {
                con::error("Could not create MapEnts \"{}\" from {}: entity lump is too large", assetName, bsp->m_file_name);
                return AssetCreationResult::Failure();
            }

            auto* entityString = m_memory.Alloc<char>(std::max(1uz, entityCharCount));
            std::memcpy(entityString, compiledEntityString.data(), compiledEntityString.size());

            auto* mapEnts = m_memory.Alloc<MapEnts>();
            mapEnts->name = m_memory.Dup(assetName.c_str());
            mapEnts->entityString = entityString;
            mapEnts->numEntityChars = static_cast<int>(entityCharCount);

            return AssetCreationResult::Success(context.AddAsset<AssetMapEnts>(assetName, mapEnts));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    [[nodiscard]] BspLoadValue<char*> DecodePathVisRle(const std::vector<std::byte>& data, size_t& offset, const size_t expectedSize, MemoryManager& memory)
    {
        auto* pathVis = expectedSize > 0uz ? AllocZeroed<char>(memory, expectedSize) : nullptr;
        auto outOffset = 0uz;

        while (outOffset < expectedSize)
        {
            if (offset >= data.size())
                return std::unexpected("path visibility RLE ended early");

            const auto marker = std::to_integer<unsigned char>(data[offset++]);
            if ((marker & 0x80u) == 0u)
            {
                const auto zeroCount = static_cast<size_t>(marker);
                if (zeroCount > expectedSize - outOffset || offset >= data.size())
                    return std::unexpected("path visibility zero run exceeds expected size");

                outOffset += zeroCount;
                pathVis[outOffset++] = static_cast<char>(std::to_integer<unsigned char>(data[offset++]));
            }
            else
            {
                const auto literalCount = static_cast<size_t>(static_cast<unsigned char>(~marker));
                if (literalCount > expectedSize - outOffset || literalCount > data.size() - offset)
                    return std::unexpected("path visibility literal run exceeds expected size");

                std::memcpy(pathVis + outOffset, data.data() + offset, literalCount);
                outOffset += literalCount;
                offset += literalCount;
            }
        }

        return pathVis;
    }

    [[nodiscard]] std::vector<std::vector<std::pair<std::string, std::string>>> SpawnVarEntities(const std::vector<std::byte>& lump)
    {
        std::vector<std::vector<std::pair<std::string, std::string>>> entities;
        const auto* text = reinterpret_cast<const char*>(lump.data());
        const auto size = lump.size();

        std::vector<std::string> tokens;
        auto inEntity = false;
        for (auto i = 0uz; i < size && text[i] != '\0'; i++)
        {
            const auto c = text[i];
            if (c == '{' && !inEntity)
            {
                inEntity = true;
                tokens.clear();
            }
            else if (c == '}' && inEntity)
            {
                inEntity = false;
                auto& entity = entities.emplace_back();
                for (auto token = 0uz; token + 1uz < tokens.size(); token += 2uz)
                    entity.emplace_back(std::move(tokens[token]), std::move(tokens[token + 1uz]));
            }
            else if (c == '"' && inEntity)
            {
                const auto close = std::string_view(text + i + 1, size - i - 1).find('"');
                if (close == std::string_view::npos)
                    break;

                tokens.emplace_back(text + i + 1, close);
                i += close + 1uz;
            }
        }

        return entities;
    }

    [[nodiscard]] std::string SpawnVarString(const std::string& value)
    {
        std::string result;
        result.reserve(value.size());
        for (auto i = 0uz; i < value.size(); i++)
        {
            if (value[i] == '\\' && i + 1uz < value.size())
            {
                i++;
                result.push_back(value[i] == 'n' ? '\n' : '\\');
            }
            else
                result.push_back(value[i]);
        }

        return result;
    }

    [[nodiscard]] float AngleNormalize360(const float angle)
    {
        const auto turns = static_cast<double>(static_cast<float>(static_cast<double>(angle) * 0.0027777778450399637));
        const auto normalized = static_cast<float>((turns - std::floor(turns)) * 360.0);
        const auto wrapped = static_cast<float>(static_cast<double>(normalized) - 360.0);
        return wrapped < 0.0f ? normalized : wrapped;
    }

    constexpr std::pair<const char*, nodeType> PATH_NODE_CLASSES[]{
        {"node_pathnode",            NODE_PATHNODE           },
        {"node_cover_stand",         NODE_COVER_STAND        },
        {"node_cover_crouch",        NODE_COVER_CROUCH       },
        {"node_cover_crouch_window", NODE_COVER_CROUCH_WINDOW},
        {"node_cover_prone",         NODE_COVER_PRONE        },
        {"node_cover_right",         NODE_COVER_RIGHT        },
        {"node_cover_left",          NODE_COVER_LEFT         },
        {"node_cover_wide_right",    NODE_COVER_WIDE_RIGHT   },
        {"node_cover_wide_left",     NODE_COVER_WIDE_LEFT    },
        {"node_concealment_stand",   NODE_CONCEALMENT_STAND  },
        {"node_concealment_crouch",  NODE_CONCEALMENT_CROUCH },
        {"node_concealment_prone",   NODE_CONCEALMENT_PRONE  },
        {"node_reacquire",           NODE_REACQUIRE          },
        {"node_balcony",             NODE_BALCONY            },
        {"node_scripted",            NODE_SCRIPTED           },
        {"node_negotiation_begin",   NODE_NEGOTIATION_BEGIN  },
        {"node_negotiation_end",     NODE_NEGOTIATION_END    },
        {"node_turret",              NODE_TURRET             },
        {"node_guard",               NODE_GUARD              },
    };

    constexpr uint16_t PATH_NODE_DISALLOWED_STANCES[NODE_NUMTYPES]{0u, 0u, 4u, 8u, 8u, 0x10u, 0u, 0u, 0u, 0u, 4u, 8u, 0x10u, 0u, 4u, 0u, 1u, 1u, 8u, 0u};

    constexpr uint16_t PATH_NODE_NOT_CHAIN = 2u;
    constexpr uint16_t PATH_NODE_STANCES = 0x1Cu;
    constexpr uint16_t PATH_NODE_TURRET = 0x40u;
    constexpr uint16_t PATH_NODE_ANGLE_VALID = 0x8000u;

    void SpawnPathNode(pathnode_constant_t& node,
                       const nodeType type,
                       const std::vector<std::pair<std::string, std::string>>& entity,
                       ZoneScriptStrings& scriptStrings,
                       AssetRegistration<AssetGameWorldSp>& registration)
    {
        node.fAngle = -1.0f;
        for (const auto& [key, value] : entity)
        {
            const auto is = [&key](const char* name)
            {
                return utils::StringEqualsIgnoreCase(key, name);
            };
            const auto scriptString = [&value, &scriptStrings, &registration](uint16_t& field)
            {
                const auto string = scriptStrings.AddOrGetScriptString(SpawnVarString(value));
                registration.AddScriptString(string);
                field = static_cast<uint16_t>(string);
            };
            const auto vector = [&value]()
            {
                std::array<float, 3> result{};
                (void)std::sscanf(value.c_str(), "%f %f %f", &result[0], &result[1], &result[2]);
                return result;
            };

            if (is("targetname"))
                scriptString(node.targetname);
            else if (is("target"))
                scriptString(node.target);
            else if (is("animscript"))
                scriptString(node.animscript);
            else if (is("script_noteworthy"))
                scriptString(node.script_noteworthy);
            else if (is("script_linkname"))
                scriptString(node.script_linkName);
            else if (is("origin"))
            {
                const auto origin = vector();
                std::memcpy(node.vOrigin, origin.data(), sizeof(node.vOrigin));
            }
            else if (is("angles"))
                node.fAngle = AngleNormalize360(vector()[1]);
            else if (is("radius"))
                node.fRadius = static_cast<float>(std::atof(value.c_str()));
            else if (is("minusedistsq"))
                node.minUseDistSq = static_cast<float>(std::atof(value.c_str()));
            else if (is("spawnflags"))
                node.spawnflags = static_cast<uint16_t>(std::atol(value.c_str()));
        }

        if (node.fAngle == -1.0f)
            node.fAngle = 0.0f;
        else
            node.spawnflags |= PATH_NODE_ANGLE_VALID;

        const auto radians = static_cast<long double>(static_cast<float>(static_cast<double>(node.fAngle) * 0.01745329238474369));
        node.forward[0] = static_cast<float>(std::cos(radians));
        node.forward[1] = static_cast<float>(std::sin(radians));

        node.spawnflags &= static_cast<uint16_t>(~PATH_NODE_DISALLOWED_STANCES[type]);
        if ((node.spawnflags & PATH_NODE_STANCES) == PATH_NODE_STANCES)
            node.spawnflags &= static_cast<uint16_t>(~PATH_NODE_STANCES);

        if (type == NODE_NEGOTIATION_BEGIN || type == NODE_NEGOTIATION_END)
            node.spawnflags |= PATH_NODE_NOT_CHAIN;
        else if (type == NODE_TURRET)
            node.spawnflags |= PATH_NODE_TURRET;

        node.type = type;
    }

    void InitPathChain(PathData& path, pathnode_t& node, const int16_t chainId, const int16_t depth)
    {
        node.constant.wChainId = chainId;
        node.constant.wChainDepth = depth;
        if (node.constant.target == 0u)
            return;

        for (auto nodeIndex = 0u; nodeIndex < path.nodeCount; nodeIndex++)
        {
            auto& other = path.nodes[nodeIndex];
            if (other.constant.targetname != node.constant.target || (other.constant.spawnflags & PATH_NODE_NOT_CHAIN) != 0u || &other == &node)
                continue;

            InitPathChain(path, other, chainId, depth != 0 ? static_cast<int16_t>(depth + 1) : int16_t{0});
        }
    }

    void InitPathChains(PathData& path, MemoryManager& memory)
    {
        const auto nodeCount = path.nodeCount;
        for (auto nodeIndex = 0u; nodeIndex < nodeCount; nodeIndex++)
        {
            auto& node = path.nodes[nodeIndex].constant;
            node.wChainParent = -1;
            if (node.targetname == 0u || (node.spawnflags & PATH_NODE_NOT_CHAIN) != 0u)
                continue;

            for (auto parentIndex = 0u; parentIndex < nodeCount; parentIndex++)
            {
                auto& parent = path.nodes[parentIndex].constant;
                if (parent.target != node.targetname)
                    continue;

                node.wChainParent = static_cast<int16_t>(parentIndex);
                parent.wChainId = -1;
            }
        }

        std::vector<uint16_t> nodeForChainNode(nodeCount);
        int16_t nextChainId = 1;
        for (auto nodeIndex = 0u; nodeIndex < nodeCount; nodeIndex++)
        {
            auto& node = path.nodes[nodeIndex];
            if (node.constant.wChainId < 0 && node.constant.wChainParent < 0)
            {
                if ((node.constant.spawnflags & PATH_NODE_NOT_CHAIN) != 0u)
                    InitPathChain(path, node, 0, 0);
                else
                    InitPathChain(path, node, nextChainId++, 1);
            }

            nodeForChainNode[nodeIndex] = static_cast<uint16_t>(nodeIndex);
        }

        std::ranges::sort(nodeForChainNode,
                          [&path](const uint16_t lhsIndex, const uint16_t rhsIndex)
                          {
                              const auto& lhs = path.nodes[lhsIndex].constant;
                              const auto& rhs = path.nodes[rhsIndex].constant;
                              if (lhs.wChainId != rhs.wChainId)
                                  return lhs.wChainId > rhs.wChainId;
                              if (lhs.wChainDepth != rhs.wChainDepth)
                                  return lhs.wChainDepth < rhs.wChainDepth;
                              if (lhs.wChainParent != rhs.wChainParent)
                                  return lhs.wChainParent < rhs.wChainParent;
                              if (lhs.type != rhs.type)
                                  return lhs.type > rhs.type;
                              return lhsIndex < rhsIndex;
                          });

        path.nodeForChainNode = AllocZeroed<uint16_t>(memory, nodeCount);
        path.chainNodeForNode = AllocZeroed<uint16_t>(memory, nodeCount);
        path.chainNodeCount = nodeCount;
        for (auto chainIndex = 0u; chainIndex < nodeCount; chainIndex++)
        {
            path.nodeForChainNode[chainIndex] = nodeForChainNode[chainIndex];
            path.chainNodeForNode[nodeForChainNode[chainIndex]] = static_cast<uint16_t>(chainIndex);
            if (path.chainNodeCount == nodeCount && path.nodes[nodeForChainNode[chainIndex]].constant.wChainId == 0)
                path.chainNodeCount = chainIndex;
        }
    }

    void InitPathOverlaps(PathData& path)
    {
        for (auto nodeIndex = 0u; nodeIndex < path.nodeCount; nodeIndex++)
        {
            path.nodes[nodeIndex].constant.wOverlapNode[0] = -1;
            path.nodes[nodeIndex].constant.wOverlapNode[1] = -1;
        }

        const auto addOverlap = [](pathnode_constant_t& node, const unsigned other)
        {
            if (node.wOverlapNode[0] < 0)
                node.wOverlapNode[0] = static_cast<int16_t>(other);
            else if (node.wOverlapNode[1] < 0)
                node.wOverlapNode[1] = static_cast<int16_t>(other);
        };

        constexpr auto MAX_HEIGHT = 73.0f;
        for (auto nodeIndex = 0u; nodeIndex < path.nodeCount; nodeIndex++)
        {
            auto& node = path.nodes[nodeIndex].constant;
            for (auto otherIndex = 0u; otherIndex < nodeIndex; otherIndex++)
            {
                auto& other = path.nodes[otherIndex].constant;
                const auto dx = node.vOrigin[0] - other.vOrigin[0];
                const auto dy = node.vOrigin[1] - other.vOrigin[1];
                const auto dz = node.vOrigin[2] - other.vOrigin[2];
                const auto distanceSquared = static_cast<float>(static_cast<long double>(dx) * dx + static_cast<long double>(dy) * dy);
                if (distanceSquared > 961.0f || -MAX_HEIGHT > dz || dz > MAX_HEIGHT)
                    continue;

                addOverlap(node, otherIndex);
                addOverlap(other, nodeIndex);
            }
        }
    }

    class PathNodeTreeBuilder
    {
    public:
        PathNodeTreeBuilder(const PathData& path, uint16_t* nodes)
            : m_path(path),
              m_nodes(nodes)
        {
        }

        void Build(PathData& path, MemoryManager& memory)
        {
            const auto root = Build(m_nodes, static_cast<int>(m_path.nodeCount));
            (void)root;

            const auto count = m_tree.size();
            path.nodeTreeCount = static_cast<int>(count);
            path.nodeTree = AllocZeroed<pathnode_tree_t>(memory, count);
            const auto place = [count](const size_t allocation)
            {
                return count - 1uz - allocation;
            };

            for (auto allocation = 0uz; allocation < count; allocation++)
            {
                const auto& tree = m_tree[allocation];
                auto& out = path.nodeTree[place(allocation)];
                out.axis = tree.axis;
                out.dist = tree.dist;
                if (tree.axis < 0)
                {
                    out.u.s.nodeCount = tree.nodeCount;
                    out.u.s.nodes = tree.nodes;
                }
                else
                {
                    out.u.child[0] = &path.nodeTree[place(tree.children[0])];
                    out.u.child[1] = &path.nodeTree[place(tree.children[1])];
                }
            }
        }

    private:
        struct Tree
        {
            int axis;
            float dist;
            int nodeCount;
            uint16_t* nodes;
            size_t children[2];
        };

        [[nodiscard]] float Position(const uint16_t node, const int axis) const
        {
            return m_path.nodes[node].constant.vOrigin[axis];
        }

        size_t Leaf(uint16_t* nodes, const int count)
        {
            m_tree.emplace_back(Tree{.axis = -1, .dist = 0.0f, .nodeCount = count, .nodes = nodes, .children = {}});
            return m_tree.size() - 1uz;
        }

        size_t Build(uint16_t* nodes, const int count)
        {
            if (count < 4)
                return Leaf(nodes, count);

            float mins[2]{Position(nodes[0], 0), Position(nodes[0], 1)};
            float maxs[2]{mins[0], mins[1]};
            for (auto i = 1; i < count; i++)
            {
                for (auto axis = 0; axis < 2; axis++)
                {
                    const auto value = Position(nodes[i], axis);
                    if (value < mins[axis])
                        mins[axis] = value;
                    else if (value > maxs[axis])
                        maxs[axis] = value;
                }
            }

            const auto axis = static_cast<long double>(maxs[1]) - mins[1] > static_cast<long double>(maxs[0]) - mins[0] ? 1 : 0;
            if (!(static_cast<long double>(maxs[axis]) - mins[axis] > 192.0L))
                return Leaf(nodes, count);

            const auto dist = static_cast<float>((static_cast<long double>(maxs[axis]) + mins[axis]) * 0.5L);

            auto left = 0;
            auto right = count - 1;
            for (;;)
            {
                while (Position(nodes[left], axis) < dist)
                    left++;
                while (Position(nodes[right], axis) > dist)
                    right--;
                if (left >= right)
                    break;

                std::swap(nodes[left], nodes[right]);
                left++;
                right--;
            }

            while (2 * left < count && Position(nodes[left], axis) == dist)
                left++;
            while (2 * left > count && Position(nodes[left - 1], axis) == dist)
                left--;

            const auto child0 = Build(nodes, left);
            const auto child1 = Build(nodes + left, count - left);
            m_tree.emplace_back(Tree{
                .axis = axis, .dist = dist, .nodeCount = 0, .nodes = nullptr, .children = {child0, child1}
            });
            return m_tree.size() - 1uz;
        }

        const PathData& m_path;
        uint16_t* m_nodes;
        std::vector<Tree> m_tree;
    };

    class GameWorldSpLoader final : public AssetCreator<AssetGameWorldSp>
    {
    public:
        GameWorldSpLoader(MemoryManager& memory, ISearchPath& searchPath, Zone& zone)
            : m_memory(memory),
              m_search_path(searchPath),
              m_zone(zone)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return BspWasInvalid(assetName, m_search_path, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();

            auto* gameWorld = AllocZeroed<GameWorldSp>(m_memory);
            gameWorld->name = m_memory.Dup(assetName.c_str());
            AssetRegistration<AssetGameWorldSp> registration(assetName, gameWorld);
            auto& path = gameWorld->path;

            std::vector<pathnode_t> nodes;
            if (const auto* entityLump = bsp->GetLump(LUMP_ENTITIES))
            {
                const auto entities = SpawnVarEntities(entityLump->data);
                for (auto entityIndex = 1uz; entityIndex < entities.size(); entityIndex++)
                {
                    const auto& entity = entities[entityIndex];
                    const auto classname = std::ranges::find_if(entity,
                                                                [](const auto& field)
                                                                {
                                                                    return utils::StringEqualsIgnoreCase(field.first, "classname");
                                                                });
                    if (classname == entity.end() || !classname->second.starts_with("node_"))
                        continue;

                    const auto nodeClass = std::ranges::find_if(PATH_NODE_CLASSES,
                                                                [&classname](const auto& entry)
                                                                {
                                                                    return classname->second == entry.first;
                                                                });
                    if (nodeClass == std::end(PATH_NODE_CLASSES))
                    {
                        con::error("Could not create GameWorldSp \"{}\": {} doesn't have a spawn function", assetName, classname->second);
                        return AssetCreationResult::Failure();
                    }

                    SpawnPathNode(nodes.emplace_back().constant, nodeClass->second, entity, m_zone.m_script_strings, registration);
                }
            }

            path.nodeCount = static_cast<unsigned>(nodes.size());
            path.nodes = AllocZeroed<pathnode_t>(m_memory, path.nodeCount);
            std::ranges::copy(nodes, path.nodes);
            path.basenodes = AllocZeroed<pathbasenode_t>(m_memory, path.nodeCount);

            InitPathChains(path, m_memory);

            if (path.nodeCount > 0u)
            {
                const auto* pathConnections = bsp->GetLump(LUMP_PATHCONNECTIONS);
                if (!pathConnections)
                {
                    con::error("Could not create GameWorldSp \"{}\": map does not have paths generated", assetName);
                    return AssetCreationResult::Failure();
                }

                if (auto result = ReadPathConnections(path, pathConnections->data); !result)
                {
                    con::error("Could not create GameWorldSp \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                    return AssetCreationResult::Failure();
                }

                auto* treeNodes = AllocZeroed<uint16_t>(m_memory, path.nodeCount);
                for (auto nodeIndex = 0u; nodeIndex < path.nodeCount; nodeIndex++)
                    treeNodes[nodeIndex] = static_cast<uint16_t>(nodeIndex);
                PathNodeTreeBuilder(path, treeNodes).Build(path, m_memory);
            }

            InitPathOverlaps(path);

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        [[nodiscard]] BspLoadResult ReadPathConnections(PathData& path, const std::vector<std::byte>& data) const
        {
            if (data.size() < sizeof(uint32_t) + sizeof(uint16_t))
                return std::unexpected("pathconnections lump is truncated");

            auto offset = 0uz;
            const auto version = ReadU32(data.data() + offset);
            offset += sizeof(uint32_t);
            if (version != PATHCONNECTIONS_VERSION)
                return std::unexpected(std::format("unsupported pathconnections version {}", version));

            const auto nodeCount = ReadU16(data.data() + offset);
            offset += sizeof(uint16_t);
            if (nodeCount != path.nodeCount)
                return std::unexpected("path node count mismatch in bsp file");

            for (auto nodeIndex = 0uz; nodeIndex < nodeCount; nodeIndex++)
            {
                if (offset + sizeof(uint16_t) > data.size())
                    return std::unexpected("path link counts are truncated");

                auto& node = path.nodes[nodeIndex].constant;
                const auto linkCount = ReadU16(data.data() + offset);
                offset += sizeof(uint16_t);
                node.totalLinkCount = linkCount;
                node.Links = linkCount > 0u ? AllocZeroed<pathlink_s>(m_memory, linkCount) : nullptr;

                for (auto linkIndex = 0uz; linkIndex < linkCount; linkIndex++)
                {
                    if (offset + sizeof(uint16_t) + sizeof(float) > data.size())
                        return std::unexpected("path links are truncated");

                    auto& link = node.Links[linkIndex];
                    link.nodeNum = ReadU16(data.data() + offset);
                    offset += sizeof(uint16_t);
                    link.fDist = ReadFloat(data.data() + offset);
                    offset += sizeof(float);
                    if (link.nodeNum >= nodeCount)
                        return std::unexpected("path link to invalid node");

                    const auto& other = path.nodes[link.nodeNum].constant;
                    link.negotiationLink =
                        static_cast<char>(node.type == NODE_NEGOTIATION_BEGIN && other.type == NODE_NEGOTIATION_END && node.target == other.targetname);
                }
            }

            const auto visBytes = (static_cast<size_t>(nodeCount) * (static_cast<size_t>(nodeCount) - 1uz) + 7uz) >> 3uz;
            path.visBytes = static_cast<int>(visBytes);

            auto pathVisResult = DecodePathVisRle(data, offset, visBytes, m_memory);
            if (!pathVisResult)
                return std::unexpected(std::move(pathVisResult.error()));

            path.pathVis = *pathVisResult;
            return {};
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
        Zone& m_zone;
    };

    class GameWorldMpLoader final : public AssetCreator<AssetGameWorldMp>
    {
    public:
        GameWorldMpLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return BspWasInvalid(assetName, m_search_path, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();

            auto* gameWorld = AllocZeroed<GameWorldMp>(m_memory);
            gameWorld->name = m_memory.Dup(assetName.c_str());
            return AssetCreationResult::Success(context.AddAsset<AssetGameWorldMp>(assetName, gameWorld));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    [[nodiscard]] BspLoadResult
        PopulateWorldSkySurfaces(GfxWorld& world, AssetCreationContext& context, AssetRegistration<AssetGfxWorld>& registration, MemoryManager& memory)
    {
        if (!world.dpvs.surfaces || world.surfaceCount <= 0)
            return {};

        std::vector<int> skySurfaces;
        const Material* skyMaterial = nullptr;
        for (auto surfaceIndex = 0; surfaceIndex < world.surfaceCount; surfaceIndex++)
        {
            const auto& surface = world.dpvs.surfaces[surfaceIndex];
            if (!surface.material || (surface.material->info.gameFlags & 8u) == 0u)
                continue;

            // linker_pc identifies sky surfaces from the material game flag,
            // not from the raw sky lightmap index. It also supports exactly
            // one sky material and uses that material's colorMap cubemap as
            // GfxWorld::skyImage.
            if (skyMaterial && skyMaterial != surface.material)
                return std::unexpected(std::format("map has at least two different skies: {} and {}", surface.material->info.name, skyMaterial->info.name));

            skyMaterial = surface.material;
            skySurfaces.emplace_back(surfaceIndex);
        }

        if (skySurfaces.empty())
            return {};

        constexpr auto colorMapHash = Common::R_HashString("colorMap");
        for (auto textureIndex = 0uz; textureIndex < skyMaterial->textureCount; textureIndex++)
        {
            const auto& texture = skyMaterial->textureTable[textureIndex];
            if (texture.nameHash != colorMapHash)
                continue;

            const auto* image = texture.u.image;
            if (!image || texture.semantic == TS_WATER_MAP || image->mapType != MAPTYPE_CUBE)
                return std::unexpected(std::format("colorMap for sky material \"{}\" is not a cubemap", skyMaterial->info.name));

            auto* imageDependency = context.LoadDependency<AssetImage>(image->name);
            if (!imageDependency)
                return std::unexpected(std::format("missing sky image \"{}\"", image->name));

            registration.AddDependency(imageDependency);
            world.skyImage = imageDependency->Asset();
            world.skySamplerState = static_cast<char>(SamplerStateByte(texture.samplerState));
            break;
        }

        if (!world.skyImage)
            return std::unexpected(std::format("sky material \"{}\" has no colorMap", skyMaterial->info.name));

        if (world.sunPrimaryLightIndex == 1u)
        {
            for (const auto surfaceIndex : skySurfaces)
                world.dpvs.surfaces[surfaceIndex].primaryLightIndex = static_cast<char>(world.sunPrimaryLightIndex);
        }

        if (world.dpvs.sortedSurfIndex)
        {
            std::vector<int> diskSurfaces;
            for (auto diskIndex = 0; diskIndex < world.surfaceCount; diskIndex++)
            {
                const auto surfaceIndex =
                    static_cast<unsigned>(diskIndex) < world.dpvs.staticSurfaceCount ? static_cast<int>(world.dpvs.sortedSurfIndex[diskIndex]) : diskIndex;
                if (std::ranges::find(skySurfaces, surfaceIndex) != skySurfaces.end())
                    diskSurfaces.emplace_back(diskIndex);
            }

            skySurfaces = std::move(diskSurfaces);
        }

        world.skySurfCount = static_cast<int>(skySurfaces.size());
        world.skyStartSurfs = AllocZeroed<int>(memory, skySurfaces.size());
        std::memcpy(world.skyStartSurfs, skySurfaces.data(), skySurfaces.size() * sizeof(int));
        return {};
    }

    void SetOutdoorLookupIdentity(GfxWorld& world)
    {
        for (auto row = 0uz; row < 4uz; row++)
        {
            for (auto column = 0uz; column < 4uz; column++)
                world.outdoorLookupMatrix[row][column] = row == column ? 1.0f : 0.0f;
        }
    }

    class WorldPointTracer
    {
    public:
        explicit WorldPointTracer(const clipMap_t& clipMap)
            : m_clip_map(clipMap),
              m_tree_triangles(static_cast<size_t>(std::max(clipMap.aabbTreeCount, 0))),
              m_tree_collected(m_tree_triangles.size()),
              m_trace(nullptr),
              m_fraction(1.0f)
        {
        }

        [[nodiscard]] float Trace(const WorldTrace& trace)
        {
            m_trace = &trace;
            m_fraction = 1.0f;

            const TracePoint p1{
                .v{trace.start[0], trace.start[1], trace.start[2]},
                .frac = 0.0f
            };
            const TracePoint p2{
                .v{trace.end[0], trace.end[1], trace.end[2]},
                .frac = 1.0f
            };
            if (m_clip_map.numNodes > 0u)
                TraceNode(0, p1, p2);
            else if (m_clip_map.numLeafs > 0u)
                TraceLeaf(m_clip_map.leafs[0]);

            return m_fraction;
        }

    private:
        struct TracePoint
        {
            float v[3];
            float frac;
        };

        struct TraceSplit
        {
            size_t side;
            float frac;
            float frac2;
        };

        [[nodiscard]] static TraceSplit SplitTrace(const float t1, const float t2, const float offset)
        {
            const auto absDiff = std::fabs(static_cast<float>(static_cast<double>(t1) - t2));
            if (absDiff <= 4.76837158e-7f)
                return TraceSplit{.side = 0uz, .frac = 1.0f, .frac2 = 0.0f};

            const auto side = t1 < t2 ? 1uz : 0uz;
            const auto distance = side == 0uz ? t1 : -t1;
            const auto invDist = static_cast<float>(1.0 / absDiff);
            auto frac = static_cast<float>((static_cast<double>(distance) + offset) * invDist);
            auto frac2 = static_cast<float>((static_cast<double>(distance) - offset) * invDist);
            if (1.0f - frac < 0.0f)
                frac = 1.0f;
            if (frac2 < 0.0f)
                frac2 = 0.0f;

            return TraceSplit{.side = side, .frac = frac, .frac2 = frac2};
        }

        [[nodiscard]] static TracePoint Lerp(const TracePoint& p1, const TracePoint& p2, const float frac)
        {
            TracePoint r{};
            for (auto axis = 0uz; axis < 3uz; axis++)
                r.v[axis] = static_cast<float>((static_cast<double>(p2.v[axis]) - p1.v[axis]) * frac + p1.v[axis]);

            r.frac = static_cast<float>((static_cast<double>(p2.frac) - p1.frac) * frac + p1.frac);
            return r;
        }

        void TraceNode(int node, TracePoint p1, TracePoint p2)
        {
            constexpr auto offset = 0.125f;

            while (node >= 0)
            {
                const auto& treeNode = m_clip_map.nodes[static_cast<size_t>(node)];
                const auto& plane = *treeNode.plane;

                float t1;
                float t2;
                if (static_cast<unsigned char>(plane.type) < 3u)
                {
                    const auto axis = static_cast<size_t>(plane.type);
                    t1 = static_cast<float>(static_cast<double>(p1.v[axis]) - plane.dist);
                    t2 = static_cast<float>(static_cast<double>(p2.v[axis]) - plane.dist);
                }
                else
                {
                    const auto dot = [&plane](const TracePoint& p)
                    {
                        return static_cast<float>(static_cast<double>(p.v[1]) * plane.normal[1] + static_cast<double>(p.v[0]) * plane.normal[0]
                                                  + static_cast<double>(p.v[2]) * plane.normal[2]);
                    };

                    t1 = static_cast<float>(static_cast<double>(dot(p1)) - plane.dist);
                    t2 = static_cast<float>(static_cast<double>(dot(p2)) - plane.dist);
                }

                if (offset <= std::min(t1, t2))
                {
                    node = treeNode.children[0];
                    continue;
                }

                if (!(-offset < std::max(t1, t2)))
                {
                    node = treeNode.children[1];
                    continue;
                }

                if (p1.frac >= m_fraction)
                    return;

                const auto split = SplitTrace(t1, t2, offset);
                TraceNode(treeNode.children[split.side], p1, Lerp(p1, p2, split.frac));
                p1 = Lerp(p1, p2, split.frac2);
                node = treeNode.children[split.side ^ 1uz];
            }

            const auto leafIndex = static_cast<size_t>(-1 - node);
            if (leafIndex < m_clip_map.numLeafs)
                TraceLeaf(m_clip_map.leafs[leafIndex]);
        }

        void TraceLeaf(const cLeaf_t& leaf)
        {
            if (m_fraction == 0.0f)
                return;

            if ((leaf.brushContents & WORLD_TRACE_CONTENTS) != 0 && !LeafCulled(leaf))
            {
                const TracePoint p1{
                    .v{m_trace->start[0], m_trace->start[1], m_trace->start[2]},
                    .frac = 0.0f
                };
                const TracePoint p2{
                    .v{m_trace->end[0], m_trace->end[1], m_trace->end[2]},
                    .frac = m_fraction
                };
                TraceLeafBrushNode(static_cast<size_t>(leaf.leafBrushNode), p1, p2);
                if (m_fraction == 0.0f)
                    return;
            }

            if ((leaf.terrainContents & WORLD_TRACE_CONTENTS) == 0)
                return;

            for (auto i = 0u; i < leaf.collAabbCount && m_fraction != 0.0f; i++)
            {
                const auto treeIndex = static_cast<size_t>(leaf.firstCollAabbIndex) + i;
                if (treeIndex >= m_tree_triangles.size())
                    continue;

                const auto materialIndex = m_clip_map.aabbTrees[treeIndex].materialIndex;
                if (materialIndex >= m_clip_map.numMaterials || (m_clip_map.materials[materialIndex].contentFlags & WORLD_TRACE_CONTENTS) == 0)
                    continue;

                for (const auto triIndex : TreeTriangles(treeIndex))
                {
                    const auto* indices = &m_clip_map.triIndices[triIndex * 3uz];
                    const auto hit = TraceWorldTriangle(
                        *m_trace, m_clip_map.verts[indices[0]].v, m_clip_map.verts[indices[1]].v, m_clip_map.verts[indices[2]].v, m_fraction);
                    if (hit && *hit < m_fraction)
                        m_fraction = *hit;
                }
            }
        }

        [[nodiscard]] bool LeafCulled(const cLeaf_t& leaf) const
        {
            auto enterFrac = 0.0f;
            auto leaveFrac = m_fraction;

            const float* bounds[2]{leaf.mins, leaf.maxs};
            for (auto side = 0uz; side < 2uz; side++)
            {
                const auto sign = side == 0uz ? -1.0f : 1.0f;
                for (auto axis = 0uz; axis < 3uz; axis++)
                {
                    const auto d1 = static_cast<float>((static_cast<double>(m_trace->start[axis]) - bounds[side][axis]) * sign);
                    const auto d2 = static_cast<float>((static_cast<double>(m_trace->end[axis]) - bounds[side][axis]) * sign);
                    if (d1 > 0.0f)
                    {
                        if (d2 > 0.0f)
                            return true;

                        const auto f = static_cast<float>(static_cast<double>(d1) * m_trace->invDelta[axis] * sign);
                        if (f >= leaveFrac)
                            return true;

                        if (enterFrac - f < 0.0f)
                            enterFrac = f;
                    }
                    else if (d2 > 0.0f)
                    {
                        const auto f = static_cast<float>(static_cast<double>(d1) * m_trace->invDelta[axis] * sign);
                        if (f <= enterFrac)
                            return true;

                        if (f - leaveFrac < 0.0f)
                            leaveFrac = f;
                    }
                }
            }

            return false;
        }

        void TraceLeafBrushNode(size_t nodeIndex, TracePoint p1, TracePoint p2)
        {
            if (nodeIndex >= m_clip_map.leafbrushNodesCount)
                return;

            while ((m_clip_map.leafbrushNodes[nodeIndex].contents & WORLD_TRACE_CONTENTS) != 0)
            {
                const auto& node = m_clip_map.leafbrushNodes[nodeIndex];
                if (node.leafBrushCount > 0)
                {
                    for (auto i = 0; i < node.leafBrushCount; i++)
                    {
                        const auto& brush = m_clip_map.brushes[node.data.leaf.brushes[i]];
                        if ((brush.contents & WORLD_TRACE_CONTENTS) == 0)
                            continue;

                        if (const auto hit = TraceWorldBrush(*m_trace, brush, m_fraction); hit && *hit < m_fraction)
                            m_fraction = *hit;
                    }

                    return;
                }

                if (node.leafBrushCount < 0)
                    TraceLeafBrushNode(nodeIndex + 1uz, p1, p2);

                const auto axis = static_cast<size_t>(node.axis);
                const auto t1 = static_cast<float>(static_cast<double>(p1.v[axis]) - node.data.children.dist);
                const auto t2 = static_cast<float>(static_cast<double>(p2.v[axis]) - node.data.children.dist);
                const auto offset = static_cast<float>(0.125 - node.data.children.range);
                const auto lo = std::min(t1, t2);
                const auto hi = std::max(t1, t2);
                if (offset <= lo)
                {
                    if (-offset >= hi)
                        return;

                    nodeIndex += node.data.children.childOffset[0];
                }
                else if (!(-offset < hi))
                    nodeIndex += node.data.children.childOffset[1];
                else
                {
                    if (p1.frac >= m_fraction)
                        return;

                    const auto split = SplitTrace(t1, t2, offset);
                    TraceLeafBrushNode(nodeIndex + node.data.children.childOffset[split.side], p1, Lerp(p1, p2, split.frac));
                    p1 = Lerp(p1, p2, split.frac2);
                    nodeIndex += node.data.children.childOffset[split.side ^ 1uz];
                }

                if (nodeIndex >= m_clip_map.leafbrushNodesCount)
                    return;
            }
        }

        const std::vector<size_t>& TreeTriangles(const size_t treeIndex)
        {
            if (!m_tree_collected[treeIndex])
            {
                m_tree_collected[treeIndex] = 1u;

                std::vector<uint8_t> partitionUsed(static_cast<size_t>(std::max(m_clip_map.partitionCount, 0)));
                CollectTracePartitions(m_clip_map, treeIndex, partitionUsed);
                for (auto partitionIndex = 0uz; partitionIndex < partitionUsed.size(); partitionIndex++)
                {
                    if (!partitionUsed[partitionIndex])
                        continue;

                    const auto& partition = m_clip_map.partitions[partitionIndex];
                    for (auto tri = 0u; tri < partition.triCount; tri++)
                    {
                        const auto triIndex = static_cast<size_t>(partition.firstTri) + tri;
                        if (triIndex < static_cast<size_t>(m_clip_map.triCount))
                            m_tree_triangles[treeIndex].emplace_back(triIndex);
                    }
                }
            }

            return m_tree_triangles[treeIndex];
        }

        const clipMap_t& m_clip_map;
        std::vector<std::vector<size_t>> m_tree_triangles;
        std::vector<uint8_t> m_tree_collected;
        const WorldTrace* m_trace;
        float m_fraction;
    };

    void TraceOutdoorHeights(const clipMap_t& clipMap, const float (&mins)[3], const float (&maxs)[3], std::vector<std::byte>& pixels, const unsigned size)
    {
        constexpr unsigned dims[3]{512u, 512u, 256u};
        float scale[3];
        float invScale[3];
        float offset[3];
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            scale[axis] = static_cast<float>(static_cast<double>(dims[axis] - 1u) / (static_cast<double>(maxs[axis]) - mins[axis]));
            invScale[axis] = static_cast<float>(1.0 / scale[axis]);
            offset[axis] = static_cast<float>(-static_cast<double>(mins[axis]) * scale[axis]);
        }

        const auto startZ = static_cast<float>(static_cast<double>(maxs[2]) + 1.0);
        const auto endZ = static_cast<float>(static_cast<double>(mins[2]) - 1.0);

        WorldPointTracer tracer(clipMap);
        for (auto row = 0u; row < size; row++)
        {
            const auto y = static_cast<float>((static_cast<double>(row) + 0.5 - offset[1]) * invScale[1]);
            for (auto column = 0u; column < size; column++)
            {
                const auto x = static_cast<float>((static_cast<double>(column) + 0.5 - offset[0]) * invScale[0]);
                const auto fraction = tracer.Trace(MakeWorldTrace({x, y, startZ}, {x, y, endZ}));
                const auto height = static_cast<float>((static_cast<double>(endZ) - startZ) * fraction + startZ);
                const auto texel = static_cast<float>(static_cast<double>(scale[2]) * height + offset[2]);

                const auto value = std::clamp(static_cast<int>(std::nearbyint(static_cast<double>(texel) - 0.4999999990686774)), 0, 255);
                pixels[static_cast<size_t>(row) * size + column] = static_cast<std::byte>(value);
            }
        }
    }

    [[nodiscard]] BspLoadResult PopulateWorldOutdoorData(GfxWorld& world,
                                                         const clipMap_t* clipMap,
                                                         const IW3::d3dbsp::File& bsp,
                                                         AssetCreationContext& context,
                                                         AssetRegistration<AssetGfxWorld>& registration,
                                                         MemoryManager& memory)
    {
        const auto* materials = bsp.GetLump(LUMP_MATERIALS);
        const auto* surfaces = SelectWorldLumpForTrisType(bsp, LUMP_LAYERED_TRI_SOUPS, LUMP_SIMPLE_TRI_SOUPS);
        if (!materials || !surfaces || world.modelCount <= 0 || !world.models || !world.dpvs.surfaces)
            return {};

        if (materials->data.size() % RAW_MATERIAL_SIZE != 0uz || surfaces->data.size() % RAW_WORLD_SURFACE_SIZE != 0uz)
            return std::unexpected("could not calculate outdoor bounds from funny-sized material or surface lump");

        const auto rawMaterialCount = RecordCount(*materials, RAW_MATERIAL_SIZE);
        const auto rawSurfaceCount = RecordCount(*surfaces, RAW_WORLD_SURFACE_SIZE);
        const auto& rootModel = world.models[0];
        const auto rootStartSurface = static_cast<size_t>(rootModel.startSurfIndex);
        const auto rootSurfaceCount = static_cast<size_t>(rootModel.surfaceCount);
        if (rootStartSurface + rootSurfaceCount > rawSurfaceCount || rootStartSurface + rootSurfaceCount > static_cast<size_t>(world.surfaceCount))
            return std::unexpected("root model surface range is outside the world surface lump");

        float outdoorMins[3]{131072.0f, 131072.0f, 131072.0f};
        float outdoorMaxs[3]{-131072.0f, -131072.0f, -131072.0f};
        for (auto surfaceIndex = rootStartSurface; surfaceIndex < rootStartSurface + rootSurfaceCount; surfaceIndex++)
        {
            const auto* rawSurface = surfaces->data.data() + surfaceIndex * RAW_WORLD_SURFACE_SIZE;
            const auto rawMaterialIndex = static_cast<size_t>(ReadU16(rawSurface));
            if (rawMaterialIndex >= rawMaterialCount)
                return std::unexpected(std::format("world surface {} references invalid material index {}", surfaceIndex, rawMaterialIndex));

            const auto sortedIndex = world.dpvs.sortedSurfIndex ? static_cast<size_t>(world.dpvs.sortedSurfIndex[surfaceIndex]) : surfaceIndex;
            if (sortedIndex >= static_cast<size_t>(world.surfaceCount))
                return std::unexpected(std::format("world surface {} has no sorted surface", surfaceIndex));

            const auto& surface = world.dpvs.surfaces[sortedIndex];
            const auto rawContentFlags = ReadI32(materials->data.data() + rawMaterialIndex * RAW_MATERIAL_SIZE, 68uz);
            // R_CalculateOutdoorBounds includes only non-sky root-model
            // surfaces whose raw BSP material contents carry outdoor-relevant
            // solid/detail bits. The generated matrix is consumed by outdoor
            // shader code through TEXTURE_SRC_CODE_OUTDOOR.
            if (surface.material && (surface.material->info.gameFlags & 8u) == 0u && (rawContentFlags & 0x2001) != 0)
                ExpandBounds(surface.bounds[0], surface.bounds[1], outdoorMins, outdoorMaxs);
        }

        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            if (outdoorMins[axis] == 131072.0f)
            {
                outdoorMins[axis] = 0.0f;
                outdoorMaxs[axis] = 0.0f;
            }

            if (outdoorMaxs[axis] - outdoorMins[axis] < 1.0f)
            {
                outdoorMins[axis] -= 0.5f;
                outdoorMaxs[axis] += 0.5f;
            }
        }

        SetOutdoorLookupIdentity(world);
        for (auto axis = 0uz; axis < 3uz; axis++)
        {
            const auto scale = LinkerFloat(1.0 / (static_cast<double>(outdoorMaxs[axis]) - outdoorMins[axis]));
            world.outdoorLookupMatrix[axis][axis] = scale;
            world.outdoorLookupMatrix[3][axis] = LinkerFloat(-static_cast<double>(outdoorMins[axis]) * scale);
        }

        constexpr auto OUTDOOR_IMAGE_SIZE = 512u;
        constexpr auto OUTDOOR_IMAGE_DATA_SIZE = static_cast<size_t>(OUTDOOR_IMAGE_SIZE) * OUTDOOR_IMAGE_SIZE;
        std::vector<std::byte> pixels(OUTDOOR_IMAGE_DATA_SIZE);
        if (clipMap)
            TraceOutdoorHeights(*clipMap, outdoorMins, outdoorMaxs, pixels, OUTDOOR_IMAGE_SIZE);

        auto* image = CreateGeneratedImage(memory,
                                           OUTDOOR_IMAGE_NAME,
                                           MAPTYPE_2D,
                                           TS_FUNCTION,
                                           IMG_CATEGORY_AUTO_GENERATED,
                                           OUTDOOR_IMAGE_SIZE,
                                           OUTDOOR_IMAGE_SIZE,
                                           1u,
                                           oat::D3DFMT_L8,
                                           static_cast<char>(image::iwi6::IMG_FLAG_NOMIPMAPS),
                                           pixels.data(),
                                           pixels.size());
        auto* imageInfo = AddGeneratedImage(context, registration, OUTDOOR_IMAGE_NAME, image);
        if (!imageInfo)
            return std::unexpected("could not register generated outdoor image");

        world.outdoorImage = imageInfo->Asset();
        return {};
    }

    BspLoadValue<void> PopulateWorldSun(
        GfxWorld& world, const std::string& assetName, ISearchPath& searchPath, AssetCreationContext& context, AssetRegistration<AssetGfxWorld>& registration)
    {
        const auto file = searchPath.Open(sun::GetFileNameForWorld(assetName));
        if (!file.IsOpen())
            return {};

        std::unordered_map<std::string, std::string> dvars{
            {sun::DVAR_SPRITE_SHADER,     "sun"      },
            {sun::DVAR_SPRITE_SIZE,       "16"       },
            {sun::DVAR_FLARE_SHADER,      "sun_flare"},
            {sun::DVAR_FLARE_MIN_SIZE,    "0"        },
            {sun::DVAR_FLARE_MIN_ANGLE,   "45"       },
            {sun::DVAR_FLARE_MAX_SIZE,    "2500"     },
            {sun::DVAR_FLARE_MAX_ANGLE,   "2"        },
            {sun::DVAR_FLARE_MAX_ALPHA,   "1"        },
            {sun::DVAR_FLARE_FADE_IN,     "1"        },
            {sun::DVAR_FLARE_FADE_OUT,    "1"        },
            {sun::DVAR_BLIND_MIN_ANGLE,   "30"       },
            {sun::DVAR_BLIND_MAX_ANGLE,   "5"        },
            {sun::DVAR_BLIND_MAX_DARKEN,  "0.75"     },
            {sun::DVAR_BLIND_FADE_IN,     "0.5"      },
            {sun::DVAR_BLIND_FADE_OUT,    "3"        },
            {sun::DVAR_GLARE_MIN_ANGLE,   "30"       },
            {sun::DVAR_GLARE_MAX_ANGLE,   "5"        },
            {sun::DVAR_GLARE_MAX_LIGHTEN, "0.75"     },
            {sun::DVAR_GLARE_FADE_IN,     "0.5"      },
            {sun::DVAR_GLARE_FADE_OUT,    "3"        },
            {sun::DVAR_FX_POSITION,       "0 0 0"    },
        };

        std::string line;
        while (std::getline(*file.m_stream, line))
        {
            const auto nameEnd = line.find_first_of(" \t");
            if (nameEnd == std::string::npos)
                continue;

            auto name = line.substr(0, nameEnd);
            const auto valueStart = line.find('"', nameEnd);
            const auto valueEnd = valueStart == std::string::npos ? std::string::npos : line.find('"', valueStart + 1);
            if (valueEnd == std::string::npos)
                continue;

            std::ranges::transform(name,
                                   name.begin(),
                                   [](const unsigned char c)
                                   {
                                       return static_cast<char>(std::tolower(c));
                                   });
            if (const auto dvar = dvars.find(name); dvar != dvars.end())
                dvar->second = line.substr(valueStart + 1, valueEnd - valueStart - 1);
        }

        const auto loadMaterial = [&context, &registration](const std::string& name) -> BspLoadValue<Material*>
        {
            if (name.empty())
                return static_cast<Material*>(nullptr);

            auto* material = context.LoadDependency<AssetMaterial>(name);
            if (!material)
                return std::unexpected(std::format("could not load sun material \"{}\"", name));

            registration.AddDependency(material);
            return material->Asset();
        };
        const auto value = [&dvars](const char* name)
        {
            return sun::ParseFloat(dvars[name]);
        };

        auto& flare = world.sun;
        auto spriteMaterial = loadMaterial(dvars[sun::DVAR_SPRITE_SHADER]);
        if (!spriteMaterial)
            return std::unexpected(spriteMaterial.error());
        auto flareMaterial = loadMaterial(dvars[sun::DVAR_FLARE_SHADER]);
        if (!flareMaterial)
            return std::unexpected(flareMaterial.error());

        flare.spriteMaterial = *spriteMaterial;
        flare.spriteSize = value(sun::DVAR_SPRITE_SIZE);
        flare.flareMaterial = *flareMaterial;
        flare.flareMinSize = sun::HalfSize(value(sun::DVAR_FLARE_MIN_SIZE));
        flare.flareMinDot = sun::AngleToDot(value(sun::DVAR_FLARE_MIN_ANGLE));
        flare.flareMaxSize = sun::HalfSize(value(sun::DVAR_FLARE_MAX_SIZE));
        flare.flareMaxDot = sun::AngleToDot(value(sun::DVAR_FLARE_MAX_ANGLE));
        flare.flareMaxAlpha = value(sun::DVAR_FLARE_MAX_ALPHA);
        flare.flareFadeInTime = sun::SecondsToMilliseconds(value(sun::DVAR_FLARE_FADE_IN));
        flare.flareFadeOutTime = sun::SecondsToMilliseconds(value(sun::DVAR_FLARE_FADE_OUT));
        flare.blindMinDot = sun::AngleToDot(value(sun::DVAR_BLIND_MIN_ANGLE));
        flare.blindMaxDot = sun::AngleToDot(value(sun::DVAR_BLIND_MAX_ANGLE));
        flare.blindMaxDarken = value(sun::DVAR_BLIND_MAX_DARKEN);
        flare.blindFadeInTime = sun::SecondsToMilliseconds(value(sun::DVAR_BLIND_FADE_IN));
        flare.blindFadeOutTime = sun::SecondsToMilliseconds(value(sun::DVAR_BLIND_FADE_OUT));
        flare.glareMinDot = sun::AngleToDot(value(sun::DVAR_GLARE_MIN_ANGLE));
        flare.glareMaxDot = sun::AngleToDot(value(sun::DVAR_GLARE_MAX_ANGLE));
        flare.glareMaxLighten = value(sun::DVAR_GLARE_MAX_LIGHTEN);
        flare.glareFadeInTime = sun::SecondsToMilliseconds(value(sun::DVAR_GLARE_FADE_IN));
        flare.glareFadeOutTime = sun::SecondsToMilliseconds(value(sun::DVAR_GLARE_FADE_OUT));

        std::istringstream position(dvars[sun::DVAR_FX_POSITION]);
        std::string pitchText;
        std::string yawText;
        position >> pitchText >> yawText;
        const auto forward = sun::AnglesToForward(sun::ParseFloat(pitchText), sun::ParseFloat(yawText));
        std::ranges::copy(forward, flare.sunFxPosition);

        flare.hasValidData = true;
        return {};
    }

    class GfxWorldLoader final : public AssetCreator<AssetGfxWorld>
    {
    public:
        GfxWorldLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return BspWasInvalid(assetName, m_search_path, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();

            auto* comWorldDependency = context.LoadDependency<AssetComWorld>(assetName);
            if (!comWorldDependency)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: required sibling map asset is missing", assetName, bsp->m_file_name);
                return AssetCreationResult::Failure();
            }

            std::vector<EntityBlock> entityBlocks;
            const auto* entityLump = bsp->GetLump(LUMP_ENTITIES);
            if (entityLump)
            {
                auto parsedEntityBlocks = ParseEntityBlocks(entityLump->data);
                if (!parsedEntityBlocks)
                {
                    con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, parsedEntityBlocks.error());
                    return AssetCreationResult::Failure();
                }
                entityBlocks = std::move(*parsedEntityBlocks);
            }

            auto materialDependenciesResult = LoadWorldMaterials(*bsp, context, m_memory);
            if (!materialDependenciesResult)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, materialDependenciesResult.error());
                return AssetCreationResult::Failure();
            }
            auto materialDependencies = std::move(*materialDependenciesResult);
            AssignWorldMaterialDrawSurfSortKeys(materialDependencies);

            const auto staticModelBlocks = StaticModelEntityBlocks(entityBlocks);
            const auto staticModelDependencies = LoadStaticModelDependencies(staticModelBlocks, context);

            auto lightmapLayoutResult = BuildLightmapAtlasLayout(*bsp);
            if (!lightmapLayoutResult)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, lightmapLayoutResult.error());
                return AssetCreationResult::Failure();
            }
            auto lightmapLayout = std::move(*lightmapLayoutResult);

            auto* world = AllocZeroed<GfxWorld>(m_memory);
            world->name = m_memory.Dup(assetName.c_str());
            const auto baseName = BspBaseName(assetName);
            world->baseName = m_memory.Dup(baseName.c_str());
            SetOutdoorLookupIdentity(*world);

            AssetRegistration<AssetGfxWorld> registration(assetName, world);
            registration.AddDependency(comWorldDependency);
            for (auto* dependency : materialDependencies)
            {
                if (dependency)
                    registration.AddDependency(dependency);
            }
            for (auto* dependency : staticModelDependencies)
            {
                if (dependency)
                    registration.AddDependency(dependency);
            }

            auto lightDefDependenciesResult = LoadPrimaryLightDefDependencies(*bsp, context, registration);
            if (!lightDefDependenciesResult)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, lightDefDependenciesResult.error());
                return AssetCreationResult::Failure();
            }
            auto lightDefDependencies = std::move(*lightDefDependenciesResult);

            const auto builtClipMap = BuildClipMap(assetName, *bsp, context, m_memory);
            if (!builtClipMap)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, builtClipMap.error());
                return AssetCreationResult::Failure();
            }
            const auto* clipMap = builtClipMap->clipMap;
            if (auto result = PopulateWorldIndices(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldVertices(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldSurfaces(*world, *bsp, lightmapLayout, materialDependencies, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }

            PopulateWorldMaterialMemory(*world, m_memory);

            if (auto result = PopulateWorldVertexLayerData(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldModels(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldCells(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldSurfaceOrganization(*world, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldDpvsPlanes(*world, clipMap, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldPortals(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            PopulateWorldSunParse(*world, *bsp, m_memory);
            if (auto result = PopulateWorldPrimaryLights(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (!PopulateWorldShadowGeometry(*world, m_memory))
            {
                con::error("Could not create GfxWorld \"{}\" from {}: could not populate shadow geometry", assetName, bsp->m_file_name);
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldLightGrid(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldLightRegions(*world, *bsp, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldStaticModels(*world, *comWorldDependency->Asset(), clipMap, staticModelBlocks, staticModelDependencies, m_memory);
                !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldReflectionProbes(*world, *bsp, m_search_path, context, registration, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }

            PopulateWorldStaticModelReflectionProbes(*world);

            const auto staticModelOrder = BuildStaticModelSortOrder(*world);
            if (auto result = PopulateWorldStaticModelAabbTrees(*world, *comWorldDependency->Asset(), staticModelOrder, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            PopulateWorldShadowGeometryLists(*world, *comWorldDependency->Asset(), m_memory);
            AssignStaticModelCacheSlots(*world, staticModelOrder, context.GetZoneAssetCreationState<LinkerRandomState>());
            if (auto result = PopulateWorldDynamicEntities(*world, clipMap, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            auto lightmapsResult = PopulateWorldLightmaps(*world, *bsp, lightmapLayout, lightDefDependencies, m_search_path, context, registration, m_memory);
            if (!lightmapsResult)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, lightmapsResult.error());
                return AssetCreationResult::Failure();
            }

            PopulateWorldRuntimeData(*world, m_memory);
            if (auto result = PopulateWorldSkySurfaces(*world, context, registration, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldOutdoorData(*world, clipMap, *bsp, context, registration, m_memory); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }
            if (auto result = PopulateWorldSun(*world, assetName, m_search_path, context, registration); !result)
            {
                con::error("Could not create GfxWorld \"{}\" from {}: {}", assetName, bsp->m_file_name, result.error());
                return AssetCreationResult::Failure();
            }

            ConvertAabbTreeOffsetsForGame(*world);
            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class ComWorldLoader final : public AssetCreator<AssetComWorld>
    {
    public:
        ComWorldLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto* bsp = GetBspForAsset(assetName, m_search_path, context);
            if (!bsp)
                return BspWasInvalid(assetName, m_search_path, context) ? AssetCreationResult::Failure() : AssetCreationResult::NoAction();

            LoadScriptModels(*bsp, context);

            const auto* primaryLightsLump = bsp->GetLump(LUMP_PRIMARY_LIGHTS);
            const auto primaryLightsSize = primaryLightsLump ? primaryLightsLump->data.size() : 0uz;
            if (primaryLightsSize % IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE != 0uz)
            {
                con::error("Could not create ComWorld \"{}\" from {}: primary-light lump has invalid size {}", assetName, bsp->m_file_name, primaryLightsSize);
                return AssetCreationResult::Failure();
            }

            const auto primaryLightCount = primaryLightsSize / IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE;
            if (primaryLightCount > static_cast<size_t>(std::numeric_limits<unsigned int>::max()))
            {
                con::error("Could not create ComWorld \"{}\" from {}: too many primary lights", assetName, bsp->m_file_name);
                return AssetCreationResult::Failure();
            }

            auto* comWorld = m_memory.Alloc<ComWorld>();
            comWorld->name = m_memory.Dup(assetName.c_str());
            comWorld->isInUse = 1;
            comWorld->primaryLightCount = static_cast<unsigned int>(primaryLightCount);
            comWorld->primaryLights = nullptr;

            if (primaryLightCount > 0uz)
            {
                comWorld->primaryLights = m_memory.Alloc<ComPrimaryLight>(primaryLightCount);
                for (auto lightIndex = 0uz; lightIndex < primaryLightCount; lightIndex++)
                {
                    const auto* record = primaryLightsLump->data.data() + lightIndex * IW3::d3dbsp::RAW_PRIMARY_LIGHT_SIZE;
                    ParsePrimaryLightRecord(record, comWorld->primaryLights[lightIndex], m_memory);
                }
            }

            return AssetCreationResult::Success(context.AddAsset<AssetComWorld>(assetName, comWorld));
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace map_d3dbsp
{
    std::unique_ptr<AssetCreator<AssetClipMapPvs>> CreateClipMapPvsLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<ClipMapPvsLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetMapEnts>> CreateMapEntsLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<MapEntsLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetComWorld>> CreateComWorldLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<ComWorldLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetGameWorldSp>> CreateGameWorldSpLoaderIW3(MemoryManager& memory, ISearchPath& searchPath, Zone& zone)
    {
        return std::make_unique<GameWorldSpLoader>(memory, searchPath, zone);
    }

    std::unique_ptr<AssetCreator<AssetGameWorldMp>> CreateGameWorldMpLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<GameWorldMpLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetGfxWorld>> CreateGfxWorldLoaderIW3(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<GfxWorldLoader>(memory, searchPath);
    }
} // namespace map_d3dbsp
