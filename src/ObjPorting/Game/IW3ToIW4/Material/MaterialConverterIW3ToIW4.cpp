#include "MaterialConverterIW3ToIW4.h"

#include "Game/IW3IW4/ImageTransfer.h"
#include "Game/IW3IW4/Material/LitBuild.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/WaterTransfer.h"
#include "Image/D3DFormat.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <vector>

using namespace porting::iw3_iw4;

namespace porting::iw3_to_iw4
{
    namespace
    {
        constexpr unsigned IW4_FIRST_SORT_WITHOUT_LIT = 34u;

        std::optional<std::string> Check2dSource(const IW3::Material& source, const IW3::MaterialTechniqueSet& techset)
        {
            if (auto error = Check2dTechset(techset))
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

            if (source.stateFlags != 0 || source.cameraRegion != IW3::CAMERA_REGION_NONE)
                return "its state flags and camera region are not those the linker derives for the 2d technique set";

            for (auto i = 0u; i < IW3::TECHNIQUE_COUNT; i++)
            {
                const auto expectedEntry = i == IW3::TECHNIQUE_UNLIT ? 0 : -1;
                if (source.stateBitsEntry[i] != expectedEntry)
                    return "its state bits entries are not those the linker derives for the 2d technique set";
            }

            if (source.stateBitsCount != 1 || !source.stateBitsTable)
                return "it does not have exactly one state bits entry";

            if (source.stateBitsTable[0].loadBits.raw[1] != STATE_BITS_1_2D)
                return std::format("its second state bits word {:#010x} is not the one of the 2d state map", source.stateBitsTable[0].loadBits.raw[1]);

            const auto stateBits0 = source.stateBitsTable[0].loadBits.raw[0];
            if (Iw3Default2dStateBits0(stateBits0) != stateBits0)
                return std::format("its first state bits word {:#010x} is not one the 2d state map produces", stateBits0);

            if (auto error = Check2dRgbBlend(stateBits0))
                return error;

            if (!IsPresetRgbBlend(stateBits0))
                return "its blend function is custom, so the separate alpha blend of the IW4 material is unknown";

            return std::nullopt;
        }

        std::expected<XAssetInfo<IW4::Material>*, std::string>
            Convert2d(const IW3::Material& source, const IW3::MaterialTechniqueSet& sourceTechset, ConversionContext& conversion)
        {
            const auto& name = conversion.GetDestinationName();

            if (HasTechsetPrefix(name))
                return std::unexpected("its name carries a technique set prefix, which no material of the 2d technique set has");

            if (auto error = Check2dSource(source, sourceTechset))
                return std::unexpected(std::move(*error));

            const auto sortKey = Iw4SortKeyFor2d(source.info.sortKey);
            if (!sortKey)
                return std::unexpected(std::format("its sort key {} has no known IW4 counterpart for the 2d technique set", source.info.sortKey));

            AssetRegistration<IW4::AssetMaterial> registration(name);

            const auto& sourceTexture = source.textureTable[0];
            auto image = PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, sourceTexture.u.image, registration);
            if (!image)
                return std::unexpected(std::format("its color map could not be ported: {}", image.error()));

            auto techset = conversion.UseDestinationStock<IW4::AssetTechniqueSet>(
                TECHSET_2D,
                [](const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup)
                {
                    return Check2dTechset(techset, lookup);
                },
                registration);
            if (!techset)
                return std::unexpected(std::format("its technique set could not be resolved: {}", techset.error()));

            auto& memory = conversion.GetMemory();

            auto* texture = memory.Alloc<IW4::MaterialTextureDef>();
            texture->nameHash = sourceTexture.nameHash;
            texture->nameStart = sourceTexture.nameStart;
            texture->nameEnd = sourceTexture.nameEnd;
            std::memcpy(&texture->samplerState, &sourceTexture.samplerState, sizeof(texture->samplerState));
            texture->semantic = sourceTexture.semantic;
            texture->u.image = *image;

            auto* stateBits = memory.Alloc<IW4::GfxStateBits>();
            stateBits->loadBits.raw[0] = Iw4StateBits0For2d(source.stateBitsTable[0].loadBits.raw[0]);
            stateBits->loadBits.raw[1] = source.stateBitsTable[0].loadBits.raw[1];

