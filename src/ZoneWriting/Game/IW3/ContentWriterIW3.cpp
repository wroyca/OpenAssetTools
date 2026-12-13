#include "ContentWriterIW3.h"

#include "Game/IW3/AssetMarkerIW3.h"
#include "Game/IW3/AssetWriterIW3.h"
#include "Writing/WritingException.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <unordered_set>
#include <vector>

using namespace IW3;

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
            MARK_ASSET(AssetXAnim)
            MARK_ASSET(AssetXModel)
            MARK_ASSET(AssetMaterial)
            MARK_ASSET(AssetTechniqueSet)
            MARK_ASSET(AssetImage)
            MARK_ASSET(AssetSound)
            MARK_ASSET(AssetSoundCurve)
            MARK_ASSET(AssetLoadedSound)
            MARK_ASSET(AssetClipMapPvs)

        case AssetClipMap::EnumEntry:
        {
            AssetMarker<AssetClipMapPvs> marker(visitor);
            marker.Mark(static_cast<AssetClipMapPvs::Type*>(assetInfo.m_ptr));
            break;
        }

            MARK_ASSET(AssetComWorld)
            MARK_ASSET(AssetGameWorldSp)
            MARK_ASSET(AssetGameWorldMp)
            MARK_ASSET(AssetMapEnts)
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
        assets.assign(m_zone.m_pools.begin(), m_zone.m_pools.end());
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
        if (!reached.contains(assetInfo) && !reached.contains(m_zone.m_pools.GetAsset(assetInfo->m_type, assetInfo->m_name)))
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
            if (asset.type == ASSET_TYPE_CLIPMAP_PVS && singlePlayer)
                asset.type = ASSET_TYPE_CLIPMAP;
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

#ifdef ARCH_x86
        static_assert(offsetof(ScriptStringList, strings) == 4u);
#endif
        m_stream->MarkFollowing(varScriptStringListWritten.AtOffset(4));
    }
}

