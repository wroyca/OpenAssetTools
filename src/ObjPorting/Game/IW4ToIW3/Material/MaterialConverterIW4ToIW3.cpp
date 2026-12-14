#include "MaterialConverterIW4ToIW3.h"

#include "Game/IW3IW4/ImageTransfer.h"
#include "Game/IW3IW4/Material/LitBuild.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/WaterTransfer.h"
#include "Image/D3DFormat.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <vector>

using namespace porting::iw3_iw4;

namespace porting::iw4_to_iw3
{
    namespace
    {
        constexpr std::uint32_t GAMMA_WRITE = 0x40000000u;
        constexpr std::uint32_t POLYMODE_LINE = 0x80000000u;

        std::optional<std::string> Check2dSource(const IW4::Material& source, const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup)
        {
            if (auto error = Check2dTechset(techset, lookup))
                return std::format(R"(its technique set "2d" is not the stock one: {})", *error);

            if (auto error = Check2dTextures(source.textureTable, source.textureCount))
                return error;

            if (source.constantCount != 0)
                return "it has constants";

            if (source.info.textureAtlasRowCount != 1 || source.info.textureAtlasColumnCount != 1)
                return "it has a texture atlas";

            if (source.info.surfaceTypeBits != 0)
                return "it has surface type bits";

            if (auto error = Check2dGameFlags(source.info.gameFlags))
                return error;

            for (auto i = 0u; i < IW4::TECHNIQUE_COUNT; i++)
            {
                const auto expectedEntry = i == IW4::TECHNIQUE_UNLIT ? 0 : -1;
                if (source.stateBitsEntry[i] != expectedEntry)
                    return "its state bits entries are not those of a material of the 2d technique set";
            }

            if (source.stateBitsCount != 1 || !source.stateBitsTable)
                return "it does not have exactly one state bits entry";

            if (source.stateBitsTable[0].loadBits.raw[1] != STATE_BITS_1_2D)
                return std::format("its second state bits word {:#010x} is not the one of the 2d technique set", source.stateBitsTable[0].loadBits.raw[1]);

            const auto stateBits0 = source.stateBitsTable[0].loadBits.raw[0];
            if (stateBits0 & GAMMA_WRITE)
                return "it writes gamma, which IW3 can't";

            if (stateBits0 & POLYMODE_LINE)
                return "it draws wireframe, which the IW3 2d state map turns off";

            if (source.stateFlags != Iw4StateFlagsFor2d(stateBits0) || source.cameraRegion != IW4::CAMERA_REGION_NONE)
                return "its state flags and camera region are not those of a material of the 2d technique set";

            if (auto error = Check2dRgbBlend(stateBits0))
                return error;

            return std::nullopt;
        }

        std::expected<XAssetInfo<IW3::Material>*, std::string>
            Convert2d(const IW4::Material& source, const IW4::MaterialTechniqueSet& sourceTechset, ConversionContext& conversion)
        {
            const auto& name = conversion.GetDestinationName();

            if (HasTechsetPrefix(name))
                return std::unexpected("its name carries a technique set prefix, which no material of the 2d technique set has");

            if (auto error = Check2dSource(source, sourceTechset, conversion.SourceLookup()))
                return std::unexpected(std::move(*error));

            const auto sortKey = Iw3SortKeyFor2d(source.info.sortKey);
            if (!sortKey)
                return std::unexpected(std::format("its sort key {} has no known IW3 counterpart for the 2d technique set", source.info.sortKey));

            AssetRegistration<IW3::AssetMaterial> registration(name);

            const auto& sourceTexture = source.textureTable[0];
            auto image = PortTextureImage<IW4::AssetImage, IW3::AssetImage>(conversion, sourceTexture.u.image, registration);
            if (!image)
                return std::unexpected(std::format("its color map could not be ported: {}", image.error()));

            auto techset = conversion.UseDestinationStock<IW3::AssetTechniqueSet>(
                TECHSET_2D,
                [](const IW3::MaterialTechniqueSet& techset, const AssetLookup&)
                {
                    return Check2dTechset(techset);
                },
                registration);
            if (!techset)
                return std::unexpected(std::format("its technique set could not be resolved: {}", techset.error()));

            auto& memory = conversion.GetMemory();

            auto* texture = memory.Alloc<IW3::MaterialTextureDef>();
            texture->nameHash = sourceTexture.nameHash;
            texture->nameStart = sourceTexture.nameStart;
            texture->nameEnd = sourceTexture.nameEnd;
            std::memcpy(&texture->samplerState, &sourceTexture.samplerState, sizeof(texture->samplerState));
            texture->semantic = sourceTexture.semantic;
            texture->u.image = *image;

            auto* stateBits = memory.Alloc<IW3::GfxStateBits>();
            stateBits->loadBits.raw[0] = Iw3Default2dStateBits0(source.stateBitsTable[0].loadBits.raw[0]);
            stateBits->loadBits.raw[1] = source.stateBitsTable[0].loadBits.raw[1];

            auto* material = memory.Alloc<IW3::Material>();
            material->info.name = memory.Dup(name.c_str());
            material->info.gameFlags = source.info.gameFlags;
            material->info.sortKey = *sortKey;
            material->info.textureAtlasRowCount = 1;
            material->info.textureAtlasColumnCount = 1;
            std::ranges::fill(material->stateBitsEntry, -1);
            material->stateBitsEntry[IW3::TECHNIQUE_UNLIT] = 0;
            material->textureCount = 1;
            material->stateBitsCount = 1;
            material->stateFlags = 0;
            material->cameraRegion = IW3::CAMERA_REGION_NONE;
            material->techniqueSet = *techset;
            material->textureTable = texture;
            material->stateBitsTable = stateBits;

            registration.SetAsset(material);
            return conversion.GetCreationContext().AddAsset(std::move(registration));
        }

