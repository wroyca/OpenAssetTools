#ifdef ARCH_x64

#include "ContentWriterIW4.h"

#include "Game/IW4/AssetMarkerIW4.h"
#include "Game/IW4/AssetWriterIW4.h"
#include "Writing/WritingException.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <unordered_set>
#include <vector>

using namespace IW4;

static_assert(sizeof(void*) == 8u, "IW4 zones can only be written by a 64 bit build");

ContentWriter::ContentWriter(const Zone& zone)
    : ContentWriterBase(zone),
      varXAssetList(nullptr),
      varXAsset(nullptr),
      varScriptStringList(nullptr)
{
}

namespace
{
    class ReachedAssetCollector final : public AssetVisitor
    {
    public:
        explicit ReachedAssetCollector(const Zone& zone)
            : m_zone(zone)
        {
        }

        std::optional<XAssetInfoGeneric*> Visit_Dependency(const asset_type_t assetType, const char* assetName) override
        {
            if (const auto* assetInfo = m_zone.m_pools.GetAsset(assetType, assetName))
                m_reached.emplace(assetInfo);
            else if (assetName && assetName[0] != ',')
            {
                if (const auto* referenceInfo = m_zone.m_pools.GetAsset(assetType, std::format(",{}", assetName)))
                    m_reached.emplace(referenceInfo);
            }

            return std::nullopt;
        }

        const Zone& m_zone;
        std::unordered_set<const XAssetInfoGeneric*> m_reached;
    };

    void MarkAsset(AssetVisitor& visitor, const XAssetInfoGeneric& assetInfo)
    {
#define MARK_ASSET(assetType)                                                                                                                                  \
    case assetType::EnumEntry:                                                                                                                                 \
    {                                                                                                                                                          \
        AssetMarker<assetType> marker(visitor);                                                                                                                \
        marker.Mark(static_cast<assetType::Type*>(assetInfo.m_ptr));                                                                                           \
        break;                                                                                                                                                 \
    }

        if (assetInfo.IsReference())
            return;

        switch (assetInfo.m_type)
        {
            MARK_ASSET(AssetPhysPreset)
            MARK_ASSET(AssetPhysCollMap)
            MARK_ASSET(AssetXAnim)
            MARK_ASSET(AssetXModel)
            MARK_ASSET(AssetMaterial)
            MARK_ASSET(AssetPixelShader)
            MARK_ASSET(AssetVertexShader)
            MARK_ASSET(AssetVertexDecl)
            MARK_ASSET(AssetTechniqueSet)
            MARK_ASSET(AssetImage)
            MARK_ASSET(AssetSound)
            MARK_ASSET(AssetSoundCurve)
            MARK_ASSET(AssetLoadedSound)
            MARK_ASSET(AssetClipMapMp)

        case AssetClipMapSp::EnumEntry:
        {
            AssetMarker<AssetClipMapMp> marker(visitor);
            marker.Mark(static_cast<AssetClipMapMp::Type*>(assetInfo.m_ptr));
            break;
        }

            MARK_ASSET(AssetComWorld)
            MARK_ASSET(AssetGameWorldSp)
            MARK_ASSET(AssetGameWorldMp)
            MARK_ASSET(AssetMapEnts)
            MARK_ASSET(AssetFxWorld)
            MARK_ASSET(AssetGfxWorld)
            MARK_ASSET(AssetLightDef)
            MARK_ASSET(AssetFont)
            MARK_ASSET(AssetMenuList)
            MARK_ASSET(AssetMenu)
            MARK_ASSET(AssetLocalize)
            MARK_ASSET(AssetWeapon)
            MARK_ASSET(AssetFx)
            MARK_ASSET(AssetImpactFx)
            MARK_ASSET(AssetRawFile)
            MARK_ASSET(AssetStringTable)
            MARK_ASSET(AssetLeaderboard)
            MARK_ASSET(AssetStructuredDataDef)
            MARK_ASSET(AssetTracer)
            MARK_ASSET(AssetVehicle)
            MARK_ASSET(AssetAddonMapEnts)

        default:
            break;
        }

#undef MARK_ASSET
    }
} // namespace

std::vector<const XAssetInfoGeneric*> ContentWriter::GetListedAssets() const
{
    std::vector<const XAssetInfoGeneric*> assets;
    if (m_zone.m_asset_list.empty())
    {
        for (const auto* assetInfo : m_zone.m_pools)
        {
            if (assetInfo->m_type != ASSET_TYPE_XMODEL_SURFS)
                assets.emplace_back(assetInfo);
        }

        return assets;
    }

    assets.assign(m_zone.m_asset_list.begin(), m_zone.m_asset_list.end());

    ReachedAssetCollector collector(m_zone);
    for (auto* assetInfo : m_zone.m_pools)
        MarkAsset(collector, *assetInfo);

    auto& reached = collector.m_reached;
    reached.insert(assets.begin(), assets.end());

    for (const auto* assetInfo : m_zone.m_pools)
    {
        if (assetInfo->m_type != ASSET_TYPE_XMODEL_SURFS && !reached.contains(assetInfo)
            && !reached.contains(m_zone.m_pools.GetAsset(assetInfo->m_type, assetInfo->m_name)))
            assets.emplace_back(assetInfo);
    }

    return assets;
}

