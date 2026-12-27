#include "AssetConvertersIW3ToIW4.h"

#include "ClipMap/ClipMapConverterIW3ToIW4.h"
#include "Fx/FxEffectDefConverterIW3ToIW4.h"
#include "Fx/FxImpactTableConverterIW3ToIW4.h"
#include "Game/IW3/IW3.h"
#include "Image/ImageConverterIW3ToIW4.h"
#include "LightDef/LightDefConverterIW3ToIW4.h"
#include "MapEnts/MapEntsConverterIW3ToIW4.h"
#include "Material/MaterialConverterIW3ToIW4.h"
#include "PhysPreset/PhysPresetConverterIW3ToIW4.h"
#include "Script/ScriptConverterIW3ToIW4.h"
#include "Sound/LoadedSoundConverterIW3ToIW4.h"
#include "Sound/SoundAliasConverterIW3ToIW4.h"
#include "Sound/SoundCurveConverterIW3ToIW4.h"
#include "Vehicle/VehicleDefConverterIW3ToIW4.h"
#include "Weapon/WeaponConverterIW3ToIW4.h"
#include "World/ComWorldConverterIW3ToIW4.h"
#include "World/GameWorldMpConverterIW3ToIW4.h"
#include "World/GfxWorldConverterIW3ToIW4.h"
#include "XAnim/XAnimConverterIW3ToIW4.h"
#include "XModel/XModelConverterIW3ToIW4.h"

namespace porting::iw3_to_iw4
{
    const IAssetConverter* FindAssetConverter(const asset_type_t sourceAssetType)
    {
        static const PhysPresetConverterIW3ToIW4 physPresetConverter;
        static const LoadedSoundConverterIW3ToIW4 loadedSoundConverter;
        static const SoundCurveConverterIW3ToIW4 soundCurveConverter;
        static const SoundAliasConverterIW3ToIW4 soundAliasConverter;
        static const ImageConverterIW3ToIW4 imageConverter;
        static const LightDefConverterIW3ToIW4 lightDefConverter;
        static const MaterialConverterIW3ToIW4 materialConverter;
        static const FxEffectDefConverterIW3ToIW4 fxEffectDefConverter;
        static const FxImpactTableConverterIW3ToIW4 impactTableConverter;
        static const XAnimConverterIW3ToIW4 xanimConverter;
        static const XModelConverterIW3ToIW4 xmodelConverter;
        static const WeaponConverterIW3ToIW4 weaponConverter;
        static const ClipMapConverterIW3ToIW4 clipMapConverter;
        static const ComWorldConverterIW3ToIW4 comWorldConverter;
        static const GameWorldMpConverterIW3ToIW4 gameWorldMpConverter;
        static const GfxWorldConverterIW3ToIW4 gfxWorldConverter;
        static const MapEntsConverterIW3ToIW4 mapEntsConverter;
        static const ScriptConverterIW3ToIW4 scriptConverter;

        switch (sourceAssetType)
        {
        case IW3::ASSET_TYPE_PHYSPRESET:
            return &physPresetConverter;

        case IW3::ASSET_TYPE_LOADED_SOUND:
            return &loadedSoundConverter;

        case IW3::ASSET_TYPE_SOUND_CURVE:
            return &soundCurveConverter;

        case IW3::ASSET_TYPE_SOUND:
            return &soundAliasConverter;

        case IW3::ASSET_TYPE_XANIMPARTS:
            return &xanimConverter;

        case IW3::ASSET_TYPE_XMODEL:
            return &xmodelConverter;

        case IW3::ASSET_TYPE_WEAPON:
            return &weaponConverter;

        case IW3::ASSET_TYPE_IMAGE:
            return &imageConverter;

        case IW3::ASSET_TYPE_LIGHT_DEF:
            return &lightDefConverter;
        case IW3::ASSET_TYPE_MATERIAL:
            return &materialConverter;

        case IW3::ASSET_TYPE_CLIPMAP_PVS:
            return &clipMapConverter;

        case IW3::ASSET_TYPE_COMWORLD:
            return &comWorldConverter;

        case IW3::ASSET_TYPE_GAMEWORLD_MP:
            return &gameWorldMpConverter;

        case IW3::ASSET_TYPE_MAP_ENTS:
            return &mapEntsConverter;

        case IW3::ASSET_TYPE_RAWFILE:
            return &scriptConverter;

        case IW3::ASSET_TYPE_GFXWORLD:
            return &gfxWorldConverter;

        case IW3::ASSET_TYPE_FX:
            return &fxEffectDefConverter;

        case IW3::ASSET_TYPE_IMPACT_FX:
            return &impactTableConverter;

        default:
            return nullptr;
        }
    }

    const IAssetConverter* FindAssetConverter(const XAssetInfoGeneric& sourceAsset)
    {
        static const VehicleDefConverterIW3ToIW4 vehicleDefConverter;

        if (IsVehicleFile(sourceAsset))
            return &vehicleDefConverter;
        return FindAssetConverter(sourceAsset.m_type);
    }
} // namespace porting::iw3_to_iw4
