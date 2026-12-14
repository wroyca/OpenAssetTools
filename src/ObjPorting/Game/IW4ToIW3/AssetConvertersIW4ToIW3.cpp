#include "AssetConvertersIW4ToIW3.h"

#include "Fx/FxEffectDefConverterIW4ToIW3.h"
#include "Fx/FxImpactTableConverterIW4ToIW3.h"
#include "Game/IW4/IW4.h"
#include "Image/ImageConverterIW4ToIW3.h"
#include "LightDef/LightDefConverterIW4ToIW3.h"
#include "Material/MaterialConverterIW4ToIW3.h"
#include "PhysPreset/PhysPresetConverterIW4ToIW3.h"
#include "Sound/LoadedSoundConverterIW4ToIW3.h"
#include "Sound/SoundAliasConverterIW4ToIW3.h"
#include "Sound/SoundCurveConverterIW4ToIW3.h"
#include "Weapon/WeaponConverterIW4ToIW3.h"
#include "XAnim/XAnimConverterIW4ToIW3.h"
#include "XModel/XModelConverterIW4ToIW3.h"

namespace porting::iw4_to_iw3
{
    const IAssetConverter* FindAssetConverter(const asset_type_t sourceAssetType)
    {
        static const PhysPresetConverterIW4ToIW3 physPresetConverter;
        static const LoadedSoundConverterIW4ToIW3 loadedSoundConverter;
        static const SoundCurveConverterIW4ToIW3 soundCurveConverter;
        static const SoundAliasConverterIW4ToIW3 soundAliasConverter;
        static const ImageConverterIW4ToIW3 imageConverter;
        static const LightDefConverterIW4ToIW3 lightDefConverter;
        static const MaterialConverterIW4ToIW3 materialConverter;
        static const FxEffectDefConverterIW4ToIW3 fxEffectDefConverter;
        static const FxImpactTableConverterIW4ToIW3 impactTableConverter;
        static const XAnimConverterIW4ToIW3 xanimConverter;
        static const XModelConverterIW4ToIW3 xmodelConverter;
        static const WeaponConverterIW4ToIW3 weaponConverter;

        switch (sourceAssetType)
        {
        case IW4::ASSET_TYPE_PHYSPRESET:
            return &physPresetConverter;

        case IW4::ASSET_TYPE_LOADED_SOUND:
            return &loadedSoundConverter;

        case IW4::ASSET_TYPE_SOUND_CURVE:
            return &soundCurveConverter;

        case IW4::ASSET_TYPE_SOUND:
            return &soundAliasConverter;

        case IW4::ASSET_TYPE_XANIMPARTS:
            return &xanimConverter;

        case IW4::ASSET_TYPE_XMODEL:
            return &xmodelConverter;

        case IW4::ASSET_TYPE_WEAPON:
            return &weaponConverter;

        case IW4::ASSET_TYPE_IMAGE:
            return &imageConverter;

        case IW4::ASSET_TYPE_LIGHT_DEF:
            return &lightDefConverter;
        case IW4::ASSET_TYPE_MATERIAL:
            return &materialConverter;

        case IW4::ASSET_TYPE_FX:
            return &fxEffectDefConverter;

        case IW4::ASSET_TYPE_IMPACT_FX:
            return &impactTableConverter;

        default:
            return nullptr;
        }
    }
} // namespace porting::iw4_to_iw3