        std::optional<std::string> CheckDetailMask(const IW4::Material& source, ConversionContext& conversion)
        {
            const std::span textures(source.textureTable, source.textureCount);
            const auto texture = std::ranges::find(textures, COLOR_MAP_HASH, &IW4::MaterialTextureDef::nameHash);
            if (texture == textures.end())
                return "it has no color map";

            const auto imageAsset = conversion.ResolveSourceDependency(IW4::ASSET_TYPE_IMAGE, texture->u.image);
            if (!imageAsset)
                return std::format("its color map could not be resolved: {}", imageAsset.error());

            const auto& colorMap = *static_cast<const IW4::GfxImage*>((*imageAsset)->m_ptr);
            const auto opaque = ImageOpaque(conversion, colorMap, 8);
            if (!opaque)
                return std::format(R"(the alpha of its color map "{}" could not be read: {})", colorMap.name, opaque.error());
            if (!*opaque)
                return std::format(R"(its color map "{}" is not opaque, and IW4 masks the detail map by that alpha, which IW3 can't)", colorMap.name);

            return std::nullopt;
        }

        std::optional<std::string> CheckSkyAlpha(const IW4::Material& source, ConversionContext& conversion)
        {
            const std::span textures(source.textureTable, source.textureCount);
            const auto texture = std::ranges::find(textures, COLOR_MAP_HASH, &IW4::MaterialTextureDef::nameHash);
            if (texture == textures.end())
                return "it has no color map";

            const auto imageAsset = conversion.ResolveSourceDependency(IW4::ASSET_TYPE_IMAGE, texture->u.image);
            if (!imageAsset)
                return std::format("its color map could not be resolved: {}", imageAsset.error());

            const auto& colorMap = *static_cast<const IW4::GfxImage*>((*imageAsset)->m_ptr);
            if (colorMap.texture.loadDef && colorMap.texture.loadDef->format == static_cast<int>(oat::D3DFMT_DXT1))
                return std::nullopt;

            const auto opaque = ImageOpaque(conversion, colorMap, 8);
            if (!opaque)
                return std::format(R"(the alpha of its color map "{}" could not be read: {})", colorMap.name, opaque.error());
            if (!*opaque)
                return std::format(
                    R"(its color map "{}" has alpha below 1, which IW4's sky shader multiplies into the color and IW3's ignores; only opaque images and DXT1, whose transparent texels are black, draw the same in both)",
                    colorMap.name);

            return std::nullopt;
        }