            auto* material = memory.Alloc<IW4::Material>();
            material->info.name = memory.Dup(name.c_str());
            material->info.gameFlags = source.info.gameFlags;
            material->info.sortKey = *sortKey;
            material->info.textureAtlasRowCount = 1;
            material->info.textureAtlasColumnCount = 1;
            std::ranges::fill(material->stateBitsEntry, -1);
            material->stateBitsEntry[IW4::TECHNIQUE_UNLIT] = 0;
            material->textureCount = 1;
            material->stateBitsCount = 1;
            material->stateFlags = Iw4StateFlagsFor2d(stateBits->loadBits.raw[0]);
            material->cameraRegion = IW4::CAMERA_REGION_NONE;
            material->techniqueSet = *techset;
            material->textureTable = texture;
            material->stateBitsTable = stateBits;

            registration.SetAsset(material);
            return conversion.GetCreationContext().AddAsset(std::move(registration));
        }

        std::optional<std::string> CheckDetailMask(const IW3::Material& source, ConversionContext& conversion)
        {
            const std::span textures(source.textureTable, source.textureCount);
            const auto texture = std::ranges::find(textures, COLOR_MAP_HASH, &IW3::MaterialTextureDef::nameHash);
            if (texture == textures.end())
                return "it has no color map";

            const auto imageAsset = conversion.ResolveSourceDependency(IW3::ASSET_TYPE_IMAGE, texture->u.image);
            if (!imageAsset)
                return std::format("its color map could not be resolved: {}", imageAsset.error());

            const auto& colorMap = *static_cast<const IW3::GfxImage*>((*imageAsset)->m_ptr);
            const auto opaque = ImageOpaque(conversion, colorMap, 6);
            if (!opaque)
                return std::format(R"(the alpha of its color map "{}" could not be read: {})", colorMap.name, opaque.error());
            if (!*opaque)
                return std::format(R"(its color map "{}" is not opaque, and IW4 masks the detail map by that alpha, which IW3 ignores)", colorMap.name);

            return std::nullopt;
        }

        std::optional<std::string> CheckSkyAlpha(const IW3::Material& source, ConversionContext& conversion)
        {
            const std::span textures(source.textureTable, source.textureCount);
            const auto texture = std::ranges::find(textures, COLOR_MAP_HASH, &IW3::MaterialTextureDef::nameHash);
            if (texture == textures.end())
                return "it has no color map";

            const auto imageAsset = conversion.ResolveSourceDependency(IW3::ASSET_TYPE_IMAGE, texture->u.image);
            if (!imageAsset)
                return std::format("its color map could not be resolved: {}", imageAsset.error());

            const auto& colorMap = *static_cast<const IW3::GfxImage*>((*imageAsset)->m_ptr);
            if (colorMap.texture.loadDef && colorMap.texture.loadDef->format == static_cast<int>(oat::D3DFMT_DXT1))
                return std::nullopt;

            const auto opaque = ImageOpaque(conversion, colorMap, 6);
            if (!opaque)
                return std::format(R"(the alpha of its color map "{}" could not be read: {})", colorMap.name, opaque.error());
            if (!*opaque)
                return std::format(
                    R"(its color map "{}" has alpha below 1, which IW4's sky shader multiplies into the color and IW3's ignores; only opaque images and DXT1, whose transparent texels are black, draw the same in both)",
                    colorMap.name);

            return std::nullopt;
        }