void ContentWriter::CreateXAssetList(XAssetList& xAssetList, MemoryManager& memory) const
{
    if (const auto count = m_zone.m_script_strings.WrittenCount(); count > 0)
    {
        assert(count <= SCR_STRING_MAX + 1);
        xAssetList.stringList.count = static_cast<int>(count);
        xAssetList.stringList.strings = memory.Alloc<const char*>(count);

        for (auto i = 0u; i < count; i++)
            xAssetList.stringList.strings[i] = m_zone.m_script_strings.WrittenCValue(i);
    }
    else
    {
        xAssetList.stringList.count = 0;
        xAssetList.stringList.strings = nullptr;
    }

    const auto assets = GetListedAssets();
    if (!assets.empty())
    {
        xAssetList.assetCount = static_cast<int>(assets.size());
        xAssetList.assets = memory.Alloc<XAsset>(assets.size());

        auto gameWorldSp = m_zone.m_pools.PoolAssets<AssetGameWorldSp>();
        const auto singlePlayer = gameWorldSp.begin() != gameWorldSp.end();

        auto index = 0u;
        for (const auto* assetInfo : assets)
        {
            auto& asset = xAssetList.assets[index++];
            asset.type = static_cast<XAssetType>(assetInfo->m_type);
            if (asset.type == ASSET_TYPE_CLIPMAP_MP && singlePlayer)
                asset.type = ASSET_TYPE_CLIPMAP_SP;
            asset.header.data = assetInfo->m_ptr;
        }
    }
    else
    {
        xAssetList.assetCount = 0;
        xAssetList.assets = nullptr;
    }
}

void ContentWriter::WriteScriptStringList(const bool atStreamStart)
{
    assert(!atStreamStart);

    if (varScriptStringList->strings != nullptr)
    {
        m_stream->Align(4);
        varXString = varScriptStringList->strings;
        WriteXStringArray(true, varScriptStringList->count);

        static_assert(offsetof(ScriptStringList, strings) == 8u);
        m_stream->MarkFollowing(varScriptStringListWritten.AtOffset(8));
    }
}

void ContentWriter::WriteXAsset(const bool atStreamStart)
{
    static_assert(offsetof(XAsset, header.data) == 8u);

#define WRITE_ASSET(type_index, typeName, headerEntry)                                                                                                         \
    case type_index:                                                                                                                                           \
    {                                                                                                                                                          \
        Writer_##typeName writer(varXAsset->header.headerEntry, m_zone, *m_stream);                                                                            \
        writer.Write(varXAsset->header.headerEntry, varXAssetWritten.AtOffset(8));                                                                             \
        break;                                                                                                                                                 \
    }

    assert(varXAsset != nullptr);

    if (atStreamStart)
        varXAssetWritten = m_stream->Write(varXAsset);

    switch (varXAsset->type)
    {
        WRITE_ASSET(ASSET_TYPE_PHYSPRESET, PhysPreset, physPreset)
        WRITE_ASSET(ASSET_TYPE_PHYSCOLLMAP, PhysCollmap, physCollmap)
        WRITE_ASSET(ASSET_TYPE_XANIMPARTS, XAnimParts, parts)
        WRITE_ASSET(ASSET_TYPE_XMODEL, XModel, model)
        WRITE_ASSET(ASSET_TYPE_MATERIAL, Material, material)
        WRITE_ASSET(ASSET_TYPE_PIXELSHADER, MaterialPixelShader, pixelShader)
        WRITE_ASSET(ASSET_TYPE_VERTEXSHADER, MaterialVertexShader, vertexShader)
        WRITE_ASSET(ASSET_TYPE_VERTEXDECL, MaterialVertexDeclaration, vertexDecl)
        WRITE_ASSET(ASSET_TYPE_TECHNIQUE_SET, MaterialTechniqueSet, techniqueSet)
        WRITE_ASSET(ASSET_TYPE_IMAGE, GfxImage, image)
        WRITE_ASSET(ASSET_TYPE_SOUND, snd_alias_list_t, sound)
        WRITE_ASSET(ASSET_TYPE_SOUND_CURVE, SndCurve, sndCurve)
        WRITE_ASSET(ASSET_TYPE_LOADED_SOUND, LoadedSound, loadSnd)
        WRITE_ASSET(ASSET_TYPE_CLIPMAP_SP, clipMap_t, clipMap)
        WRITE_ASSET(ASSET_TYPE_CLIPMAP_MP, clipMap_t, clipMap)
        WRITE_ASSET(ASSET_TYPE_COMWORLD, ComWorld, comWorld)
        WRITE_ASSET(ASSET_TYPE_GAMEWORLD_SP, GameWorldSp, gameWorldSp)
        WRITE_ASSET(ASSET_TYPE_GAMEWORLD_MP, GameWorldMp, gameWorldMp)
        WRITE_ASSET(ASSET_TYPE_MAP_ENTS, MapEnts, mapEnts)
        WRITE_ASSET(ASSET_TYPE_FXWORLD, FxWorld, fxWorld)
        WRITE_ASSET(ASSET_TYPE_GFXWORLD, GfxWorld, gfxWorld)
        WRITE_ASSET(ASSET_TYPE_LIGHT_DEF, GfxLightDef, lightDef)
        WRITE_ASSET(ASSET_TYPE_FONT, Font_s, font)
        WRITE_ASSET(ASSET_TYPE_MENULIST, MenuList, menuList)
        WRITE_ASSET(ASSET_TYPE_MENU, menuDef_t, menu)
        WRITE_ASSET(ASSET_TYPE_LOCALIZE_ENTRY, LocalizeEntry, localize)
        WRITE_ASSET(ASSET_TYPE_WEAPON, WeaponCompleteDef, weapon)
    case ASSET_TYPE_SNDDRIVER_GLOBALS:
    {
        constexpr uint64_t LINKER_SOUND_DRIVER_GLOBALS = 0x7FF66F1A3110u;
        std::memcpy(varXAssetWritten.AtOffset(8).Offset(), &LINKER_SOUND_DRIVER_GLOBALS, sizeof(LINKER_SOUND_DRIVER_GLOBALS));
        break;
    }
        WRITE_ASSET(ASSET_TYPE_FX, FxEffectDef, fx)
        WRITE_ASSET(ASSET_TYPE_IMPACT_FX, FxImpactTable, impactFx)
        WRITE_ASSET(ASSET_TYPE_RAWFILE, RawFile, rawfile)
        WRITE_ASSET(ASSET_TYPE_STRINGTABLE, StringTable, stringTable)
        WRITE_ASSET(ASSET_TYPE_LEADERBOARD, LeaderboardDef, leaderboardDef)
        WRITE_ASSET(ASSET_TYPE_STRUCTURED_DATA_DEF, StructuredDataDefSet, structuredDataDefSet)
        WRITE_ASSET(ASSET_TYPE_TRACER, TracerDef, tracerDef)
        WRITE_ASSET(ASSET_TYPE_VEHICLE, VehicleDef, vehDef)
        WRITE_ASSET(ASSET_TYPE_ADDON_MAP_ENTS, AddonMapEnts, addonMapEnts)

    default:
    {
        throw WritingException(std::format("Unsupported asset type: {}.", static_cast<unsigned>(varXAsset->type)));
    }
    }

#undef WRITE_ASSET
}

