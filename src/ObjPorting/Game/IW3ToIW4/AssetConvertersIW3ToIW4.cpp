#include "AssetConvertersIW3ToIW4.h"

#include "Game/IW3/IW3.h"
#include "Image/ImageConverterIW3ToIW4.h"
#include "LightDef/LightDefConverterIW3ToIW4.h"
#include "Material/MaterialConverterIW3ToIW4.h"
#include "PhysPreset/PhysPresetConverterIW3ToIW4.h"
#include "Sound/LoadedSoundConverterIW3ToIW4.h"
#include "Sound/SoundAliasConverterIW3ToIW4.h"
#include "Sound/SoundCurveConverterIW3ToIW4.h"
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
        static const XAnimConverterIW3ToIW4 xanimConverter;
        static const XModelConverterIW3ToIW4 xmodelConverter;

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

        case IW3::ASSET_TYPE_IMAGE:
            return &imageConverter;

        case IW3::ASSET_TYPE_LIGHT_DEF:
            return &lightDefConverter;
        case IW3::ASSET_TYPE_MATERIAL:
            return &materialConverter;

        default:
            return nullptr;
        }
    }
} // namespace porting::iw3_to_iw4