        std::optional<std::string> ResolveFogTypes(const LitFamily& family, ConversionContext& conversion)
        {
            const auto lookup = conversion.DestinationStockLookup();
            std::optional<unsigned> accepted;
            std::string variants;
            for (const auto* asset : conversion.FindDestinationStock(IW4::ASSET_TYPE_TECHNIQUE_SET, family.m_iw4_techset))
            {
                const auto& zone = asset->m_zone ? asset->m_zone->m_name : std::string();
                const auto& techset = *static_cast<const IW4::MaterialTechniqueSet*>(asset->m_ptr);
                if (auto error = CheckLitTechset(techset, family, lookup))
                    return std::format(R"(the technique set "{}" of zone "{}" can't be used: {})", family.m_iw4_techset, zone, *error);
                const auto fogTypes = Iw4FogTypes(techset, lookup);
                if (!fogTypes)
                    return std::format(R"(the technique set "{}" of zone "{}" can't be used: {})", family.m_iw4_techset, zone, fogTypes.error());
                accepted = accepted.value_or(ALL_WORLD_FOG_TYPES) & AcceptedWorldFogTypes(family, *fogTypes);
                variants += std::format(R"({}fog types {} in zone "{}")", variants.empty() ? "" : ", ", *fogTypes, zone);
            }

            if (!accepted)
                return std::nullopt;
            if (*accepted == 0)
                return std::format(
                    R"(the destination stock holds technique sets "{}" built for different world fog types ({}), and no world suits all of them, so the one the zone would use is ambiguous)",
                    family.m_iw4_techset,
                    variants);

            if (const auto conflict = conversion.NarrowDestination(WORLD_FOG_TYPES_PROPERTY, *accepted))
                return std::format(R"(its technique set "{}" suits worlds of fog types {}, but "{}" already restricts the zone to worlds of fog types {})",
                                   family.m_iw4_techset,
                                   DescribeWorldFogTypes(*accepted),
                                   conflict->second,
                                   DescribeWorldFogTypes(conflict->first));
            return std::nullopt;
        }