void ContentWriter::WriteXAsset(const bool atStreamStart)
{
#ifdef ARCH_x86
    static_assert(offsetof(XAsset, header.data) == 4u);
#endif
#define WRITE_ASSET(type_index, typeName, headerEntry)                                                                                                         \
    case type_index:                                                                                                                                           \
    {                                                                                                                                                          \
        Writer_##typeName writer(varXAsset->header.headerEntry, m_zone, *m_stream);                                                                            \
        writer.Write(varXAsset->header.headerEntry, varXAssetWritten.AtOffset(4));                                                                             \
        break;                                                                                                                                                 \
    }

    assert(varXAsset != nullptr);

    if (atStreamStart)
        varXAssetWritten = m_stream->Write(varXAsset);

    switch (varXAsset->type)
    {
        WRITE_ASSET(ASSET_TYPE_PHYSPRESET, PhysPreset, physPreset)
        WRITE_ASSET(ASSET_TYPE_XANIMPARTS, XAnimParts, parts)
        WRITE_ASSET(ASSET_TYPE_XMODEL, XModel, model)
        WRITE_ASSET(ASSET_TYPE_MATERIAL, Material, material)
        WRITE_ASSET(ASSET_TYPE_TECHNIQUE_SET, MaterialTechniqueSet, techniqueSet)
        WRITE_ASSET(ASSET_TYPE_IMAGE, GfxImage, image)
        WRITE_ASSET(ASSET_TYPE_SOUND, snd_alias_list_t, sound)
        WRITE_ASSET(ASSET_TYPE_SOUND_CURVE, SndCurve, sndCurve)
        WRITE_ASSET(ASSET_TYPE_LOADED_SOUND, LoadedSound, loadSnd)
        WRITE_ASSET(ASSET_TYPE_CLIPMAP, clipMap_t, clipMap)
        WRITE_ASSET(ASSET_TYPE_CLIPMAP_PVS, clipMap_t, clipMap)
        WRITE_ASSET(ASSET_TYPE_COMWORLD, ComWorld, comWorld)
        WRITE_ASSET(ASSET_TYPE_GAMEWORLD_SP, GameWorldSp, gameWorldSp)
        WRITE_ASSET(ASSET_TYPE_GAMEWORLD_MP, GameWorldMp, gameWorldMp)
        WRITE_ASSET(ASSET_TYPE_MAP_ENTS, MapEnts, mapEnts)
        WRITE_ASSET(ASSET_TYPE_GFXWORLD, GfxWorld, gfxWorld)
        WRITE_ASSET(ASSET_TYPE_LIGHT_DEF, GfxLightDef, lightDef)
        WRITE_ASSET(ASSET_TYPE_FONT, Font_s, font)
        WRITE_ASSET(ASSET_TYPE_MENULIST, MenuList, menuList)
        WRITE_ASSET(ASSET_TYPE_MENU, menuDef_t, menu)
        WRITE_ASSET(ASSET_TYPE_LOCALIZE_ENTRY, LocalizeEntry, localize)
        WRITE_ASSET(ASSET_TYPE_WEAPON, WeaponDef, weapon)
    case ASSET_TYPE_SNDDRIVER_GLOBALS:
    {
        constexpr uint32_t LINKER_SOUND_DRIVER_GLOBALS = 0x51C354u;
        std::memcpy(varXAssetWritten.AtOffset(4).Offset(), &LINKER_SOUND_DRIVER_GLOBALS, sizeof(LINKER_SOUND_DRIVER_GLOBALS));
        break;
    }
        WRITE_ASSET(ASSET_TYPE_FX, FxEffectDef, fx)
        WRITE_ASSET(ASSET_TYPE_IMPACT_FX, FxImpactTable, impactFx)
        WRITE_ASSET(ASSET_TYPE_RAWFILE, RawFile, rawfile)
        WRITE_ASSET(ASSET_TYPE_STRINGTABLE, StringTable, stringTable)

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

#ifdef ARCH_x86
    static_assert(sizeof(XAsset) == 8u);
#endif

    if (atStreamStart)
    {
#ifdef ARCH_x86
        varXAssetWritten = m_stream->Write(varXAsset, count);
#else
        const auto fill = m_stream->WriteWithFill(8u * count);
        varXAssetWritten = fill.Offset();

        for (size_t index = 0; index < count; index++)
            fill.Fill(varXAsset[index].type, 8u * index);
#endif
    }

    for (size_t index = 0; index < count; index++)
    {
        WriteXAsset(false);
        varXAsset++;
        varXAssetWritten.Inc(8u);
    }
}

void ContentWriter::WriteContent(ZoneOutputStream& stream)
{
    m_stream = &stream;

    MemoryManager memory;
    XAssetList assetList{};

    CreateXAssetList(assetList, memory);

    varXAssetList = &assetList;

    m_stream->PushBlock(XFILE_BLOCK_TEMP);

#ifdef ARCH_x86
    static_assert(sizeof(XAssetList) == 16);
    static_assert(offsetof(XAssetList, assetCount) == 8u);
    varXAssetListWritten = m_stream->WriteDataInBlock(&assetList, sizeof(assetList));
#else
    const auto fillAccessor = m_stream->WriteWithFill(16u);
    varXAssetListWritten = fillAccessor.Offset();

    varScriptStringList = &varXAssetList->stringList;
    fillAccessor.Fill(varScriptStringList->count, 0u);

    fillAccessor.Fill(varXAssetList->assetCount, 8u);
#endif

    m_stream->PushBlock(XFILE_BLOCK_VIRTUAL);

#ifdef ARCH_x86
    static_assert(offsetof(XAssetList, stringList) == 0u);
#endif
    varScriptStringList = &varXAssetList->stringList;
    varScriptStringListWritten = varXAssetListWritten.AtOffset(0);
    WriteScriptStringList(false);

    m_stream->ShareStringsByValue();

    const auto allowPointersPastEnd = [this](const clipMap_t& clipMap)
    {
        if (clipMap.borders)
            m_stream->AllowPointerPastEnd(clipMap.borders);
        if (clipMap.brushEdges)
            m_stream->AllowPointerPastEnd(clipMap.brushEdges, clipMap.numBrushSides > 0u ? static_cast<const void*>(clipMap.brushsides) : clipMap.brushes);
    };

    for (const auto* clipMap : m_zone.m_pools.PoolAssets<AssetClipMap>())
        allowPointersPastEnd(*clipMap->Asset());
    for (const auto* clipMap : m_zone.m_pools.PoolAssets<AssetClipMapPvs>())
        allowPointersPastEnd(*clipMap->Asset());

    if (varXAssetList->assets != nullptr)
    {
        m_stream->Align(4);
        varXAsset = varXAssetList->assets;
        WriteXAssetArray(true, varXAssetList->assetCount);

#ifdef ARCH_x86
        static_assert(offsetof(XAssetList, assets) == 12u);
#endif
        m_stream->MarkFollowing(varXAssetListWritten.AtOffset(12));
    }

    m_stream->PopBlock();
    m_stream->PopBlock();
}
