#include "LightDefConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"
#include "Game/IW3IW4/ImageTransfer.h"

#include <format>

namespace porting::iw3_to_iw4
{
    std::expected<XAssetInfo<IW4::GfxLightDef>*, std::string> LightDefConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::GfxLightDef>& sourceAsset,
                                                                                                      ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        if (!source.attenuation.image)
            return std::unexpected("it has no attenuation image");

        AssetRegistration<IW4::AssetLightDef> registration(conversion.GetDestinationName());

        auto image = conversion.PortIsolatedDependency<IW3::AssetImage, IW4::AssetImage>(
            source.attenuation.image, iw3_iw4::ImageIsolation<IW3::AssetImage, IW4::AssetImage>(conversion), registration);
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
        auto* lightDef = memory.Alloc<IW4::GfxLightDef>();
        lightDef->name = memory.Dup(conversion.GetDestinationName().c_str());
        lightDef->attenuation.image = *image;
        lightDef->attenuation.samplerState = source.attenuation.samplerState;
        lightDef->lmapLookupStart = source.lmapLookupStart;

        registration.SetAsset(lightDef);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }

    std::vector<DependencyIdentity> LightDefConverterIW3ToIW4::IdentitiesOf([[maybe_unused]] const XAssetInfoGeneric& sourceAsset,
                                                        const asset_type_t dependencyType,
                                                        [[maybe_unused]] const std::string& dependencyName,
                                                        [[maybe_unused]] const IdentityQuery& query) const
    {
        if (dependencyType == IW3::ASSET_TYPE_IMAGE)
            return {Isolated(iw3_iw4::ImageNaming())};
        return {Dependency()};
    }
} // namespace porting::iw3_to_iw4
