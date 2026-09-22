#include "ObjLoaderIW4.h"

#include "Utils/Logging/Log.h"

#ifdef ARCH_x64
#include "Asset/GlobalAssetPoolsLoader.h"
#include "FX/LoaderEfxIW4.h"
#include "FX/LoaderImpactFxIW4.h"
#include "Game/IW4/AssetMarkerIW4.h"
#include "Game/IW4/Font/FontLoaderIW4.h"
#include "Game/IW4/GameIW4.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/Image/ImageLoaderEmbeddedIW4.h"
#include "Game/IW4/Image/ImageLoaderExternalIW4.h"
#include "Game/IW4/Techset/PixelShaderLoaderIW4.h"
#include "Game/IW4/Techset/VertexShaderLoaderIW4.h"
#include "Game/IW4/Tracer/GdtLoaderTracerIW4.h"
#include "Game/IW4/Tracer/RawLoaderTracerIW4.h"
#include "Game/IW4/Vehicle/GdtLoaderVehicleIW4.h"
#include "Game/IW4/Vehicle/RawLoaderVehicleIW4.h"
#include "Game/IW4/Weapon/AccuracyGraphLoaderIW4.h"
#include "Game/IW4/XAnim/XAnimLoaderIW4.h"
#include "Game/IW4/XModel/LoaderXModelIW4.h"
#include "Leaderboard/LoaderLeaderboardIW4.h"
#include "LightDef/LightDefLoaderIW4.h"
#include "Localize/LoaderLocalizeIW4.h"
#include "Maps/LoaderMapEntsIW4.h"
#include "Material/LoaderMaterialIW4.h"
#include "Menu/LoaderMenuListIW4.h"
#include "ObjLoading.h"
#include "PhysCollmap/LoaderPhysCollmapIW4.h"
#include "PhysPreset/GdtLoaderPhysPresetIW4.h"
#include "PhysPreset/RawLoaderPhysPresetIW4.h"
#include "RawFile/LoaderRawFileIW4.h"
#include "Sound/LoaderLoadedSoundIW4.h"
#include "Sound/LoaderSoundAliasIW4.h"
#include "Sound/LoaderSoundCurveIW4.h"
#include "StringTable/LoaderStringTableIW4.h"
#include "StructuredDataDef/LoaderStructuredDataDefIW4.h"
#include "Weapon/GdtLoaderWeaponIW4.h"
#include "Weapon/RawLoaderWeaponIW4.h"
#include "World/LoaderClipMapIW4.h"
#include "World/LoaderComWorldIW4.h"
#include "World/LoaderFxWorldIW4.h"
#include "World/LoaderGameWorldIW4.h"
#include "World/LoaderGfxWorldIW4.h"

#include <algorithm>
#include <cassert>
#include <memory>
#include <optional>
#include <vector>
#endif

using namespace IW4;

void ObjLoader::LoadReferencedContainersForZone([[maybe_unused]] ISearchPath& searchPath, [[maybe_unused]] Zone& zone) const {}

void ObjLoader::UnloadContainersOfZone([[maybe_unused]] Zone& zone) const {}

#ifdef ARCH_x64
namespace
{
    void ConfigureDefaultCreators(AssetCreatorCollection& collection, Zone& zone)
    {
        auto& memory = zone.Memory();

        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetPhysPreset>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetPhysCollMap>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetXAnim>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetXModelSurfs>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetXModel>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMaterial>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetPixelShader>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetVertexShader>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetVertexDecl>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetTechniqueSet>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetImage>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetSound>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetSoundCurve>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLoadedSound>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetClipMapSp>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetClipMapMp>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetComWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGameWorldSp>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGameWorldMp>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMapEnts>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFxWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGfxWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLightDef>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFont>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMenuList>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMenu>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLocalize>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetWeapon>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetImpactFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetRawFile>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetStringTable>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLeaderboard>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetStructuredDataDef>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetTracer>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetVehicle>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetAddonMapEnts>>(memory));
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

