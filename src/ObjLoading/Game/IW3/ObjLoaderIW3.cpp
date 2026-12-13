#include "ObjLoaderIW3.h"

#include "Asset/GlobalAssetPoolsLoader.h"
#include "Fx/LoaderFxEffectDefIW3.h"
#include "Fx/LoaderFxImpactTableIW3.h"
#include "Game/IW3/AssetMarkerIW3.h"
#include "Game/IW3/Font/FontLoaderIW3.h"
#include "Game/IW3/GameIW3.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3/Image/ImageLoaderEmbeddedIW3.h"
#include "Game/IW3/Image/ImageLoaderExternalIW3.h"
#include "Game/IW3/Menu/LoaderMenuListIW3.h"
#include "Game/IW3/Techset/PixelShaderLoaderIW3.h"
#include "Game/IW3/Techset/VertexShaderLoaderIW3.h"
#include "Game/IW3/Weapon/AccuracyGraphLoaderIW3.h"
#include "Game/IW3/XAnim/XAnimLoaderIW3.h"
#include "Game/IW3/XModel/LoaderXModelIW3.h"
#include "LightDef/LightDefLoaderIW3.h"
#include "Localize/AssetLoaderLocalizeIW3.h"
#include "Maps/D3DBspLoaderIW3.h"
#include "Material/LoaderMaterialIW3.h"
#include "ObjLoading.h"
#include "PhysPreset/GdtLoaderPhysPresetIW3.h"
#include "PhysPreset/RawLoaderPhysPresetIW3.h"
#include "RawFile/AssetLoaderRawFileIW3.h"
#include "Sound/LoaderLoadedSoundIW3.h"
#include "Sound/LoaderSoundCurveIW3.h"
#include "Sound/LoaderSoundIW3.h"
#include "StringTable/LoaderStringTableIW3.h"
#include "Weapon/WeaponGdtLoaderIW3.h"
#include "Weapon/WeaponRawLoaderIW3.h"

#include <algorithm>
#include <cassert>
#include <memory>
#include <optional>
#include <vector>

using namespace IW3;

void ObjLoader::LoadReferencedContainersForZone(ISearchPath& searchPath, Zone& zone) const {}

void ObjLoader::UnloadContainersOfZone(Zone& zone) const {}