        std::expected<XAssetInfo<IW3::Material>*, std::string> ConvertLit(const IW4::Material& source,
                                                                          const IW4::MaterialTechniqueSet& sourceTechset,
                                                                          const std::span<const LitFamily* const> candidates,
                                                                          ConversionContext& conversion)
        {
            const auto& name = conversion.GetDestinationName();
            const auto* prefix = LitNamePrefix(*candidates.front());
            if (candidates.front()->m_geometry == LitGeometry::CODE)
            {
                if (HasTechsetPrefix(name))
                    return std::unexpected("its name carries a technique set prefix, which selects a model or world variant its technique set doesn't have");
            }
            else if (!name.starts_with(prefix))
                return std::unexpected(std::format("its name lacks the {} prefix that selects the {} variant of its technique set",
                                                   prefix,
                                                   candidates.front()->m_geometry == LitGeometry::WORLD ? "world" : "model"));

            auto properties = RecoverLit(source, sourceTechset, candidates);
            if (!properties)
                return std::unexpected(std::move(properties).error());
            const auto& family = *properties->m_family;

            if (auto error = CheckLitTechset(sourceTechset, family, conversion.SourceLookup()))
                return std::unexpected(std::format(R"(its technique set "{}" is not the stock one: {})", family.m_iw4_techset, *error));

            if (family.m_detail && family.m_shading == LitShading::LIT && family.m_geometry == LitGeometry::MODEL)
            {
                if (auto error = CheckDetailMask(source, conversion))
                    return std::unexpected(std::move(*error));
            }

            if (family.m_shading == LitShading::SKY)
            {
                if (auto error = CheckSkyAlpha(source, conversion))
                    return std::unexpected(std::move(*error));
            }

            AssetRegistration<IW3::AssetMaterial> registration(name);

            std::vector<IW3::GfxImage*> images;
            std::optional<std::pair<unsigned, IW3::water_t*>> water;
            for (auto i = 0u; i < source.textureCount; i++)
            {
                if (family.m_shading == LitShading::WATER && source.textureTable[i].semantic == WATER_MAP_SEMANTIC)
                {
                    auto ported = PortWater<IW4::AssetImage, IW3::AssetImage>(source.textureTable[i].u.water, conversion, registration);
                    if (!ported)
                        return std::unexpected(std::format("its water map could not be ported: {}", ported.error()));
                    water = std::make_pair(i, *ported);
                    images.emplace_back(nullptr);
                    continue;
                }

                auto image = PortTextureImage<IW4::AssetImage, IW3::AssetImage>(conversion, source.textureTable[i].u.image, registration);
                if (!image)
                    return std::unexpected(std::format("its texture {:#010x} could not be ported: {}", source.textureTable[i].nameHash, image.error()));
                images.emplace_back(*image);
            }

            for (const auto* asset : conversion.FindDestinationStock(IW3::ASSET_TYPE_TECHNIQUE_SET, family.m_iw3_techset))
            {
                if (auto error = CheckLitTechset(*static_cast<const IW3::MaterialTechniqueSet*>(asset->m_ptr), family))
                    return std::unexpected(std::format(R"(its technique set could not be resolved: the technique set "{}" of zone "{}" can't be used: {})",
                                                       family.m_iw3_techset,
                                                       asset->m_zone ? asset->m_zone->m_name : std::string(),
                                                       *error));
            }

            auto techset = conversion.UseDestinationStock<IW3::AssetTechniqueSet>(
                family.m_iw3_techset,
                [&family](const IW3::MaterialTechniqueSet& techset, const AssetLookup&)
                {
                    return CheckLitTechset(techset, family);
                },
                registration);
            if (!techset)
                return std::unexpected(std::format("its technique set could not be resolved: {}", techset.error()));

            std::optional<std::array<float, 4>> envMapParms;
            std::optional<std::array<float, 4>> waterColor;
            if (family.m_shading == LitShading::WATER)
            {
                envMapParms = Iw3WaterEnvMapParms(*properties->m_specular);
                waterColor = Iw3WaterColor(*properties->m_water_color);
            }
            else if (properties->m_specular)
                envMapParms = Iw3EnvMapParms(family, *properties->m_specular);

            const auto states = Iw3LitStates(*properties);
            const auto sortKey = Iw3SortKey(*properties);
            auto* material = BuildLitMaterial<IW3::Material>(conversion.GetMemory(),
                                                             name,
                                                             *properties,
                                                             images,
                                                             envMapParms ? &*envMapParms : nullptr,
                                                             waterColor ? &*waterColor : nullptr,
                                                             family.m_iw3_detail_semantic,
                                                             states,
                                                             sortKey,
                                                             Iw3GameFlags(*properties),
                                                             *techset,
                                                             Iw3StateFlags(**techset, states),
                                                             Iw3CameraRegion(**techset, sortKey));

            if (water)
                material->textureTable[water->first].u.water = water->second;

            registration.SetAsset(material);
            return conversion.GetCreationContext().AddAsset(std::move(registration));
        }
    } // namespace

    std::expected<XAssetInfo<IW3::Material>*, std::string> MaterialConverterIW4ToIW3::ConvertAsset(const XAssetInfo<IW4::Material>& sourceAsset,
                                                                                                   ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();

        if (!source.techniqueSet)
            return std::unexpected("it has no technique set");

        const auto techsetAsset = conversion.ResolveSourceDependency(IW4::ASSET_TYPE_TECHNIQUE_SET, source.techniqueSet);
        if (!techsetAsset)
            return std::unexpected(std::format("its technique set could not be resolved: {}", techsetAsset.error()));

        const auto& techset = *static_cast<const IW4::MaterialTechniqueSet*>((*techsetAsset)->m_ptr);
        if (!techset.name)
            return std::unexpected("its technique set has no name");

        if (std::strcmp(techset.name, TECHSET_2D) == 0)
            return Convert2d(source, techset, conversion);

        if (const auto families = FindIw4LitFamilies(techset.name); !families.empty())
            return ConvertLit(source, techset, families, conversion);

        return std::unexpected(std::format(R"(its technique set "{}" has no IW3 counterpart yet)", techset.name));
    }
} // namespace porting::iw4_to_iw3
