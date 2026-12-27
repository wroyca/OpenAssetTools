#include "ReflectionProbeConverterIW3ToIW4.h"

#include "Game/IW3IW4/Naming.h"

#include "Game/IW3IW4/ImageTransfer.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <span>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr int IW4_FLAG_NOMIPMAPS = 1 << 1;
        constexpr int IW4_FLAG_MAPTYPE_CUBE = 1 << 16;
        constexpr unsigned char IW3_FLAG_NOMIPMAPS = 1u << 1u;
    } // namespace

    ReflectionProbeConverterIW3ToIW4::ReflectionProbeConverterIW3ToIW4(const ProbeRole role)
        : m_role(role)
    {
    }

    std::expected<XAssetInfo<IW4::GfxImage>*, std::string> ReflectionProbeConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::GfxImage>& sourceAsset,
                                                                                                          ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();
        if (auto error = CheckReflectionProbe(source))
            return std::unexpected(std::move(*error));

        const auto& loadDef = *source.texture.loadDef;
        const auto dataSize = static_cast<std::size_t>(loadDef.resourceSize);
        const auto hasMipMaps = !(static_cast<unsigned char>(loadDef.flags) & IW3_FLAG_NOMIPMAPS);
        const auto checkFiltering = [this, &source, hasMipMaps](const std::span<const std::uint8_t> faceMajor) -> std::optional<std::string>
        {
            const auto comparison = CompareProbeDecoding(m_role, faceMajor, source.width, hasMipMaps);
            if (comparison.m_interpolated <= PROBE_TOLERANCE)
                return std::nullopt;
            return std::format("IW4 filters the converted texels where IW3 filters colour and multiplier before multiplying them, and filtered samples "
                               "differ by up to {:.5f} where one IW4 step is {:.5f} (texel centres differ by up to {:.5f}); it needs a renderer that "
                               "decodes IW3 probes after filtering",
                               comparison.m_interpolated,
                               PROBE_TOLERANCE,
                               comparison.m_texel);
        };

        auto cardMemory = dataSize;
        if (dataSize > 0)
        {
            if (auto error = checkFiltering(std::span(reinterpret_cast<const std::uint8_t*>(loadDef.data), dataSize)))
                return std::unexpected(std::move(*error));
        }
        else
        {
            const ExternalImage external{
                .m_map_type = MAP_TYPE_CUBE,
                .m_width = source.width,
                .m_height = source.height,
                .m_depth = source.depth,
                .m_d3d_format = loadDef.format,
                .m_has_mip_maps = hasMipMaps,
            };
            auto externalCardMemory = PortExternalImage(conversion,
                                                        source.name,
                                                        6,
                                                        8,
                                                        external,
                                                        [this, &source, hasMipMaps, &checkFiltering](Iwi& iwi) -> std::optional<std::string>
                                                        {
                                                            if (auto error = checkFiltering(IwiCubeToFaceMajor(iwi.m_payload, source.width, hasMipMaps)))
                                                                return error;
                                                            ConvertProbePixels(m_role, iwi.m_payload, iwi.m_payload);
                                                            return std::nullopt;
                                                        });
            if (!externalCardMemory)
                return std::unexpected(std::move(externalCardMemory).error());
            cardMemory = *externalCardMemory;
        }

        auto& memory = conversion.GetMemory();
        auto* image = memory.Alloc<IW4::GfxImage>();
        image->name = memory.Dup(conversion.GetDestinationName().c_str());
        image->mapType = static_cast<unsigned char>(MAP_TYPE_CUBE);
        image->semantic = static_cast<unsigned char>(source.semantic);
        image->category = static_cast<unsigned char>(source.category);
        image->useSrgbReads = false;
        image->picmip.platform[0] = source.picmip.platform[0];
        image->picmip.platform[1] = source.picmip.platform[1];
        image->noPicmip = source.noPicmip;
        image->track = source.track;
        image->cardMemory.platform[0] = static_cast<int>(cardMemory);
        image->cardMemory.platform[1] = static_cast<int>(cardMemory);
        image->width = source.width;
        image->height = source.height;
        image->depth = source.depth;
        image->delayLoadPixels = source.delayLoadPixels;

        auto* destinationLoadDef = static_cast<IW4::GfxImageLoadDef*>(memory.AllocRaw(offsetof(IW4::GfxImageLoadDef, data) + std::max(dataSize, 1uz)));
        destinationLoadDef->levelCount = loadDef.levelCount;
        destinationLoadDef->flags = IW4_FLAG_MAPTYPE_CUBE | (static_cast<unsigned char>(loadDef.flags) & IW3_FLAG_NOMIPMAPS ? IW4_FLAG_NOMIPMAPS : 0);
        destinationLoadDef->format = loadDef.format;
        destinationLoadDef->resourceSize = static_cast<int>(dataSize);
        ConvertProbePixels(m_role,
                           std::span(reinterpret_cast<const std::uint8_t*>(loadDef.data), dataSize),
                           std::span(reinterpret_cast<std::uint8_t*>(destinationLoadDef->data), dataSize));
        image->texture.loadDef = destinationLoadDef;

        return conversion.GetCreationContext().AddAsset<IW4::AssetImage>(conversion.GetDestinationName(), image);
    }

    std::expected<IW4::GfxImage*, std::string>
        PortReflectionProbe(ConversionContext& conversion, const IW3::GfxImage* image, const ProbeRole role, GenericAssetRegistration& registration)
    {
        if (!image)
            return std::unexpected("it has no reflection probe image");

        if (ReflectionProbeIdentity(role, conversion.HasCapability(RuntimeCapability::IW4X_IW3_REFLECTION_PROBES)).m_kind == IdentityKind::ROLE)
            return conversion.PortRoleDependency<IW3::AssetImage, IW4::AssetImage>(image, ReflectionProbeRole(role), registration);

        const auto source = conversion.ResolveSourceDependency(IW3::ASSET_TYPE_IMAGE, image);
        if (!source)
            return std::unexpected(std::format("its reflection probe image could not be resolved: {}", source.error()));
        if ((*source)->IsReference())
            return std::unexpected("its reflection probe image is only a reference in the source scope");
        if (auto error = CheckReflectionProbe(*static_cast<const IW3::GfxImage*>((*source)->m_ptr)))
            return std::unexpected(std::format("its reflection probe image {}", *error));
        if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_IW3_REFLECTION_PROBES, IW4::ASSET_TYPE_GFXWORLD))
            return std::unexpected(std::move(*error));

        return PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, image, registration);
    }

    std::optional<std::string> AddWorldCompatibility(ConversionContext& conversion, const WorldCompatibility& compatibility)
    {
        if (compatibility.Empty())
            return std::nullopt;

        const auto recordName = WorldCompatibilityRecordName(conversion.GetDestinationName());
        if (auto error = conversion.ReserveOutput(IW4::ASSET_TYPE_RAWFILE, recordName))
            return std::format("its compatibility record can't be created: {}", *error);

        auto& memory = conversion.GetMemory();
        const auto text = WriteWorldCompatibility(compatibility);
        auto* record = memory.Alloc<IW4::RawFile>();
        record->name = memory.Dup(recordName.c_str());
        record->compressedLen = 0;
        record->len = static_cast<int>(text.size());
        record->data.buffer = memory.Dup(text.c_str());

        AssetRegistration<IW4::AssetRawFile> recordRegistration(recordName, record);
        if (auto added = conversion.AddOutput(recordName, std::move(recordRegistration)); !added)
            return std::format("its compatibility record could not be added: {}", added.error());
        return std::nullopt;
    }

    const AssetRole& ReflectionProbeRole(const ProbeRole role)
    {
        static const ReflectionProbeConverterIW3ToIW4 litConverter(ProbeRole::LIT);
        static const ReflectionProbeConverterIW3ToIW4 waterConverter(ProbeRole::WATER);
        static const AssetRole litRole{.m_name = "reflection probe", .m_source_type = IW3::ASSET_TYPE_IMAGE, .m_converter = &litConverter};
        static const AssetRole waterRole{.m_name = "water reflection probe", .m_source_type = IW3::ASSET_TYPE_IMAGE, .m_converter = &waterConverter};
        return role == ProbeRole::WATER ? waterRole : litRole;
    }

    DependencyIdentity ReflectionProbeIdentity(const ProbeRole role, const bool reflectionProbeCapability)
    {
        return reflectionProbeCapability ? Isolated(iw3_iw4::ImageNaming()) : Role(ReflectionProbeRole(role).m_name);
    }
} // namespace porting::iw3_to_iw4