        std::expected<XAssetInfo<IW4::Material>*, std::string> ConvertLit(const IW3::Material& source,
                                                                          const IW3::MaterialTechniqueSet& sourceTechset,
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

            if (auto error = CheckLitTechset(sourceTechset, family))
                return std::unexpected(std::format(R"(its technique set "{}" is not the stock one: {})", family.m_iw3_techset, *error));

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

            AssetRegistration<IW4::AssetMaterial> registration(name);

            std::vector<IW4::GfxImage*> images;
            std::optional<std::pair<unsigned, IW4::water_t*>> water;
            for (auto i = 0u; i < source.textureCount; i++)
            {
                if (family.m_shading == LitShading::WATER && source.textureTable[i].semantic == WATER_MAP_SEMANTIC)
                {
                    auto ported = PortWater<IW3::AssetImage, IW4::AssetImage>(source.textureTable[i].u.water, conversion, registration);
                    if (!ported)
                        return std::unexpected(std::format("its water map could not be ported: {}", ported.error()));
                    water = std::make_pair(i, *ported);
                    images.emplace_back(nullptr);
                    continue;
                }

                auto image = PortTextureImage<IW3::AssetImage, IW4::AssetImage>(conversion, source.textureTable[i].u.image, registration);
                if (!image)
                    return std::unexpected(std::format("its texture {:#010x} could not be ported: {}", source.textureTable[i].nameHash, image.error()));
                images.emplace_back(*image);
            }

            if (auto error = ResolveFogTypes(family, conversion))
                return std::unexpected(std::format("its technique set could not be resolved: {}", *error));

            if (family.m_skin)
            {
                if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_SKIN_TECHNIQUE, IW4::ASSET_TYPE_MATERIAL))
                    return std::unexpected(std::format("its technique set {} could not be resolved: {}", family.m_iw4_techset, *error));
            }

            auto techset = conversion.UseDestinationStock<IW4::AssetTechniqueSet>(
                family.m_iw4_techset,
                [&family](const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup)
                {
                    return CheckLitTechset(techset, family, lookup);
                },
                registration,
                family.m_skin ? StockUse::REFER : StockUse::COPY);
            if (!techset)
                return std::unexpected(std::format("its technique set could not be resolved: {}", techset.error()));
            const auto* stockTechset = *techset;
            if (family.m_skin)
                stockTechset = static_cast<const IW4::MaterialTechniqueSet*>(
                    conversion.DestinationStockLookup()(IW4::ASSET_TYPE_TECHNIQUE_SET, family.m_iw4_techset)->m_ptr);

            std::optional<std::array<float, 4>> envMapParms;
            std::optional<std::array<float, 4>> waterColor;
            if (family.m_shading == LitShading::WATER)
            {
                envMapParms = Iw4WaterEnvMapParms(*properties->m_specular);
                waterColor = Iw4WaterColor(*properties->m_water_color);
            }
            else if (properties->m_specular)
                envMapParms = Iw4EnvMapParms(family, *properties->m_specular);

            const auto states = Iw4LitStates(*properties);
            const auto sortKey = Iw4SortKey(*properties);
            const auto lit = stockTechset->techniques[IW4::TECHNIQUE_LIT] != nullptr;
            if (lit != (sortKey < IW4_FIRST_SORT_WITHOUT_LIT))
            {
                const auto reason =
                    std::format("its IW4 sort {} is one at which IW4 draws only materials {} a lit technique, and its technique set \"{}\" {} one",
                                sortKey,
                                sortKey < IW4_FIRST_SORT_WITHOUT_LIT ? "with" : "without",
                                family.m_iw4_techset,
                                lit ? "has" : "has no");
                if (lit)
                    return std::unexpected(reason);
                if (family.m_geometry != LitGeometry::CODE)
                    return std::unexpected(std::format("{}, and only effect geometry is known to draw without one there", reason));
                if (!conversion.HasCapability(RuntimeCapability::IW4X_MIXED_LIT_SORT))
                    return std::unexpected(reason);
                if (auto error = conversion.RequireCapability(RuntimeCapability::IW4X_MIXED_LIT_SORT, IW4::ASSET_TYPE_MATERIAL))
                    return std::unexpected(std::format("{}: {}", reason, *error));
            }
            auto* material = BuildLitMaterial<IW4::Material>(conversion.GetMemory(),
                                                             name,
                                                             *properties,
                                                             images,
                                                             envMapParms ? &*envMapParms : nullptr,
                                                             waterColor ? &*waterColor : nullptr,
                                                             family.m_iw4_detail_semantic,
                                                             states,
                                                             sortKey,
                                                             Iw4GameFlags(*properties),
                                                             *techset,
                                                             Iw4StateFlags(*stockTechset, states),
                                                             Iw4CameraRegion(*stockTechset, sortKey));

            if (water)
                material->textureTable[water->first].u.water = water->second;

            registration.SetAsset(material);
            return conversion.GetCreationContext().AddAsset(std::move(registration));
        }
    } // namespace

    std::expected<XAssetInfo<IW4::Material>*, std::string> MaterialConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::Material>& sourceAsset,
                                                                                                   ConversionContext& conversion) const
    {
        const auto& source = *sourceAsset.Asset();

        if (!source.techniqueSet)
            return std::unexpected("it has no technique set");

        const auto techsetAsset = conversion.ResolveSourceDependency(IW3::ASSET_TYPE_TECHNIQUE_SET, source.techniqueSet);
        if (!techsetAsset)
            return std::unexpected(std::format("its technique set could not be resolved: {}", techsetAsset.error()));

        const auto& techset = *static_cast<const IW3::MaterialTechniqueSet*>((*techsetAsset)->m_ptr);
        if (!techset.name)
            return std::unexpected("its technique set has no name");

        if (std::strcmp(techset.name, TECHSET_2D) == 0)
            return Convert2d(source, techset, conversion);

        if (const auto families = FindIw3LitFamilies(techset.name); !families.empty())
            return ConvertLit(source, techset, families, conversion);

        static constexpr std::array<std::pair<const char*, const char*>, 5> UNSUPPORTED{
            std::pair{"mc_effect_add_eyeoffset",
                      "its stock materials carry a featherParms constant that none of its techniques reads and no colorTint, which no effect family describes"},
            std::pair{"mc_unlit_nofog",          "every IW4 unlit model technique set without fog also animates its texture coordinates (_nofog_ua)"          },
            std::pair{"wc_unlit_nofog",          "IW4's unlit world technique sets without fog exist only in the single-player zone oilrig"                   },
            std::pair{"wc_unlit_blend",          "its materials blend additively, which no IW4 unlit blend technique set draws"                               },
            std::pair{"wc_l_sm_a0c0",            "IW4's wc_l_sm_a0c0 exists only in the single-player zone co_hunted"                                         },
        };
        if (const auto known = std::ranges::find_if(UNSUPPORTED,
                                                    [&techset](const auto& entry)
                                                    {
                                                        return std::strcmp(entry.first, techset.name) == 0;
                                                    });
            known != UNSUPPORTED.end())
            return std::unexpected(std::format(R"(its technique set "{}" has no IW4 counterpart: {})", techset.name, known->second));

        return std::unexpected(std::format(R"(its technique set "{}" has no IW4 counterpart yet)", techset.name));
    }
} // namespace porting::iw3_to_iw4