        collection.AddAssetCreator(phys_collmap::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(phys_preset::CreateRawLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(phys_preset::CreateGdtLoaderIW4(memory, gdt, zone));
        collection.AddAssetCreator(xanim::CreateLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(xmodel::CreateLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(techset::CreateVertexShaderLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(techset::CreatePixelShaderLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(image::CreateLoaderEmbeddedIW4(memory, searchPath));
        collection.AddAssetCreator(image::CreateLoaderExternalIW4(memory, searchPath));
        collection.AddAssetCreator(font::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(tracer::CreateRawLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(tracer::CreateGdtLoaderIW4(memory, gdt, zone));
        collection.AddAssetCreator(vehicle::CreateRawLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(vehicle::CreateGdtLoaderIW4(memory, gdt, zone));

        collection.AddAssetCreator(material::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(sound_curve::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(sound::CreateLoadedSoundLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(sound::CreateSoundAliasLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(fx::CreateEfxLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(fx::CreateImpactFxLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(map_ents::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(addon_map_ents::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(light_def::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(menu::CreateMenuListLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(menu::CreateMenuLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(localize::CreateLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(weapon::CreateRawLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(weapon::CreateGdtLoaderIW4(memory, searchPath, gdt, zone));
        collection.AddAssetCreator(std::make_unique<SoundDriverGlobalsLoader>(memory));
        collection.AddAssetCreator(raw_file::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(string_table::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(leaderboard::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(structured_data_def::CreateLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(world::CreateClipMapSpLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(world::CreateClipMapMpLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(world::CreateComWorldLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(world::CreateFxWorldLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(world::CreateGameWorldSpLoaderIW4(memory, searchPath, zone));
        collection.AddAssetCreator(world::CreateGameWorldMpLoaderIW4(memory, searchPath));
        collection.AddAssetCreator(world::CreateGfxWorldLoaderIW4(memory, searchPath));

        collection.AddSubAssetCreator(weapon::CreateAccuracyGraphLoaderIW4(memory, searchPath));
    }

    void ConfigureGlobalAssetPoolsLoaders(AssetCreatorCollection& collection, Zone& zone)
    {
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPhysPreset>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPhysCollMap>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetXAnim>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetXModel>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMaterial>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPixelShader>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetVertexShader>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetVertexDecl>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetTechniqueSet>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetImage>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetSound>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetSoundCurve>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLoadedSound>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetClipMapMp>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetComWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGameWorldSp>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGameWorldMp>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMapEnts>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFxWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGfxWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLightDef>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFont>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMenuList>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMenu>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLocalize>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetWeapon>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetImpactFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetRawFile>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetStringTable>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLeaderboard>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetStructuredDataDef>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetTracer>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetVehicle>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetAddonMapEnts>>(zone));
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

namespace IW4
{
    void ObjLoader::ConfigureCreatorCollection(AssetCreatorCollection& collection, Zone& zone, ISearchPath& searchPath, IGdtQueryable& gdt) const
    {
        ConfigureDefaultCreators(collection, zone);
        ConfigureLoaders(collection, zone, searchPath, gdt);
        ConfigureGlobalAssetPoolsLoaders(collection, zone);
        collection.AddAssetCreator(std::make_unique<UnusedScriptStringOmitter>(zone));
    }
} // namespace IW4
#else
namespace IW4
{
    void ObjLoader::ConfigureCreatorCollection([[maybe_unused]] AssetCreatorCollection& collection,
                                               [[maybe_unused]] Zone& zone,
                                               [[maybe_unused]] ISearchPath& searchPath,
                                               [[maybe_unused]] IGdtQueryable& gdt) const
    {
        con::error("Loading IW4 assets from source needs a 64 bit build: its pointers are 8 bytes wide.");
    }
} // namespace IW4
#endif