void ContentWriter::WriteXAssetArray(const bool atStreamStart, const size_t count)
{
    assert(varXAsset != nullptr);

    static_assert(sizeof(XAsset) == 16u);

    if (atStreamStart)
        varXAssetWritten = m_stream->Write(varXAsset, count);

    for (size_t index = 0; index < count; index++)
    {
        WriteXAsset(false);
        varXAsset++;
        varXAssetWritten.Inc(16u);
    }
}

void ContentWriter::WriteContent(ZoneOutputStream& stream)
{
    m_stream = &stream;

    MemoryManager memory;
    XAssetList assetList{};

    CreateXAssetList(assetList, memory);

    varXAssetList = &assetList;

    static_assert(sizeof(XAssetList) == 32u);
    static_assert(offsetof(XAssetList, stringList) == 0u);
    static_assert(offsetof(XAssetList, assetCount) == 16u);
    static_assert(offsetof(XAssetList, assets) == 24u);
    m_stream->PushBlock(XFILE_BLOCK_TEMP);
    varXAssetListWritten = m_stream->WriteDataInBlock(&assetList, sizeof(assetList));

    m_stream->PushBlock(XFILE_BLOCK_VIRTUAL);

    varScriptStringList = &varXAssetList->stringList;
    varScriptStringListWritten = varXAssetListWritten.AtOffset(0);
    WriteScriptStringList(false);

    m_stream->ShareStringsByValue();

    const auto allowPointersPastEnd = [this](const clipMap_t& clipMap)
    {
        if (clipMap.borders)
            m_stream->AllowPointerPastEnd(clipMap.borders);
        if (clipMap.brushEdges)
            m_stream->AllowPointerPastEnd(clipMap.brushEdges, clipMap.numNodes > 0u ? static_cast<const void*>(clipMap.nodes) : nullptr);
    };

    for (const auto* clipMap : m_zone.m_pools.PoolAssets<AssetClipMapMp>())
        allowPointersPastEnd(*clipMap->Asset());
    for (const auto* clipMap : m_zone.m_pools.PoolAssets<AssetClipMapSp>())
        allowPointersPastEnd(*clipMap->Asset());

    if (varXAssetList->assets != nullptr)
    {
        m_stream->Align(4);
        varXAsset = varXAssetList->assets;
        WriteXAssetArray(true, varXAssetList->assetCount);

        m_stream->MarkFollowing(varXAssetListWritten.AtOffset(24));
    }

    m_stream->PopBlock();
    m_stream->PopBlock();
}

#endif
