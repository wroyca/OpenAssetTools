#include "LightDefConverterIW4ToIW3.h"

#include "Game/IW3IW4/ImageTransfer.h"

#include <format>

namespace porting::iw4_to_iw3
{
    std::expected<XAssetInfo<IW3::GfxLightDef>*, std::string> LightDefConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::GfxLightDef>& sourceAsset,
                                                                                                      ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        if (!source.attenuation.image)
            return std::unexpected("it has no attenuation image");

        AssetRegistration<IW3::AssetLightDef> registration(conversion.GetDestinationName());

        auto image = conversion.PortIsolatedDependency<IW4::AssetImage, IW3::AssetImage>(
            source.attenuation.image, iw3_iw4::ImageIsolation<IW4::AssetImage, IW3::AssetImage>(conversion), registration);
        if (!image)
            return std::unexpected(std::format("its attenuation image could not be ported: {}", image.error()));

        constexpr auto LOOKUP_ROW_WIDTH = 512;
        const auto imageWidth = static_cast<int>((*image)->width);
        if (source.lmapLookupStart < 1 || source.lmapLookupStart + imageWidth + 1 > LOOKUP_ROW_WIDTH)
        {
            return std::unexpected(
                std::format("its lmapLookupStart {} does not place its {} texel wide attenuation image and its borders inside the {} texel lookup row",
                            source.lmapLookupStart,
                            imageWidth,
                            LOOKUP_ROW_WIDTH));
        }

        auto& memory = conversion.GetMemory();
        auto* lightDef = memory.Alloc<IW3::GfxLightDef>();
        lightDef->name = memory.Dup(conversion.GetDestinationName().c_str());
        lightDef->attenuation.image = *image;
        lightDef->attenuation.samplerState = source.attenuation.samplerState;
        lightDef->lmapLookupStart = source.lmapLookupStart;

        registration.SetAsset(lightDef);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw4_to_iw3
