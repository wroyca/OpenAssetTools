#include "ObjLoaderIW5.h"

#include "Asset/GlobalAssetPoolsLoader.h"
#include "FX/LoaderFxEffectDefIW5.h"
#include "FX/LoaderImpactFxIW5.h"
#include "Game/IW5/AssetMarkerIW5.h"
#include "Game/IW5/Font/FontLoaderIW5.h"
#include "Game/IW5/GameIW5.h"
#include "Game/IW5/IW5.h"
#include "Game/IW5/Image/ImageLoaderEmbeddedIW5.h"
#include "Game/IW5/Image/ImageLoaderExternalIW5.h"
#include "Game/IW5/Maps/D3DBspLoaderIW5.h"
#include "Game/IW5/Techset/PixelShaderLoaderIW5.h"
#include "Game/IW5/Techset/VertexShaderLoaderIW5.h"
#include "Game/IW5/Tracer/GdtLoaderTracerIW5.h"
#include "Game/IW5/Tracer/RawLoaderTracerIW5.h"
#include "Game/IW5/Vehicle/GdtLoaderVehicleIW5.h"
#include "Game/IW5/Vehicle/RawLoaderVehicleIW5.h"
#include "Game/IW5/Weapon/AccuracyGraphLoaderIW5.h"
#include "Game/IW5/XAnim/XAnimLoaderIW5.h"
#include "Game/IW5/XModel/LoaderXModelIW5.h"
#include "Leaderboard/LoaderLeaderboardIW5.h"
#include "LightDef/LightDefLoaderIW5.h"
#include "Localize/LoaderLocalizeIW5.h"
#include "Material/LoaderMaterialIW5.h"
#include "Menu/LoaderMenuListIW5.h"
#include "ObjLoading.h"
#include "PhysCollmap/LoaderPhysCollmapIW5.h"
#include "PhysPreset/GdtLoaderPhysPresetIW5.h"
#include "PhysPreset/RawLoaderPhysPresetIW5.h"
#include "RawFile/LoaderRawFileIW5.h"
#include "Script/LoaderScriptFileIW5.h"
#include "Sound/LoaderLoadedSoundIW5.h"
#include "Sound/LoaderSoundAliasIW5.h"
#include "Sound/LoaderSoundCurveIW5.h"
#include "StringTable/LoaderStringTableIW5.h"
#include "StructuredDataDef/LoaderStructuredDataDefIW5.h"
#include "Weapon/GdtLoaderWeaponIW5.h"
#include "Weapon/LoaderAttachmentIW5.h"
#include "Weapon/RawLoaderWeaponIW5.h"

#include <algorithm>
#include <cassert>
#include <memory>
#include <optional>
#include <vector>

using namespace IW5;

void ObjLoader::LoadReferencedContainersForZone(ISearchPath& searchPath, Zone& zone) const {}

