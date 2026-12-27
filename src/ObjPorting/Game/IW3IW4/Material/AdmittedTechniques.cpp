#include "AdmittedTechniques.h"

#include "Game/IW4/IW4.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        using CodeSource = std::pair<std::uint16_t, unsigned>;

        std::string BaseName(const char* name)
        {
            if (!name)
                return {};
            return name[0] == ',' ? name + 1 : name;
        }

        const XAssetInfoGeneric* FindFull(const std::span<const Zone* const> zones, const asset_type_t assetType, const std::string& assetName)
        {
            for (const auto* zone : zones)
            {
                const auto* asset = zone->m_pools.GetAsset(assetType, assetName);
                if (asset && !asset->IsReference())
                    return asset;
            }
            return nullptr;
        }

        std::optional<CodeSource> CodeSourceOf(const IW4::MaterialShaderArgument& arg)
        {
            if (arg.type == IW4::MTL_ARG_CODE_VERTEX_CONST || arg.type == IW4::MTL_ARG_CODE_PIXEL_CONST)
                return CodeSource{arg.type, arg.u.codeConst.index};
            if (arg.type == IW4::MTL_ARG_CODE_PIXEL_SAMPLER)
                return CodeSource{arg.type, arg.u.codeSampler};
            return std::nullopt;
        }

        std::set<CodeSource> CodeSourcesOf(const DestinationStock& stock)
        {
            std::set<CodeSource> sources;
            for (const auto* zone : stock.GetZones())
            {
                for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetTechniqueSet>())
                {
                    if (asset->IsReference())
                        continue;
                    for (const auto* technique : asset->Asset()->techniques)
                    {
                        if (!technique)
                            continue;
                        for (auto p = 0u; p < technique->passCount; p++)
                        {
                            const auto& pass = technique->passArray[p];
                            const auto count = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
                            for (auto a = 0u; a < count; a++)
                            {
                                if (const auto source = CodeSourceOf(pass.args[a]))
                                    sources.emplace(*source);
                            }
                        }
                    }
                }
            }
            return sources;
        }

        template<typename Shader_t>
        std::expected<const Shader_t*, std::string>
            ResolveSource(const Shader_t* shader, const std::span<const Zone* const> techniqueZones, const asset_type_t assetType)
        {
            if (!shader || !shader->name)
                return std::unexpected("it has none");
            if (shader->name[0] != ',' && shader->prog.loadDef.program)
                return shader;
            const auto* asset = FindFull(techniqueZones, assetType, BaseName(shader->name));
            if (!asset)
                return std::unexpected(std::format(R"("{}" is in none of the technique zones)", BaseName(shader->name)));
            const auto* resolved = static_cast<const Shader_t*>(asset->m_ptr);
            if (!resolved->prog.loadDef.program)
                return std::unexpected(std::format(R"("{}" has no program)", BaseName(shader->name)));
            return resolved;
        }

        template<typename Shader_t> struct Admitted
        {
            const Shader_t* m_object;
            XAssetInfoGeneric* m_asset;
        };

        template<typename Shader_t>
        std::expected<Admitted<Shader_t>, std::string> AdmitShader(const Shader_t* shader,
                                                                   const DestinationStock& stock,
                                                                   const std::span<const Zone* const> techniqueZones,
                                                                   const asset_type_t assetType,
                                                                   Zone& zone)
        {
            const auto source = ResolveSource(shader, techniqueZones, assetType);
            if (!source)
                return std::unexpected(source.error());

            const auto name = BaseName((*source)->name);
            const auto* stockAsset = stock.Find(assetType, name);
            if (!stockAsset)
            {
                auto* own = zone.m_pools.GetAsset(assetType, name);
                if (!own)
                    own = zone.m_pools.AddAsset(assetType, name, const_cast<Shader_t*>(*source), {}, {}, {});
                return Admitted<Shader_t>{.m_object = *source, .m_asset = own};
            }

            const auto* destination = static_cast<const Shader_t*>(stockAsset->m_ptr);
            const auto& sourceDef = (*source)->prog.loadDef;
            const auto& destinationDef = destination->prog.loadDef;
            if (!destinationDef.program || sourceDef.programSize != destinationDef.programSize
                || std::memcmp(sourceDef.program, destinationDef.program, sourceDef.programSize * sizeof(*sourceDef.program)) != 0)
                return std::unexpected(std::format(R"("{}" differs from the destination stock's program of that name)", name));

            return Admitted<Shader_t>{.m_object = destination, .m_asset = const_cast<XAssetInfoGeneric*>(stockAsset)};
        }

        std::expected<Admitted<IW4::MaterialVertexDeclaration>, std::string> AdmitDeclaration(const IW4::MaterialVertexDeclaration* declaration,
                                                                                         const DestinationStock& stock,
                                                                                         const std::span<const Zone* const> techniqueZones)
        {
            if (!declaration || !declaration->name)
                return std::unexpected("it has none");
            const auto name = BaseName(declaration->name);
            const auto* source = declaration;
            if (declaration->name[0] == ',')
            {
                const auto* asset = FindFull(techniqueZones, IW4::ASSET_TYPE_VERTEXDECL, name);
                if (!asset)
                    return std::unexpected(std::format(R"("{}" is in none of the technique zones)", name));
                source = static_cast<const IW4::MaterialVertexDeclaration*>(asset->m_ptr);
            }

            const auto* stockAsset = stock.Find(IW4::ASSET_TYPE_VERTEXDECL, name);
            if (!stockAsset)
                return std::unexpected(std::format(R"("{}" is in no zone of the destination stock)", name));
            const auto* destination = static_cast<const IW4::MaterialVertexDeclaration*>(stockAsset->m_ptr);
            if (source->streamCount != destination->streamCount || source->hasOptionalSource != destination->hasOptionalSource
                || std::memcmp(source->routing.data, destination->routing.data, sizeof(source->routing.data)) != 0)
                return std::unexpected(std::format(R"("{}" routes its streams differently from the destination stock's)", name));

            return Admitted<IW4::MaterialVertexDeclaration>{.m_object = destination, .m_asset = const_cast<XAssetInfoGeneric*>(stockAsset)};
        }

        struct AdmittedSet
        {
            IW4::MaterialTechniqueSet* m_techset;
            std::vector<XAssetInfoGeneric*> m_dependencies;
        };

        std::expected<AdmittedSet, std::string> Admit(const IW4::MaterialTechniqueSet& source,
                                                      const DestinationStock& stock,
                                                      const std::set<CodeSource>& codeSources,
                                                      const std::span<const Zone* const> techniqueZones,
                                                      Zone& zone)
        {
            auto& memory = zone.Memory();
            std::vector<XAssetInfoGeneric*> dependencies;
            const auto depend = [&dependencies](XAssetInfoGeneric* asset)
            {
                if (std::ranges::find(dependencies, asset) == dependencies.end())
                    dependencies.emplace_back(asset);
            };
            auto* techset = memory.Alloc<IW4::MaterialTechniqueSet>();
            *techset = source;
            techset->name = memory.Dup(source.name);
            techset->hasBeenUploaded = false;
            techset->remappedTechniqueSet = source.remappedTechniqueSet == &source ? techset : nullptr;

            std::unordered_map<const IW4::MaterialTechnique*, IW4::MaterialTechnique*> techniques;
            for (auto& slot : techset->techniques)
            {
                if (!slot)
                    continue;
                if (const auto done = techniques.find(slot); done != techniques.end())
                {
                    slot = done->second;
                    continue;
                }

                const auto* technique = slot;
                const auto size = sizeof(IW4::MaterialTechnique) + sizeof(IW4::MaterialPass) * (technique->passCount > 0 ? technique->passCount - 1u : 0u);
                auto* copy = static_cast<IW4::MaterialTechnique*>(memory.AllocRaw(size));
                std::memcpy(copy, technique, size);
                copy->name = memory.Dup(technique->name);

                for (auto p = 0u; p < copy->passCount; p++)
                {
                    auto& pass = copy->passArray[p];
                    const auto declaration = AdmitDeclaration(pass.vertexDecl, stock, techniqueZones);
                    if (!declaration)
                        return std::unexpected(std::format(R"(the vertex declaration of pass {} of technique "{}": {})", p, technique->name, declaration.error()));
                    const auto vertexShader = AdmitShader(pass.vertexShader, stock, techniqueZones, IW4::ASSET_TYPE_VERTEXSHADER, zone);
                    if (!vertexShader)
                        return std::unexpected(std::format(R"(the vertex shader of pass {} of technique "{}": {})", p, technique->name, vertexShader.error()));
                    const auto pixelShader = AdmitShader(pass.pixelShader, stock, techniqueZones, IW4::ASSET_TYPE_PIXELSHADER, zone);
                    if (!pixelShader)
                        return std::unexpected(std::format(R"(the pixel shader of pass {} of technique "{}": {})", p, technique->name, pixelShader.error()));

                    const auto count = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
                    for (auto a = 0u; a < count; a++)
                    {
                        const auto codeSource = CodeSourceOf(pass.args[a]);
                        if (codeSource && !codeSources.contains(*codeSource))
                            return std::unexpected(std::format(R"(argument {} of pass {} of technique "{}" reads code source {} of type {}, which no technique of the destination stock reads)",
                                                               a,
                                                               p,
                                                               technique->name,
                                                               codeSource->second,
                                                               codeSource->first));
                    }

                    pass.vertexDecl = const_cast<IW4::MaterialVertexDeclaration*>(declaration->m_object);
                    pass.vertexShader = const_cast<IW4::MaterialVertexShader*>(vertexShader->m_object);
                    pass.pixelShader = const_cast<IW4::MaterialPixelShader*>(pixelShader->m_object);
                    depend(declaration->m_asset);
                    depend(vertexShader->m_asset);
                    depend(pixelShader->m_asset);
                }

                techniques.emplace(technique, copy);
                slot = copy;
            }

            return AdmittedSet{.m_techset = techset, .m_dependencies = std::move(dependencies)};
        }

        std::expected<IW4::MaterialTechniqueSet*, std::string> Compose(const ComposedTechniqueSet& composition, const DestinationStock& stock, Zone& zone)
        {
            const auto find = [&stock](const char* name) -> const IW4::MaterialTechniqueSet*
            {
                const auto* asset = stock.Find(IW4::ASSET_TYPE_TECHNIQUE_SET, name);
                if (!asset || asset->IsReference())
                    return nullptr;
                return static_cast<const IW4::MaterialTechniqueSet*>(asset->m_ptr);
            };
            const auto layout = find(composition.m_layout);
            const auto source = find(composition.m_technique_set);
            if (!layout || !source)
                return nullptr;

            const auto* technique = source->techniques[composition.m_technique_slot];
            if (!technique || technique->passCount != 1u)
                return std::unexpected(
                    std::format(R"("{}" has no one-pass technique in slot {})", composition.m_technique_set, composition.m_technique_slot));
            if (!layout->techniques[IW4::TECHNIQUE_WIREFRAME_SOLID])
                return std::unexpected(std::format(R"("{}" has no wireframe technique)", composition.m_layout));
            if (layout->worldVertFormat != source->worldVertFormat)
                return std::unexpected(std::format(R"("{}" and "{}" have different world vertex formats)", composition.m_technique_set, composition.m_layout));

            auto& memory = zone.Memory();
            auto* renamed = memory.Alloc<IW4::MaterialTechnique>();
            *renamed = *technique;
            renamed->name = memory.Dup(composition.m_technique_name);

            auto* techset = memory.Alloc<IW4::MaterialTechniqueSet>();
            *techset = *layout;
            techset->name = memory.Dup(composition.m_name);
            techset->hasBeenUploaded = false;
            techset->remappedTechniqueSet = nullptr;
            for (auto slot = 0u; slot < IW4::TECHNIQUE_COUNT; slot++)
            {
                if (techset->techniques[slot] && slot != IW4::TECHNIQUE_WIREFRAME_SOLID)
                    techset->techniques[slot] = renamed;
            }
            return techset;
        }
    } // namespace

    std::expected<std::unique_ptr<Zone>, std::string> CreateAdmittedTechniqueZone(const DestinationStock& stock, const std::span<const Zone* const> techniqueZones)
    {
        auto zone = std::make_unique<Zone>(ADMITTED_TECHNIQUE_ZONE, 0, GameId::IW4, GamePlatform::PC);
        const auto codeSources = CodeSourcesOf(stock);
        for (const auto* name : ADMITTED_TECHNIQUE_SETS)
        {
            if (stock.Find(IW4::ASSET_TYPE_TECHNIQUE_SET, name))
                continue;
            const auto* asset = FindFull(techniqueZones, IW4::ASSET_TYPE_TECHNIQUE_SET, name);
            if (!asset)
                continue;

            auto admitted = Admit(*static_cast<const IW4::MaterialTechniqueSet*>(asset->m_ptr), stock, codeSources, techniqueZones, *zone);
            if (!admitted)
                return std::unexpected(std::format(R"(technique set "{}" of zone "{}" can't be admitted: {})", name, asset->m_zone->m_name, admitted.error()));
            zone->m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, name, admitted->m_techset, std::move(admitted->m_dependencies), {}, {});
        }

        for (const auto& composition : COMPOSED_TECHNIQUE_SETS)
        {
            if (stock.Find(IW4::ASSET_TYPE_TECHNIQUE_SET, composition.m_name))
                continue;
            const auto composed = Compose(composition, stock, *zone);
            if (!composed)
                return std::unexpected(std::format(R"(technique set "{}" can't be composed: {})", composition.m_name, composed.error()));
            if (!*composed)
                continue;
            auto admitted = Admit(**composed, stock, codeSources, stock.GetZones(), *zone);
            if (!admitted)
                return std::unexpected(std::format(R"(technique set "{}" can't be composed: {})", composition.m_name, admitted.error()));
            zone->m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, composition.m_name, admitted->m_techset, std::move(admitted->m_dependencies), {}, {});
        }
        return zone;
    }
} // namespace porting::iw3_iw4
