#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/LightingTransfer.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetConverter.h"
#include "Porting/AssetRole.h"

namespace porting::iw3_to_iw4
{
    class ReflectionProbeConverterIW3ToIW4 final : public AssetConverter<IW3::AssetImage, IW4::AssetImage>
    {
    public:
        explicit ReflectionProbeConverterIW3ToIW4(iw3_iw4::ProbeRole role);

    protected:
        [[nodiscard]] std::expected<XAssetInfo<IW4::GfxImage>*, std::string> ConvertAsset(const XAssetInfo<IW3::GfxImage>& sourceAsset,
                                                                                          ConversionContext& conversion) const override;

    private:
        iw3_iw4::ProbeRole m_role;
    };

    [[nodiscard]] const AssetRole& ReflectionProbeRole(iw3_iw4::ProbeRole role);
    [[nodiscard]] DependencyIdentity ReflectionProbeIdentity(iw3_iw4::ProbeRole role, bool reflectionProbeCapability);

    [[nodiscard]] std::expected<IW4::GfxImage*, std::string>
        PortReflectionProbe(ConversionContext& conversion, const IW3::GfxImage* image, iw3_iw4::ProbeRole role, GenericAssetRegistration& registration);

    [[nodiscard]] std::optional<std::string> AddWorldCompatibility(ConversionContext& conversion, const iw3_iw4::WorldCompatibility& compatibility);
} // namespace porting::iw3_to_iw4