void ObjLoader::UnloadContainersOfZone(Zone& zone) const {}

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
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetClipMap>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetComWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGlassWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetPathData>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetVehicleTrack>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMapEnts>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFxWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetGfxWorld>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLightDef>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFont>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMenuList>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetMenu>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLocalize>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetAttachment>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetWeapon>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetImpactFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetSurfaceFx>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetRawFile>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetScript>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetStringTable>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetLeaderboard>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetStructuredDataDef>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetTracer>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetVehicle>>(memory));
        collection.AddDefaultAssetCreator(std::make_unique<DefaultAssetCreator<AssetAddonMapEnts>>(memory));
    }

    void ConfigureGlobalAssetPoolsLoaders(AssetCreatorCollection& collection, Zone& zone)
    {
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPhysPreset>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPhysCollMap>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetXAnim>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetXModelSurfs>>(zone));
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
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetClipMap>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetComWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGlassWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetPathData>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetVehicleTrack>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMapEnts>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFxWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetGfxWorld>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLightDef>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFont>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMenuList>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetMenu>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLocalize>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetAttachment>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetWeapon>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetImpactFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetSurfaceFx>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetRawFile>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetScript>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetStringTable>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetLeaderboard>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetStructuredDataDef>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetTracer>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetVehicle>>(zone));
        collection.AddAssetCreator(std::make_unique<GlobalAssetPoolsLoader<AssetAddonMapEnts>>(zone));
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

        collection.AddAssetCreator(phys_preset::CreateRawLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(phys_preset::CreateGdtLoaderIW5(memory, gdt, zone));
        collection.AddAssetCreator(phys_collmap::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(xanim::CreateLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(xmodel::CreateLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(material::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(techset::CreateVertexShaderLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(techset::CreatePixelShaderLoaderIW5(memory, searchPath));
        // collection.AddAssetCreator(std::make_unique<AssetLoaderTechniqueSet>(memory));
        collection.AddAssetCreator(image::CreateLoaderEmbeddedIW5(memory, searchPath));
        collection.AddAssetCreator(image::CreateLoaderExternalIW5(memory, searchPath));
        collection.AddAssetCreator(sound::CreateSoundAliasLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(sound_curve::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(sound::CreateLoadedSoundLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateClipMapLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateComWorldLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateGlassWorldLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreatePathDataLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(map_d3dbsp::CreateVehicleTrackLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateMapEntsLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateFxWorldLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(map_d3dbsp::CreateGfxWorldLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(light_def::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(font::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(menu::CreateMenuListLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(menu::CreateMenuLoaderIW5(memory, searchPath));
        // collection.AddAssetCreator(std::make_unique<AssetLoaderMenu>(memory));
        collection.AddAssetCreator(localize::CreateLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(attachment::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(weapon::CreateRawLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(weapon::CreateGdtLoaderIW5(memory, searchPath, gdt, zone));
        collection.AddAssetCreator(fx::CreateEffectDefLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(fx::CreateImpactFxLoaderIW5(memory, searchPath));
        // collection.AddAssetCreator(std::make_unique<AssetLoaderSurfaceFx>(memory));
        collection.AddAssetCreator(std::make_unique<SoundDriverGlobalsLoader>(memory));
        collection.AddAssetCreator(raw_file::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(script::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(string_table::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(leaderboard::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(structured_data_def::CreateLoaderIW5(memory, searchPath));
        collection.AddAssetCreator(tracer::CreateRawLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(tracer::CreateGdtLoaderIW5(memory, gdt, zone));
        collection.AddAssetCreator(vehicle::CreateRawLoaderIW5(memory, searchPath, zone));
        collection.AddAssetCreator(vehicle::CreateGdtLoaderIW5(memory, gdt, zone));
        collection.AddAssetCreator(map_d3dbsp::CreateAddonMapEntsLoaderIW5(memory, searchPath));

        collection.AddSubAssetCreator(weapon::CreateAccuracyGraphLoaderIW5(memory, searchPath));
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
            MARK_ASSET(AssetXModelSurfs)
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
            MARK_ASSET(AssetClipMap)
            MARK_ASSET(AssetComWorld)
            MARK_ASSET(AssetGlassWorld)
            MARK_ASSET(AssetPathData)
            MARK_ASSET(AssetVehicleTrack)
            MARK_ASSET(AssetMapEnts)
            MARK_ASSET(AssetFxWorld)
            MARK_ASSET(AssetGfxWorld)
            MARK_ASSET(AssetLightDef)
            MARK_ASSET(AssetFont)
            MARK_ASSET(AssetMenuList)
            MARK_ASSET(AssetMenu)
            MARK_ASSET(AssetLocalize)
            MARK_ASSET(AssetAttachment)
            MARK_ASSET(AssetWeapon)
            MARK_ASSET(AssetFx)
            MARK_ASSET(AssetImpactFx)
            MARK_ASSET(AssetSurfaceFx)
            MARK_ASSET(AssetRawFile)
            MARK_ASSET(AssetScript)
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

void ObjLoader::ConfigureCreatorCollection(AssetCreatorCollection& collection, Zone& zone, ISearchPath& searchPath, IGdtQueryable& gdt) const
{
    ConfigureDefaultCreators(collection, zone);
    ConfigureLoaders(collection, zone, searchPath, gdt);
    ConfigureGlobalAssetPoolsLoaders(collection, zone);
    collection.AddAssetCreator(std::make_unique<UnusedScriptStringOmitter>(zone));
}