namespace
{
    void ConfigureDefaultCreators(AssetCreatorCollection& collection, Zone& zone)
    {
        auto& memory = zone.Memory();

        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetPhysPreset>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetXAnim>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetXModel>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMaterial>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetTechniqueSet>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetImage>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetSound>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetSoundCurve>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLoadedSound>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetClipMap>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetClipMapPvs>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetComWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGameWorldSp>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGameWorldMp>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMapEnts>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGfxWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLightDef>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFont>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMenuList>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMenu>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLocalize>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetWeapon>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetSoundDriverGlobals>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetImpactFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetRawFile>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetStringTable>>(memory));
    }

    void ConfigureGlobalAssetPoolsLoaders(AssetCreatorCollection& collection, Zone& zone)
    {
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPhysPreset>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetXAnim>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetXModel>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMaterial>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetTechniqueSet>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetImage>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetSound>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetSoundCurve>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLoadedSound>>(zone));
        // collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetClipMap>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetClipMapPvs>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetComWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGameWorldSp>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGameWorldMp>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMapEnts>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGfxWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLightDef>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFont>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMenuList>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMenu>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLocalize>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetWeapon>>(zone));
        // collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetSoundDriverGlobals>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetImpactFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetRawFile>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetStringTable>>(zone));
    }

    class SoundDriverGlobalsLoader final : public AssetCreator<AssetSoundDriverGlobals>
    {
    public:
        explicit SoundDriverGlobalsLoader(MemoryManager& memory)
            : m_memory(memory)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            auto* globals = m_memory.Alloc<SndDriverGlobals>();
            globals->name = m_memory.Dup(assetName.c_str());

            return AssetCreationResult::Success(context.AddAsset<AssetSoundDriverGlobals>(assetName, globals));
        }

    private:
        MemoryManager& m_memory;
    };

    void ConfigureLoaders(AssetCreatorCollection& collection, Zone& zone, ISearchPath& searchPath, IGdtQueryable& gdt)
    {
        auto& memory = zone.Memory();

        collection.AddAssetCreator(phys_preset::CreateRawLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(phys_preset::CreateGdtLoaderIW3(memory, gdt, zone));
        collection.AddAssetCreator(xanim::CreateLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(xmodel::CreateLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(material::CreateLoaderIW3(memory, searchPath));
        // collection.AddAssetCreator(std::make_unique<AssetLoaderTechniqueSet>(memory));
        collection.AddAssetCreator(image::CreateLoaderEmbeddedIW3(memory, searchPath));
        collection.AddAssetCreator(image::CreateLoaderExternalIW3(memory, searchPath));
        collection.AddAssetCreator(sound::CreateSoundAliasLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(sound_curve::CreateLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(sound::CreateLoadedSoundLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateClipMapPvsLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateComWorldLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateGameWorldSpLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(map_d3dbsp::CreateGameWorldMpLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateMapEntsLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateGfxWorldLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(light_def::CreateLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(font::CreateLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(menu::CreateMenuListLoaderIW3(memory, searchPath));
        // collection.AddAssetCreator(std::make_unique<AssetLoaderMenu>(memory));
        collection.AddAssetCreator(localize::CreateLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(weapon::CreateRawLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(weapon::CreateGdtLoaderIW3(memory, searchPath, gdt, zone));
        collection.AddAssetCreator(std::make_unique<SoundDriverGlobalsLoader>(memory));
        collection.AddAssetCreator(fx::CreateEffectDefLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(fx::CreateImpactTableLoaderIW3(memory, searchPath, zone));
        collection.AddAssetCreator(raw_file::CreateLoaderIW3(memory, searchPath));
        collection.AddAssetCreator(string_table::CreateLoaderIW3(memory, searchPath));

        collection.AddSubAssetCreator(techset::CreateVertexShaderLoaderIW3(memory, searchPath));
        collection.AddSubAssetCreator(techset::CreatePixelShaderLoaderIW3(memory, searchPath));
        collection.AddSubAssetCreator(weapon::CreateAccuracyGraphLoaderIW3(memory, searchPath));
    }
} // namespace

namespace
{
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

    class UsedScriptStringFinder final : public AssetVisitor
    {
    public:
        UsedScriptStringFinder(const Zone& zone, std::vector<bool>& used)
            : m_zone(zone),
              m_asset_zone(&zone),
              m_used(used)
        {
        }

        void SetAssetZone(const Zone& assetZone)
        {
            m_asset_zone = &assetZone;
        }

        void MarkUsed(const scr_string_t scriptString)
        {
            const auto index =
                m_asset_zone == &m_zone ? scriptString : m_zone.m_script_strings.GetScriptString(m_asset_zone->m_script_strings.CValue(scriptString));
            assert(index < m_used.size());
            m_used[index] = true;
        }

        std::optional<scr_string_t> Visit_ScriptString(const scr_string_t scriptString) override
        {
            MarkUsed(scriptString);
            return std::nullopt;
        }

    private:
        const Zone& m_zone;
        const Zone* m_asset_zone;
        std::vector<bool>& m_used;
    };

    class UnusedScriptStringOmitter final : public IAssetCreator
    {
    public:
        explicit UnusedScriptStringOmitter(Zone& zone)
            : m_zone(zone)
        {
        }

        [[nodiscard]] std::optional<asset_type_t> GetHandlingAssetType() const override
        {
            return std::nullopt;
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            return AssetCreationResult::NoAction();
        }

        void FinalizeZone(AssetCreationContext& context) override
        {
            std::vector<bool> used(m_zone.m_script_strings.Count(), false);
            UsedScriptStringFinder finder(m_zone, used);
            for (const auto* assetInfo : m_zone.m_pools)
            {
                if (assetInfo->IsReference())
                    continue;

                finder.SetAssetZone(*assetInfo->m_zone);
                MarkAsset(finder, *assetInfo);
                for (const auto scriptString : assetInfo->m_used_script_strings)
                    finder.MarkUsed(scriptString);
            }

            if (std::ranges::find(used, false) != used.end())
                m_zone.m_script_strings.LeaveOutUnused(used);
        }

    private:
        Zone& m_zone;
    };
} // namespace

void ObjLoader::ConfigureCreatorCollection(AssetCreatorCollection& collection, Zone& zone, ISearchPath& searchPath, IGdtQueryable& gdt) const
{
    ConfigureDefaultCreators(collection, zone);
    ConfigureLoaders(collection, zone, searchPath, gdt);
    ConfigureGlobalAssetPoolsLoaders(collection, zone);
    collection.AddAssetCreator(std::make_unique<UnusedScriptStringOmitter>(zone));
}
